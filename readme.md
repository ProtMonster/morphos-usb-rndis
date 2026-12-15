# rndis.class for MorphOS

A Poseidon USB class driver that makes **Android USB tethering** (RNDIS)
usable on MorphOS. It shows up to the network stack as the SANA-II device
**`usbrndis.device`**.

Developed and tested target: Samsung Galaxy A56 (USB ID `04e8:6863`,
RNDIS control interface class `E0/01/03`), MorphOS 3.22 on PowerPC
(Power Mac G5, Mac mini G4).

This is a port of the AROS `rndis.class` (which itself is based on the
OpenBSD `urndis` driver), with MorphOS-specific glue and several protocol fixes.

## Status

Version 1.1. Tested on a Power Mac G5 (MorphOS 3.22) with a Samsung Galaxy A56:
DHCP works, about 6.8 MB/s download and 3.8 MB/s upload.

## Requirements

* MorphOS 3.x with the Poseidon USB stack (tested: MorphOS 3.22, poseidon.library 4.6)
* An Android phone that uses RNDIS for USB tethering (most Samsung phones do)
* A USB cable that carries data (not a charge-only cable)

## Installation

Run the `Install` script with the MorphOS Installer (from Shell:
`Installer Install`). It copies `rndis.class` to `SYS:Classes/USB/`,
`RNDISClass` to `SYS:C/`, and registers the class with Poseidon (Poseidon only
searches `MOSSYS:Classes/USB` by itself), saving the USB configuration. In
Expert mode every step can be skipped or changed (directories, register or
not).

Manual installation: copy the two files, then run `RNDISClass ADD`
(or add the class in *Prefs → USB → Classes* and save).

### Network interface (once, by hand)

`usbrndis.device` is a virtual SANA-II device: `rndis.class` provides it, and
it only exists while the phone is connected. It is **not** in
`SYS:Devs/Networks` and not in the device list of *Prefs → Network*, so type
its name:

1. Connect the phone with a USB cable and switch on
   *Settings → Connections → Mobile Hotspot and Tethering → USB tethering*.
   Trident's log should show: `'...' linked to usbrndis.device unit 0, MAC ...`.
2. Open *Prefs → Network*, page **Network Interfaces**, click
   **Add Device...** at the bottom.
3. In the window **Add a 3rd Party Device** type `usbrndis.device` in the
   **Device** field (do not use the file requester button, it is not a file),
   leave **Unit** at `0`, click **Add**.
4. A new group `usbrndis.device:0` appears with an interface (`ethN`):
   tick it and choose **Dynamic IP Address (DHCP)**.
5. Untick the other Ethernet interface (e.g. `eth0`): only one can be
   ticked. `loopback` stays ticked.
6. Press **Save** (not only *Use*).

After that the connection comes back by itself whenever the phone is
connected with tethering on.

(Writing `ENVARC:Sys/interface.prefs` from a tool was tried: the file was
right, but MorphOS did not use it until the settings were saved once in
*Prefs → Network*, even after a reboot. So this step stays manual.)

## Troubleshooting

* **The phone is not bound.** Open *Prefs → USB* and look at the message log.
  When the phone is plugged in, it first shows up in file transfer (MTP) mode,
  and other classes (e.g. `ptp.class`, `cdcacm.class`) may take it. As soon as
  USB tethering is switched on, the phone reconnects in RNDIS mode and
  `rndis.class` binds it: `'...' linked to usbrndis.device unit 0, MAC ...`.
* **The class is not in Poseidon's list.** Run `RNDISClass CHECK` in Shell.
  If it says the class is not loaded or not in the configuration, close
  *Prefs → USB* and run `RNDISClass ADD`.
* **No IP address.** Check that the `usbrndis.device` interface is ticked in
  *Prefs → Network*, set to DHCP, and that the settings were **saved**.
* **Unplugged and plugged in again.** The connection comes back by itself
  after a few seconds; nothing needs to be done.
* **"RNDIS handshake failed" in the USB log.** Switch USB tethering off and on
  again on the phone, or replug the cable.

## Uninstallation

Run the installer again and choose *Uninstall*. It removes the class from
Poseidon and deletes `rndis.class` and `RNDISClass`. Remove the
`usbrndis.device` interface in *Prefs → Network* by hand, then reboot.

## RNDISClass

    RNDISClass ADD [NOSAVE] [QUIET] [FILE=SYS:Classes/USB/rndis.class]
    RNDISClass REMOVE [NOSAVE] [QUIET]
    RNDISClass CHECK [QUIET]

`ADD` loads the class into Poseidon, offers connected devices to it, adds it
to Poseidon's configuration and saves it (`ENVARC:Sys/poseidon.prefs` and
`ENV:Sys/poseidon.prefs`), so the class is loaded again at every boot.
`REMOVE` takes it out of memory and out of the configuration.
`CHECK` returns 0 if the class is loaded *and* in the configuration,
5 (WARN) otherwise.

