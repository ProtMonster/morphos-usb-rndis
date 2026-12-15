/*
 * Copyright (c) 2026 ProtMonster (Bertold Mayer)
 * Licence: MIT (see LICENSE). Provided "as is", without warranty of any kind.
 */

/*
 * RNDISClass - register rndis.class with Poseidon (MorphOS USB stack).
 *
 * Poseidon only looks for classes in MOSSYS:Classes/USB by default. Third
 * party classes live in SYS:Classes/USB, so they must be added to Poseidon's
 * class list once and the configuration saved, otherwise the class is not
 * loaded at the next boot. This tool does exactly that, so the installer
 * (and the user) do not have to click through Prefs > USB > Classes.
 *
 * How Poseidon keeps its class list (learnt the hard way in v1.0):
 *
 *   - psdAddClass() only loads the class into memory. It does NOT put the
 *     class into Poseidon's configuration tree.
 *   - The configuration tree has a FORM STKC (stack config) with one
 *     FORM UCLS per class (chunk NAME = path of the class file) and one
 *     FORM UHWD per USB host controller (chunks NAME, UNIT, optional OFFL).
 *   - Prefs > USB (Trident) rebuilds the UCLS/UHWD forms from its lists
 *     right before it calls psdSaveCfgToDisk().
 *   - Writing the configuration makes Poseidon re-parse it soon after
 *     (psdParseCfg): every class that has no UCLS form is UNLOADED, every
 *     host controller without a UHWD form may be removed.
 *
 *   v1.0 only called psdAddClass() + psdSaveCfgToDisk(): the saved file had
 *   no UCLS form for rndis.class, so Poseidon threw the class out again
 *   right after saving, and it was not there after a reboot either.
 *
 *   v1.1 does what Prefs > USB does, but carefully: it never removes any
 *   form, it only ADDS the missing ones - a UCLS form for every class that
 *   is loaded right now (rndis.class included) and a UHWD form for every
 *   host controller that is running right now. So the re-parse cannot
 *   unload a class or drop a controller (no "dead USB after reboot").
 *   Before the first save the old ENVARC:Sys/poseidon.prefs is copied to
 *   ENVARC:Sys/poseidon.prefs.rndisbak.
 *
 * Usage:
 *   RNDISClass ADD [NOSAVE] [QUIET] [FILE=SYS:Classes/USB/rndis.class]
 *   RNDISClass REMOVE [NOSAVE] [QUIET]
 *   RNDISClass CHECK [QUIET]
 *
 * Close Prefs > USB before running it: an open Prefs > USB window keeps
 * its own copy of the class list and would write it back on Save/Use.
 *
 * Return codes (usable in scripts with "If WARN" etc.):
 *   0  (OK)    - done / class is loaded and in the configuration
 *   5  (WARN)  - CHECK: class not loaded or not in the configuration;
 *                REMOVE: class was not loaded
 *   10 (ERROR) - something failed (message explains what)
 *   20 (FAIL)  - poseidon.library could not be opened
 */

#include <exec/types.h>
#include <exec/lists.h>
#include <dos/dos.h>
#include <libraries/iffparse.h>   /* ID_FORM */
#include <libraries/poseidon.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/poseidon.h>
#include <proto/utility.h>   /* Stricmp() */

#include <string.h>

static const char version[] __attribute__((used)) = "$VER: RNDISClass 1.1 (15.12.2026)";

#define CLASS_NAME   "rndis.class"
#define DEFAULT_FILE "SYS:Classes/USB/rndis.class"

/* The saved configuration (survives a reboot) and our one-time backup. */
#define CFG_ENVARC   "ENVARC:Sys/poseidon.prefs"
#define CFG_BACKUP   "ENVARC:Sys/poseidon.prefs.rndisbak"

/* The library base must be called PsdBase for the proto/inline macros. */
struct Library *PsdBase = NULL;

