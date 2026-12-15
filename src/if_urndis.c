/*
 * Copyright (c) 2010 Jonathan Armani <armani@openbsd.org>
 * Copyright (c) 2010 Fabien Romano <fabien@openbsd.org>
 * Copyright (c) 2010 Michael Knudsen <mk@openbsd.org>
 * Modifications (AROS port): the AROS Development Team.
 * Modifications (MorphOS port, December 2026): ProtMonster (Bertold Mayer).
 * All rights reserved.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/*
 * if_urndis.c - RNDIS protocol layer.
 *
 * Origin: OpenBSD if_urndis.c (ISC/BSD licence, see LEGAL.BSD), via the
 * AROS rndis.class. Fixes made for this MorphOS port:
 *   - control requests use the real RNDIS control interface number
 *     (AROS hard-wired 0; the Linux/Android gadget rejects a wrong index),
 *   - SET/QUERY messages are sent with their payload (AROS sent only the
 *     header, so the packet filter value never reached the phone and the
 *     phone might never start forwarding data),
 *   - the packet filter includes DIRECTED (unicast to us), like Linux,
 *   - responses are read with retries; unsolicited status and keepalive
 *     messages are handled instead of being treated as errors,
 *   - request IDs are used and checked,
 *   - urndis_attach() reports success/failure.
 *
 * RNDIS in one paragraph: the host talks to the phone with small control
 * messages ("encapsulated commands") over USB endpoint 0:
 *   SEND_ENCAPSULATED_COMMAND (host -> phone) carries a request,
 *   GET_ENCAPSULATED_RESPONSE (phone -> host) fetches the answer.
 * Network packets travel over the bulk endpoints, each wrapped in a 44-byte
 * REMOTE_NDIS_PACKET_MSG header. All fields are little-endian.
 */

#include "rndis.class.h"

#undef  ps
#define ps ncp->ncp_Base

/* CDC class requests used by RNDIS */
#define CDC_SEND_ENCAPSULATED_COMMAND  0x00
#define CDC_GET_ENCAPSULATED_RESPONSE  0x01

#define RNDIS_RESPONSE_LEN   0x400   /* buffer for one control response */
#define RNDIS_RESP_RETRIES   50      /* how often to poll for a response ... */
#define RNDIS_RESP_DELAY_MS  20      /* ... and how long to wait in between */

static uint32_t urndis_ctrl_handle(struct NepClassEth *ncp, struct urndis_comp_hdr *hdr, void **buf, size_t *bufsz);

/* Next request ID (never 0, so a zeroed buffer can't match by accident). */
static uint32_t urndis_next_rid(struct NepClassEth *ncp)
{
    if(++ncp->sc_rid == 0)
    {
        ncp->sc_rid = 1;
    }
    return ncp->sc_rid;
}

/*
 * urndis_ctrl_msg - perform one control transfer on endpoint 0.
 * Returns 0 on success or a Poseidon I/O error code. *actual (optional)
 * receives the number of bytes transferred.
 */
static LONG urndis_ctrl_msg(struct NepClassEth *ncp, uint8_t rt, uint8_t r,
    uint16_t index, uint16_t value, void *buf, size_t buflen, ULONG *actual)
{
    LONG err = -1;
    struct PsdPipe *pp;
    struct MsgPort *mp;

    if(actual)
    {
        *actual = 0;
    }

    if((mp = CreateMsgPort()))
    {
        if((pp = psdAllocPipe(ncp->ncp_Device, mp, NULL)))
        {
            psdSetAttrs(PGA_PIPE, pp,
                PPA_NakTimeout, TRUE,
                PPA_NakTimeoutTime, 5000,
                PPA_AllowRuntPackets, TRUE,
                TAG_END);

            /* psdPipeSetup(pipe, bmRequestType, bRequest, wValue, wIndex) */
            psdPipeSetup(pp, rt, r, value, index);
            err = psdDoPipe(pp, buf, buflen);
            if(actual)
            {
                *actual = psdGetPipeActual(pp);
            }
            if(err != 0)
            {
                KPRINTF(10, ("ctrl_msg error %ld (%s)\n", err, psdNumToStr(NTS_IOERR, err, (STRPTR) "unknown")));
            }
            psdFreePipe(pp);
        }
        DeleteMsgPort(mp);
    }

    return err;
}