Close *Prefs → USB* before running `ADD`/`REMOVE`: an open Prefs window keeps
its own copy of the class list.

How it works: `psdAddClass()` alone only loads a class; Poseidon keeps its
class list in the configuration (one `FORM UCLS` per class inside
`FORM STKC`) and unloads every class that has no entry there whenever the
configuration is written. `RNDISClass` therefore adds the missing `UCLS`
entries (for every class loaded at that moment) and a `UHWD` entry for every
running USB host controller, never removes anything else, and only then saves.
Before the first save the old file is copied to
`ENVARC:Sys/poseidon.prefs.rndisbak`.

## Supported devices

Any USB device whose RNDIS control interface is either

* class `E0` / subclass `01` / protocol `03` (Wireless RNDIS), or
* class `02` / subclass `02` / protocol `FF` (CDC-ACM style RNDIS),

with a paired CDC-Data (class `0A`) interface. That covers Android phones in
RNDIS tethering mode and Linux `g_ether`/`g_multi` gadgets. Phones that use
CDC-NCM for tethering (e.g. Google Pixel 6 and newer) need a different driver.

## Building

Native, on MorphOS with the SDK installed:

    make

Cross-compiling on Linux (e.g. with the `amigadev/crosstools:ppc-morphos`
Docker image):

    make CC=ppc-morphos-gcc

Debug build with `kprintf()` output:

    make DEBUG=1

Release drawer in `dist/` (same layout as the Aminet archive):

    make package

On MorphOS pack it with `lha -r a usb-rndis.lha usb-rndis usb-rndis.info`
inside `dist/`.

### Repository layout

* `src/` - the class (library + SANA-II device + RNDIS protocol)
* `tools/RNDISClass.c` - the Poseidon registration command
* `installer/` - Installer script, icons and the Aminet readme
* `scripts/mkinstall.py` - generates `installer/Install` (English + Hungarian)
* `scripts/mkguide.py` - generates the AmigaGuide files from the readmes
* `readme.md`, `readme.hu.md`, `usb-rndis.guide`, `usb-rndis.hu.guide` - documentation

After editing the readmes run `python3 scripts/mkguide.py`; after editing the
installer texts run `python3 scripts/mkinstall.py` (do not edit
`installer/Install` by hand: its Hungarian part is ISO-8859-2).

## Changes compared to the AROS driver

* MorphOS library/device entry points (68k-register ABI, `FUNCARRAY_32BIT_NATIVE`).
* Worker task started with `NewCreateTask()` as native PowerPC code.
* SANA-II copy callbacks called through the 68k emulation interface.
* RNDIS control requests use the real control interface number (was fixed 0).
* RNDIS SET/QUERY messages are sent including their payload (the packet filter
  value was never transmitted before).
* Packet filter includes DIRECTED; response polling with retries; keepalive
  and status messages handled; request IDs checked.
* One-byte padding instead of zero-length packets on the bulk OUT pipe.
* Failed handshakes fail the binding and are reported in the Poseidon log.
* The network stack can open a unit before the phone is plugged in.
* Replug-safe: the phone's MAC is learned from received frames and used for
  all outgoing unicast frames (Android picks a new MAC per tethering session,
  while the stack's ARP cache still has the old one).
* Several small fixes (error codes, a missing `Permit()`, unreplied failed
  writes, ...).

## Documentation

* `readme.md` - this file (English)
* `readme.hu.md` - Hungarian version
* `usb-rndis.guide`, `usb-rndis.hu.guide` - AmigaGuide versions for MorphOS
  (the Hungarian one in ISO-8859-2), in the main drawer of the package
* `installer/usb-rndis.readme` - the Aminet readme
* `CHANGES.md` - changes compared to the original AROS/OpenBSD code

## Author and licence

Author: ProtMonster (Bertold Mayer). Tested on MorphOS 3.22 with a Samsung
Android phone.

The parts written for this project may be used by anyone for anything (MIT
licence). The code taken over from AROS and OpenBSD stays under its original
licence, with its original notices:

| Files | Licence |
|---|---|
| `src/dev.c`, `src/dev.h`, `src/rndis.class.c`, `src/rndis.class.h`, `src/rndis.h`, `src/debug.c`, `src/debug.h` | AROS Public License 1.1 (`LICENSE.APL`): derived from the AROS `rndis.class`, changes listed in `CHANGES.md` |
| `src/if_urndis.c`, `src/if_urndisreg.h` | ISC/BSD (`LEGAL.BSD`): derived from the OpenBSD `urndis` driver |
| `src/lib.c`, `src/compat.h`, `tools/RNDISClass.c`, `scripts/`, `installer/`, `Makefile`, documentation | MIT (`LICENSE`) |

All of it is provided "as is", without any warranty.

This port (MorphOS glue code, protocol fixes, RNDISClass, installer and
documentation) was written with the help of Claude, an AI assistant made by
Anthropic, and tested on real hardware by the author.