/* Command line template for ReadArgs(); /S = switch, /K = keyword value */
#define TEMPLATE "ADD/S,REMOVE/S,CHECK/S,NOSAVE/S,QUIET/S,FILE/K"
enum { ARG_ADD, ARG_REMOVE, ARG_CHECK, ARG_NOSAVE, ARG_QUIET, ARG_FILE, ARG_COUNT };

static BOOL quiet = FALSE;

/* Print a message unless QUIET was given. */
static void Say(CONST_STRPTR text)
{
    if(!quiet)
    {
        PutStr(text);
    }
}

/*
 * NameMatches - does a class path from the configuration ("USB/hid.class",
 * "SYS:Classes/USB/rndis.class", "hub.class") name the given class?
 * Compares the file part after the last ':' or '/', case-insensitive.
 * (Poseidon itself also matches the configured path by its tail.)
 */
static BOOL NameMatches(CONST_STRPTR path, CONST_STRPTR classname)
{
    return (BOOL) (Stricmp(FilePart((STRPTR) path), classname) == 0);
}

/*
 * FindClass - look up rndis.class in Poseidon's list of loaded classes.
 * Returns the class record or NULL. The caller must hold the Poseidon
 * read lock (psdLockReadPBase) while using the result.
 */
static APTR FindClass(void)
{
    struct List *classes = NULL;
    struct Node *puc;
    STRPTR name;

    psdGetAttrs(PGA_STACK, NULL, PA_ClassList, (ULONG) &classes, TAG_END);
    if(!classes)
    {
        return NULL;
    }
    for(puc = classes->lh_Head; puc->ln_Succ; puc = puc->ln_Succ)
    {
        name = NULL;
        psdGetAttrs(PGA_USBCLASS, puc, UCA_ClassName, (ULONG) &name, TAG_END);
        if(name && !Stricmp(name, (CONST_STRPTR) CLASS_NAME))
        {
            return puc;
        }
    }
    return NULL;
}

/* Is the class currently loaded? */
static BOOL IsLoaded(void)
{
    BOOL found;

    psdLockReadPBase();
    found = (FindClass() != NULL);
    psdUnlockPBase();
    return found;
}

/*
 * GetStackForm - find the FORM STKC (stack configuration) in Poseidon's
 * configuration tree. If create is TRUE and there is none, an empty one
 * is added (same as Prefs > USB does).
 */
static APTR GetStackForm(BOOL create)
{
    ULONG tmpform[3];
    APTR pic = psdFindCfgForm(NULL, IFFFORM_STACKCFG);

    if(!pic && create)
    {
        tmpform[0] = ID_FORM;            /* PowerPC is big-endian like IFF */
        tmpform[1] = 4;                  /* only the form type follows */
        tmpform[2] = IFFFORM_STACKCFG;
        psdAddCfgEntry(NULL, tmpform);
        pic = psdFindCfgForm(NULL, IFFFORM_STACKCFG);
    }
    return pic;
}

/*
 * FindClassForm - find the FORM UCLS of a class (by file name) inside the
 * stack form. Returns NULL if the class has no entry.
 */
static APTR FindClassForm(APTR stackpic, CONST_STRPTR classname)
{
    APTR subpic = psdFindCfgForm(stackpic, IFFFORM_USBCLASS);
    STRPTR path;
    BOOL match;

    while(subpic)
    {
        /* psdGetStringChunk() returns a copy that we must free */
        if((path = psdGetStringChunk(subpic, IFFCHNK_NAME)))
        {
            match = NameMatches(path, classname);
            psdFreeVec(path);
            if(match)
            {
                return subpic;
            }
        }
        subpic = psdNextCfgForm(subpic);
    }
    return NULL;
}

/* Is rndis.class in Poseidon's configuration (so it loads at boot)? */
static BOOL IsInConfig(void)
{
    APTR pic = GetStackForm(FALSE);

    return (BOOL) (pic && FindClassForm(pic, (CONST_STRPTR) CLASS_NAME));
}