/* Send one RNDIS control message (SEND_ENCAPSULATED_COMMAND). */
static LONG urndis_ctrl_send(struct NepClassEth *ncp, void *buf, size_t len)
{
    LONG err;

    KPRINTF(5, ("ctrl_send %ld bytes\n", (LONG) len));
    DB(dumpmem(buf, len));

    err = urndis_ctrl_msg(ncp, UT_WRITE_CLASS_INTERFACE, CDC_SEND_ENCAPSULATED_COMMAND,
                          ncp->ncp_CtrlIfNum, 0, buf, len, NULL);
    if(err != 0)
    {
        KPRINTF(20, ("ctrl_send error %ld\n", err));
    }
    return err;
}

/* Answer a keepalive request coming from the phone. */
static void urndis_reply_keepalive(struct NepClassEth *ncp, uint32_t rid)
{
    struct urndis_keepalive_comp msg;

    msg.rm_type   = htole32(REMOTE_NDIS_KEEPALIVE_CMPLT);
    msg.rm_len    = htole32(sizeof(msg));
    msg.rm_rid    = rid;          /* already little-endian, echo as-is */
    msg.rm_status = htole32(RNDIS_STATUS_SUCCESS);
    urndis_ctrl_send(ncp, &msg, sizeof(msg));
}

/*
 * urndis_ctrl_recv - fetch the response to the request with ID "rid".
 * Polls GET_ENCAPSULATED_RESPONSE a few times because the phone may not have
 * the answer ready immediately (it then STALLs or returns nothing).
 * Unsolicited messages (status indications, keepalives) are consumed.
 * Returns a psdAllocVec()'d buffer (freed by urndis_ctrl_handle) or NULL.
 */
static struct urndis_comp_hdr * urndis_ctrl_recv(struct NepClassEth *ncp, uint32_t rid)
{
    struct urndis_comp_hdr *hdr;
    UBYTE *buf;
    LONG err;
    ULONG actual;
    ULONG tries;
    uint32_t type, len;

    buf = psdAllocVec(RNDIS_RESPONSE_LEN);
    if(buf == NULL)
    {
        return NULL;
    }
    hdr = (struct urndis_comp_hdr *) buf;

    for(tries = 0; tries < RNDIS_RESP_RETRIES; tries++)
    {
        memset(buf, 0, sizeof(struct urndis_comp_hdr));
        err = urndis_ctrl_msg(ncp, UT_READ_CLASS_INTERFACE, CDC_GET_ENCAPSULATED_RESPONSE,
                              ncp->ncp_CtrlIfNum, 0, buf, RNDIS_RESPONSE_LEN, &actual);

        if((err == 0) && (actual >= 8))
        {
            type = letoh32(hdr->rm_type);
            len  = letoh32(hdr->rm_len);
            KPRINTF(5, ("ctrl_recv: type 0x%08lx len %lu actual %lu\n", type, len, actual));

            if((len > RNDIS_RESPONSE_LEN) || (len > actual))
            {
                KPRINTF(20, ("ctrl_recv: bad length %lu (actual %lu)\n", len, actual));
            }
            else if(type == REMOTE_NDIS_INDICATE_STATUS_MSG)
            {
                /* e.g. media connect/disconnect: informational only */
                KPRINTF(10, ("ctrl_recv: status indication 0x%08lx\n", letoh32(hdr->rm_rid)));
            }
            else if(type == REMOTE_NDIS_KEEPALIVE_MSG)
            {
                urndis_reply_keepalive(ncp, hdr->rm_rid);
            }
            else if((type & 0x80000000) && (letoh32(hdr->rm_rid) == rid))
            {
                return hdr;   /* the completion we were waiting for */
            }
            else
            {
                KPRINTF(10, ("ctrl_recv: ignoring type 0x%08lx rid %lu (want %lu)\n",
                             type, letoh32(hdr->rm_rid), rid));
            }
        }
        psdDelayMS(RNDIS_RESP_DELAY_MS);
    }

    KPRINTF(20, ("ctrl_recv: no response for rid %lu\n", rid));
    psdFreeVec(buf);
    return NULL;
}