/*
 * AddMissingClassForms - add a FORM UCLS for every class that is loaded
 * now but has no entry in the configuration. Existing entries are kept.
 * The stored path is the full path the class was loaded from, or
 * "USB/<name>" (Poseidon's default class directory) like Prefs > USB.
 * Returns the number of entries added.
 */
static LONG AddMissingClassForms(APTR stackpic)
{
    ULONG tmpform[3];
    struct List *classes = NULL;
    struct Node *puc;
    STRPTR name, path, made;
    APTR subpic;
    LONG added = 0;

    psdLockReadPBase();
    psdGetAttrs(PGA_STACK, NULL, PA_ClassList, (ULONG) &classes, TAG_END);
    if(classes)
    {
        for(puc = classes->lh_Head; puc->ln_Succ; puc = puc->ln_Succ)
        {
            name = path = NULL;
            psdGetAttrs(PGA_USBCLASS, puc,
                        UCA_ClassName, (ULONG) &name,
                        UCA_FullPath,  (ULONG) &path,
                        TAG_END);
            if(!name || FindClassForm(stackpic, name))
            {
                continue;   /* nameless (should not happen) or already saved */
            }

            tmpform[0] = ID_FORM;
            tmpform[1] = 4;
            tmpform[2] = IFFFORM_USBCLASS;
            if(!(subpic = psdAddCfgEntry(stackpic, tmpform)))
            {
                continue;
            }
            if(path && *path)
            {
                psdAddStringChunk(subpic, IFFCHNK_NAME, path);
            } else if((made = psdCopyStrFmt("USB/%s", (ULONG) name))) {
                psdAddStringChunk(subpic, IFFCHNK_NAME, made);
                psdFreeVec(made);
            }
            added++;
        }
    }
    psdUnlockPBase();
    return added;
}

/*
 * AddMissingHardwareForms - make sure every USB host controller that runs
 * now has a FORM UHWD (name + unit) without the OFFL (offline) chunk.
 * Without this a re-parse could drop a controller, and a configuration
 * without any controller entry may start no USB at all after a reboot.
 * Returns the number of forms added or changed.
 */
static LONG AddMissingHardwareForms(APTR stackpic)
{
    ULONG tmpform[3];
    struct List *hwlist = NULL;
    struct Node *phw;
    STRPTR devname;
    ULONG unit;
    ULONG *unitchk;
    APTR subpic;
    BOOL found;
    LONG changed = 0;

    psdLockReadPBase();
    psdGetAttrs(PGA_STACK, NULL, PA_HardwareList, (ULONG) &hwlist, TAG_END);
    if(hwlist)
    {
        for(phw = hwlist->lh_Head; phw->ln_Succ; phw = phw->ln_Succ)
        {
            devname = NULL;
            unit = 0;
            psdGetAttrs(PGA_HARDWARE, phw,
                        HA_DeviceName, (ULONG) &devname,
                        HA_DeviceUnit, (ULONG) &unit,
                        TAG_END);
            if(!devname)
            {
                continue;
            }

            /* Is there already an entry with the same device name + unit? */
            found = FALSE;
            for(subpic = psdFindCfgForm(stackpic, IFFFORM_UHWDEVICE); subpic;
                subpic = psdNextCfgForm(subpic))
            {
                if(!psdMatchStringChunk(subpic, IFFCHNK_NAME, devname))
                {
                    continue;
                }
                /* chunk = { id, length, value }, a copy we must free */
                unitchk = psdGetCfgChunk(subpic, IFFCHNK_UNIT);
                if(unitchk && (unitchk[2] == unit))
                {
                    found = TRUE;
                }
                psdFreeVec(unitchk);
                if(found)
                {
                    /* running now -> must not be marked offline */
                    if(psdRemCfgChunk(subpic, IFFCHNK_OFFLINE))
                    {
                        changed++;
                    }
                    break;
                }
            }
            if(found)
            {
                continue;
            }

            /* Not in the configuration yet: add it as online */
            tmpform[0] = ID_FORM;
            tmpform[1] = 4;
            tmpform[2] = IFFFORM_UHWDEVICE;
            if((subpic = psdAddCfgEntry(stackpic, tmpform)))
            {
                psdAddStringChunk(subpic, IFFCHNK_NAME, devname);
                tmpform[0] = IFFCHNK_UNIT;
                tmpform[1] = 4;
                tmpform[2] = unit;
                psdAddCfgEntry(subpic, tmpform);
                changed++;
            }
        }
    }
    psdUnlockPBase();
    return changed;
}