/* Check the INITIALIZE completion: must be a connectionless 802.3 device. */
static uint32_t urndis_ctrl_handle_init(struct NepClassEth *ncp, const struct urndis_comp_hdr *hdr)
{
    const struct urndis_init_comp *msg = (const struct urndis_init_comp *) hdr;

    KPRINTF(10, ("init_comp: status 0x%08lx ver %lu.%lu devflags 0x%lx medium 0x%lx "
                 "pktmaxcnt %lu pktmaxsz %lu align %lu\n",
                 letoh32(msg->rm_status),
                 letoh32(msg->rm_ver_major), letoh32(msg->rm_ver_minor),
                 letoh32(msg->rm_devflags), letoh32(msg->rm_medium),
                 letoh32(msg->rm_pktmaxcnt), letoh32(msg->rm_pktmaxsz),
                 letoh32(msg->rm_align)));

    if(letoh32(msg->rm_status) != RNDIS_STATUS_SUCCESS)
    {
        return letoh32(msg->rm_status);
    }
    if(letoh32(msg->rm_devflags) != RNDIS_DF_CONNECTIONLESS)
    {
        KPRINTF(20, ("wrong device type 0x%lx\n", letoh32(msg->rm_devflags)));
        return RNDIS_STATUS_FAILURE;
    }
    if(letoh32(msg->rm_medium) != RNDIS_MEDIUM_802_3)
    {
        KPRINTF(20, ("medium not 802.3 (0x%lx)\n", letoh32(msg->rm_medium)));
        return RNDIS_STATUS_FAILURE;
    }

    ncp->sc_lim_pktsz = letoh32(msg->rm_pktmaxsz);
    return RNDIS_STATUS_SUCCESS;
}

/* Extract the information buffer of a QUERY completion. */
static uint32_t urndis_ctrl_handle_query(struct NepClassEth *ncp,
    const struct urndis_comp_hdr *hdr, void **buf, size_t *bufsz)
{
    const struct urndis_query_comp *msg = (const struct urndis_query_comp *) hdr;
    uint32_t mlen, blen, boff;

    if(buf && bufsz)
    {
        *buf = NULL;
        *bufsz = 0;
    }

    if(letoh32(msg->rm_status) != RNDIS_STATUS_SUCCESS)
    {
        KPRINTF(20, ("query failed 0x%08lx\n", letoh32(msg->rm_status)));
        return letoh32(msg->rm_status);
    }

    mlen = letoh32(msg->rm_len);
    blen = letoh32(msg->rm_infobuflen);
    boff = letoh32(msg->rm_infobufoffset);

    /* The offset counts from rm_rid (8 bytes into the message). Make sure
     * the buffer lies completely inside the message. */
    if((blen > mlen) || (boff > mlen - blen) || (RNDIS_HEADER_OFFSET > mlen - blen - boff))
    {
        KPRINTF(20, ("query: invalid info len/offset %lu/%lu in msg len %lu\n", blen, boff, mlen));
        return RNDIS_STATUS_FAILURE;
    }

    if(buf && bufsz)
    {
        *buf = psdAllocVec(blen ? blen : 1);
        if(*buf == NULL)
        {
            return RNDIS_STATUS_FAILURE;
        }
        *bufsz = blen;
        memcpy(*buf, ((const UBYTE *) &msg->rm_rid) + boff, blen);
    }

    return RNDIS_STATUS_SUCCESS;
}

/* Dispatch a completion message and free it. */
static uint32_t urndis_ctrl_handle(struct NepClassEth *ncp, struct urndis_comp_hdr *hdr, void **buf, size_t *bufsz)
{
    uint32_t rval;

    if(buf && bufsz)
    {
        *buf = NULL;
        *bufsz = 0;
    }

    switch(letoh32(hdr->rm_type))
    {
        case REMOTE_NDIS_INITIALIZE_CMPLT:
            rval = urndis_ctrl_handle_init(ncp, hdr);
            break;

        case REMOTE_NDIS_QUERY_CMPLT:
            rval = urndis_ctrl_handle_query(ncp, hdr, buf, bufsz);
            break;

        case REMOTE_NDIS_KEEPALIVE_CMPLT:
        case REMOTE_NDIS_SET_CMPLT:
            rval = letoh32(hdr->rm_status);
            break;

        default:
            KPRINTF(20, ("unexpected completion 0x%08lx\n", letoh32(hdr->rm_type)));
            rval = RNDIS_STATUS_FAILURE;
    }

    psdFreeVec(hdr);
    return rval;
}