/*
 * BackupConfig - copy ENVARC:Sys/poseidon.prefs to poseidon.prefs.rndisbak
 * once (an existing backup is never overwritten, so it always holds the
 * configuration from before the first RNDISClass run). Restore by hand:
 *   Copy ENVARC:Sys/poseidon.prefs.rndisbak ENVARC:Sys/poseidon.prefs
 */
static void BackupConfig(void)
{
    BPTR lock, in, out;
    UBYTE buf[512];
    LONG len;

    if((lock = Lock((CONST_STRPTR) CFG_BACKUP, ACCESS_READ)))
    {
        UnLock(lock);   /* backup already there: keep the oldest one */
        return;
    }
    if(!(in = Open((CONST_STRPTR) CFG_ENVARC, MODE_OLDFILE)))
    {
        return;         /* no saved configuration yet: nothing to back up */
    }
    if((out = Open((CONST_STRPTR) CFG_BACKUP, MODE_NEWFILE)))
    {
        while((len = Read(in, buf, sizeof(buf))) > 0)
        {
            if(Write(out, buf, len) != len)
            {
                break;
            }
        }
        Close(out);
        Say((CONST_STRPTR) "Old configuration copied to " CFG_BACKUP ".\n");
    }
    Close(in);
}

/*
 * SaveConfig - save Poseidon's configuration to ENVARC: and ENV:.
 * NULL = Poseidon's own default files, exactly what Prefs > USB > Save
 * and MBlue's BTUSBClass do.
 */
static BOOL SaveConfig(void)
{
    BackupConfig();
    return (BOOL) psdSaveCfgToDisk(NULL, FALSE);
}

/*
 * RegisterInConfig - put rndis.class (and everything else that runs now)
 * into the configuration and save it. Returns TRUE on success.
 */
static BOOL RegisterInConfig(void)
{
    APTR stackpic;

    if(!(stackpic = GetStackForm(TRUE)))
    {
        PutStr((CONST_STRPTR) "RNDISClass: Poseidon has no stack configuration.\n");
        return FALSE;
    }
    AddMissingHardwareForms(stackpic);
    AddMissingClassForms(stackpic);

    if(!FindClassForm(stackpic, (CONST_STRPTR) CLASS_NAME))
    {
        PutStr((CONST_STRPTR) "RNDISClass: could not add " CLASS_NAME " to the configuration.\n");
        return FALSE;
    }
    return SaveConfig();
}

/*
 * UnregisterInConfig - remove every FORM UCLS of rndis.class and save.
 * Nothing else is touched. Returns TRUE on success.
 */
static BOOL UnregisterInConfig(void)
{
    APTR stackpic, subpic;

    if(!(stackpic = GetStackForm(FALSE)))
    {
        return TRUE;    /* no configuration at all: nothing to remove */
    }
    /* Make sure the save cannot drop a running controller (see above) */
    AddMissingHardwareForms(stackpic);

    /* Search again after each removal: the form list changes under us */
    while((subpic = FindClassForm(stackpic, (CONST_STRPTR) CLASS_NAME)))
    {
        psdRemCfgForm(subpic);
    }
    return SaveConfig();
}