/*
 * Build and send a QUERY or SET message (they share the same layout), then
 * wait for and handle the completion.
 */
static uint32_t urndis_ctrl_oid(struct NepClassEth *ncp, uint32_t msgtype, uint32_t oid,
    void *qbuf, size_t qlen, void **rbuf, size_t *rbufsz)
{
    struct urndis_query_req *msg;   /* same layout as urndis_set_req */
    struct urndis_comp_hdr *hdr;
    uint32_t rid;
    LONG err;
    size_t total = sizeof(*msg) + qlen;

    msg = psdAllocVec(total);
    if(msg == NULL)
    {
        return RNDIS_STATUS_FAILURE;
    }

    rid = urndis_next_rid(ncp);
    msg->rm_type = htole32(msgtype);
    msg->rm_len  = htole32(total);
    msg->rm_rid  = htole32(rid);
    msg->rm_oid  = htole32(oid);
    msg->rm_infobuflen = htole32(qlen);
    if(qlen != 0)
    {
        /* Offset is counted from rm_rid: 28-byte header - 8 = 20 */
        msg->rm_infobufoffset = htole32(sizeof(*msg) - RNDIS_HEADER_OFFSET);
        memcpy((UBYTE *) msg + sizeof(*msg), qbuf, qlen);
    } else {
        msg->rm_infobufoffset = 0;
    }
    msg->rm_devicevchdl = 0;

    KPRINTF(5, ("%s oid 0x%08lx len %lu rid %lu\n",
                (msgtype == REMOTE_NDIS_SET_MSG) ? "SET" : "QUERY", oid, (ULONG) qlen, rid));

    /* Send the WHOLE message including the payload (AROS bug fixed). */
    err = urndis_ctrl_send(ncp, msg, total);
    psdFreeVec(msg);
    if(err != 0)
    {
        return RNDIS_STATUS_FAILURE;
    }

    if((hdr = urndis_ctrl_recv(ncp, rid)) == NULL)
    {
        return RNDIS_STATUS_FAILURE;
    }
    return urndis_ctrl_handle(ncp, hdr, rbuf, rbufsz);
}

static uint32_t urndis_ctrl_query(struct NepClassEth *ncp, uint32_t oid,
    void *qbuf, size_t qlen, void **rbuf, size_t *rbufsz)
{
    return urndis_ctrl_oid(ncp, REMOTE_NDIS_QUERY_MSG, oid, qbuf, qlen, rbuf, rbufsz);
}

static uint32_t urndis_ctrl_set(struct NepClassEth *ncp, uint32_t oid, void *buf, size_t len)
{
    return urndis_ctrl_oid(ncp, REMOTE_NDIS_SET_MSG, oid, buf, len, NULL, NULL);
}

/* Send REMOTE_NDIS_INITIALIZE_MSG and check the answer. */
uint32_t urndis_ctrl_init(struct NepClassEth *ncp)
{
    struct urndis_init_req msg;
    struct urndis_comp_hdr *hdr;
    uint32_t rid = urndis_next_rid(ncp);

    msg.rm_type       = htole32(REMOTE_NDIS_INITIALIZE_MSG);
    msg.rm_len        = htole32(sizeof(msg));
    msg.rm_rid        = htole32(rid);
    msg.rm_ver_major  = htole32(1);
    msg.rm_ver_minor  = htole32(0);
    /* Largest transfer the phone may send us. With 1562 every transfer
     * carries one Ethernet frame (simple and robust). */
    msg.rm_max_xfersz = htole32(RNDIS_BUFSZ);

    if(urndis_ctrl_send(ncp, &msg, sizeof(msg)) != 0)
    {
        return RNDIS_STATUS_FAILURE;
    }
    if((hdr = urndis_ctrl_recv(ncp, rid)) == NULL)
    {
        return RNDIS_STATUS_FAILURE;
    }
    return urndis_ctrl_handle(ncp, hdr, NULL, NULL);
}

/* Send REMOTE_NDIS_HALT_MSG (no answer expected). */
void urndis_halt(struct NepClassEth *ncp)
{
    struct urndis_halt_req msg;

    msg.rm_type = htole32(REMOTE_NDIS_HALT_MSG);
    msg.rm_len  = htole32(sizeof(msg));
    msg.rm_rid  = htole32(urndis_next_rid(ncp));
    urndis_ctrl_send(ncp, &msg, sizeof(msg));
}

/*
 * urndis_encap - write the RNDIS packet header for a frame of "len" bytes
 * at the start of buffer m. Returns the header size (the frame follows it).
 */
LONG urndis_encap(struct NepClassEth *ncp, UBYTE *m, LONG len)
{
    struct urndis_packet_msg *msg = (struct urndis_packet_msg *) m;

    (void) ncp;
    memset(msg, 0, sizeof(*msg));
    msg->rm_type       = htole32(REMOTE_NDIS_PACKET_MSG);
    msg->rm_len        = htole32(sizeof(*msg) + len);
    msg->rm_dataoffset = htole32(RNDIS_DATA_OFFSET);
    msg->rm_datalen    = htole32(len);

    return (LONG) sizeof(*msg);
}

/*
 * urndis_decap - split a received transfer into RNDIS packet messages and
 * hand each contained Ethernet frame to nReadPacket().
 *
 * Messages may be concatenated in one transfer. If the read filled the whole
 * buffer ("more"), the last message may continue in the next read: we then
 * return the length of that incomplete tail so urndis_rx() can keep it.
 */
LONG urndis_decap(struct NepClassEth *ncp, const UBYTE *buf, const LONG datalen, BOOL more)
{
    const struct urndis_packet_msg *msg;
    LONG offset = 0;
    LONG len = datalen;
    uint32_t mlen, doff, dlen;

    while(len > 0)
    {
        msg = (const struct urndis_packet_msg *) (buf + offset);

        if(len < (LONG) sizeof(*msg))
        {
            if(more)
            {
                return len;
            }
            KPRINTF(20, ("decap: short buffer %ld\n", len));
            return 0;
        }

        mlen = letoh32(msg->rm_len);
        doff = letoh32(msg->rm_dataoffset);
        dlen = letoh32(msg->rm_datalen);

        if(letoh32(msg->rm_type) != REMOTE_NDIS_PACKET_MSG)
        {
            KPRINTF(20, ("decap: invalid type 0x%08lx\n", letoh32(msg->rm_type)));
            return 0;
        }
        if(mlen < sizeof(*msg))
        {
            KPRINTF(20, ("decap: invalid msg len %lu\n", mlen));
            return 0;
        }
        if(mlen > (uint32_t) len)
        {
            if(more && (mlen <= RNDIS_SLOTSZ))
            {
                return len;
            }
            KPRINTF(20, ("decap: msg len %lu > buffer %ld\n", mlen, len));
            return 0;
        }
        /* Data offset counts from rm_dataoffset (8 bytes into the message). */
        if(doff + dlen + RNDIS_HEADER_OFFSET > mlen)
        {
            KPRINTF(20, ("decap: data %lu/%lu outside msg %lu\n", doff, dlen, mlen));
            return 0;
        }
        if(dlen < sizeof(struct EtherPacketHeader))
        {
            KPRINTF(20, ("decap: runt frame %lu\n", dlen));
            return 0;
        }

        nReadPacket(ncp, (UBYTE *) &msg->rm_dataoffset + doff, dlen);

        offset += mlen;
        len -= mlen;
    }
    return 0;
}