int main(void)
{
    LONG args[ARG_COUNT] = { 0 };
    struct RDArgs *rda;
    int rc = RETURN_OK;

    if(!(rda = ReadArgs((CONST_STRPTR) TEMPLATE, args, NULL)))
    {
        PrintFault(IoErr(), (CONST_STRPTR) "RNDISClass");
        PutStr((CONST_STRPTR) "Usage: RNDISClass ADD [NOSAVE] [QUIET] [FILE=" DEFAULT_FILE "]\n"
                              "       RNDISClass REMOVE [NOSAVE] [QUIET]\n"
                              "       RNDISClass CHECK [QUIET]\n");
        return RETURN_ERROR;
    }
    quiet = args[ARG_QUIET] ? TRUE : FALSE;

    if(!(PsdBase = OpenLibrary((CONST_STRPTR) "poseidon.library", 4)))
    {
        PutStr((CONST_STRPTR) "RNDISClass: cannot open poseidon.library\n");
        FreeArgs(rda);
        return RETURN_FAIL;
    }

    if(args[ARG_ADD])
    {
        STRPTR file = args[ARG_FILE] ? (STRPTR) args[ARG_FILE] : (STRPTR) DEFAULT_FILE;

        if(IsLoaded())
        {
            Say((CONST_STRPTR) CLASS_NAME " is already loaded in Poseidon.\n");
        }
        else if(psdAddClass(file, 0))
        {
            Say((CONST_STRPTR) CLASS_NAME " loaded in Poseidon.\n");
            /* Offer already connected devices to the new class, so a phone
             * that is plugged in right now gets bound without replugging. */
            psdClassScan();
        }
        else
        {
            Printf((CONST_STRPTR) "RNDISClass: Poseidon could not load %s\n", (ULONG) file);
            rc = RETURN_ERROR;
        }

        if((rc == RETURN_OK) && !args[ARG_NOSAVE])
        {
            if(RegisterInConfig())
            {
                Say((CONST_STRPTR) CLASS_NAME " added to the Poseidon configuration, saved.\n");
            } else {
                PutStr((CONST_STRPTR) "RNDISClass: the Poseidon configuration could not be saved.\n");
                rc = RETURN_ERROR;
            }
        }
    }
    else if(args[ARG_REMOVE])
    {
        APTR puc;

        psdLockReadPBase();
        puc = FindClass();
        psdUnlockPBase();

        if(puc)
        {
            /* psdRemClass() releases the phone's binding (if any) first.
             * Must be called without holding the Poseidon lock. */
            psdRemClass(puc);
            Say((CONST_STRPTR) CLASS_NAME " removed from Poseidon.\n");
        } else {
            Say((CONST_STRPTR) CLASS_NAME " was not loaded in Poseidon.\n");
            rc = RETURN_WARN;
        }

        if(!args[ARG_NOSAVE])
        {
            if(UnregisterInConfig())
            {
                Say((CONST_STRPTR) CLASS_NAME " removed from the Poseidon configuration, saved.\n");
            } else {
                PutStr((CONST_STRPTR) "RNDISClass: the Poseidon configuration could not be saved.\n");
                rc = RETURN_ERROR;
            }
        }
    }
    else
    {
        /* CHECK (also the default without arguments) */
        BOOL loaded = IsLoaded();
        BOOL incfg  = IsInConfig();

        Say(loaded ? (CONST_STRPTR) CLASS_NAME " is loaded in Poseidon.\n"
                   : (CONST_STRPTR) CLASS_NAME " is NOT loaded in Poseidon.\n");
        Say(incfg  ? (CONST_STRPTR) CLASS_NAME " is in the Poseidon configuration (loads at boot).\n"
                   : (CONST_STRPTR) CLASS_NAME " is NOT in the Poseidon configuration.\n");
        if(!loaded || !incfg)
        {
            rc = RETURN_WARN;
        }
    }

    CloseLibrary(PsdBase);
    FreeArgs(rda);
    return rc;
}