/* urndis_rx - process one finished bulk IN transfer. */
void urndis_rx(struct NepClassEth *ncp, UBYTE *buf, LONG len)
{
    BOOL more = (len == RNDIS_SLOTSZ);
    LONG left;

    /* Prepend the incomplete tail of the previous transfer, if any. */
    if(ncp->ncp_RxCarryLen > 0)
    {
        if(ncp->ncp_RxCarryLen + len <= RNDIS_SLOTSZ * 2)
        {
            CopyMem(buf, ncp->ncp_RxCarry + ncp->ncp_RxCarryLen, len);
            buf = ncp->ncp_RxCarry;
            len += ncp->ncp_RxCarryLen;
        } else {
            KPRINTF(20, ("rx: carry %ld + read %ld too long, carry dropped\n",
                         ncp->ncp_RxCarryLen, len));
        }
        ncp->ncp_RxCarryLen = 0;
    }

    left = urndis_decap(ncp, buf, len, more);
    if(left > 0)
    {
        memmove(ncp->ncp_RxCarry, buf + len - left, left);
        ncp->ncp_RxCarryLen = left;
    }
}

/*
 * urndis_attach - the RNDIS handshake after the phone was bound:
 *   1. INITIALIZE
 *   2. QUERY OID_802_3_PERMANENT_ADDRESS -> the MAC address we should use
 *   3. SET OID_GEN_CURRENT_PACKET_FILTER -> this starts the data flow
 * Returns TRUE on success.
 */
BOOL urndis_attach(struct NepClassEth *ncp)
{
    void *buf;
    size_t bufsz;
    uint32_t filter;
    uint32_t rval;
    UBYTE eaddr[ETHER_ADDR_SIZE];

    if((rval = urndis_ctrl_init(ncp)) != RNDIS_STATUS_SUCCESS)
    {
        psdAddErrorMsg(RETURN_WARN, (STRPTR) libname,
                       (STRPTR) "RNDIS INITIALIZE failed (0x%08lx), control interface %ld.",
                       rval, ncp->ncp_CtrlIfNum);
        return FALSE;
    }

    if(urndis_ctrl_query(ncp, OID_802_3_PERMANENT_ADDRESS, NULL, 0, &buf, &bufsz) != RNDIS_STATUS_SUCCESS)
    {
        psdAddErrorMsg(RETURN_WARN, (STRPTR) libname, (STRPTR) "Could not read the MAC address.");
        return FALSE;
    }
    if(bufsz != ETHER_ADDR_SIZE)
    {
        psdAddErrorMsg(RETURN_WARN, (STRPTR) libname, (STRPTR) "Invalid MAC address size %ld.", (LONG) bufsz);
        psdFreeVec(buf);
        return FALSE;
    }
    memcpy(eaddr, buf, ETHER_ADDR_SIZE);
    psdFreeVec(buf);

    /* Receive unicast to us, broadcast and all multicast. */
    ncp->sc_filter = RNDIS_PACKET_TYPE_DIRECTED |
                     RNDIS_PACKET_TYPE_BROADCAST |
                     RNDIS_PACKET_TYPE_ALL_MULTICAST;
    filter = htole32(ncp->sc_filter);
    if(urndis_ctrl_set(ncp, OID_GEN_CURRENT_PACKET_FILTER, &filter, sizeof(filter)) != RNDIS_STATUS_SUCCESS)
    {
        psdAddErrorMsg(RETURN_WARN, (STRPTR) libname, (STRPTR) "Could not set the RNDIS packet filter.");
        return FALSE;
    }

    /*
     * The address the phone reports is the one the HOST should use (Android
     * picks a random one per tethering session). If the network stack has
     * already configured this unit earlier (phone replugged), keep the
     * address it knows, so its ARP state stays valid; the phone forwards
     * all frames to us anyway.
     */
    CopyMem(eaddr, ncp->ncp_ROMAddress, ETHER_ADDR_SIZE);

    /* New tethering session: the phone's own MAC may have changed, so we
     * must learn it again from the first frame it sends (nReadPacket()). */
    ncp->ncp_PeerValid = FALSE;

    if(!(ncp->ncp_StateFlags & DDF_CONFIGURED))
    {
        CopyMem(eaddr, ncp->ncp_MacAddress, ETHER_ADDR_SIZE);
    }

    KPRINTF(10, ("attach OK, MAC %02lx:%02lx:%02lx:%02lx:%02lx:%02lx, pktmaxsz %lu\n",
                 eaddr[0], eaddr[1], eaddr[2], eaddr[3], eaddr[4], eaddr[5], ncp->sc_lim_pktsz));
    return TRUE;
}
