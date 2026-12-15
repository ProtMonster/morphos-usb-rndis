#!/usr/bin/env python3
# Copyright (c) 2026 ProtMonster (Bertold Mayer). Licence: MIT (see LICENSE).
# Generates installer/Install (the MorphOS Installer script).
# English part ASCII, Hungarian block ISO-8859-2 (keep it that way).
# Usage, from anywhere:  python3 scripts/mkinstall.py
import os
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
head = r'''; $VER: rndis.class installer 1.1 (15.12.2026)
; Installer script for rndis.class - Android USB tethering (RNDIS) for MorphOS
; Copyright (c) 2026 ProtMonster (Bertold Mayer). Licence: MIT (see LICENSE).
;
; Nothing is written to MOSSYS:. The class goes to SYS:Classes/USB, the helper
; RNDISClass to SYS:C. RNDISClass registers the class with Poseidon and saves
; the Poseidon configuration, so the user does not have to add it by hand in
; Prefs > USB > Classes.
;
; User levels:
;   Novice  - raised to Average (Novice would skip the Install/Uninstall
;             question and take its default without asking).
;   Average - only the Install/Uninstall question, everything else default.
;   Expert  - every step can be overridden: install or skip the class and
;             RNDISClass, choose their directories, register or not;
;             when uninstalling, each step is asked separately.
;
; The last page is the Installer's own "installation complete" page
; (exit with text, no (quiet)), which has a single button.
;
; Texts: English first, then a Hungarian block chosen by @language.
; Character set: ASCII, except the "magyar" block, which is ISO-8859-2
; (the codeset of a Hungarian MorphOS system). Keep the bytes as they are.
;
(set @app-name "rndis.class")
(set @default-dest "SYS:")

;----------------------------------------------------------------------
; English texts (default)

(set #t_welcome
	(cat
		"Welcome to the installer of rndis.class 1.1.\n\n"
		"With this driver MorphOS can use the USB tethering (\"USB internet sharing\") "
		"of Android phones that use RNDIS, for example the Samsung Galaxy series.\n\n"
		"The installer copies:\n"
		"  rndis.class -> SYS:Classes/USB\n"
		"  RNDISClass  -> SYS:C\n"
		"and registers the class with Poseidon (the USB stack).\n\n"
		"Please close Prefs > USB before you continue."
	)
)
(set #t_already "rndis.class is already installed.\n\nWhat do you want to do?")
(set #t_update "Install / update")
(set #t_uninstall "Uninstall")
(set #t_modehelp "Install / update: copies the files and registers the class with Poseidon.\n\nUninstall: removes the class from Poseidon and deletes the files. The network interface (if you created one) must be removed in Prefs > Network.")
(set #t_yes "Yes")
(set #t_no "No")
(set #t_askcls "Install rndis.class (the driver)?")
(set #t_askclshelp "rndis.class is the Poseidon class (driver) for RNDIS phones. Without it nothing works; skip it only if you have copied it yourself.")
(set #t_wherecls "Where should rndis.class be copied?\n(Default and recommended: SYS:Classes/USB)")
(set #t_asktool "Install RNDISClass?")
(set #t_asktoolhelp "RNDISClass is a small Shell command that registers rndis.class with Poseidon (RNDISClass ADD), removes it (REMOVE) or shows its state (CHECK). The installer uses it to register the class.")
(set #t_wheretool "Where should RNDISClass be copied?\n(Default and recommended: SYS:C)")
(set #t_askreg "Register rndis.class with Poseidon and save the USB configuration?")
(set #t_askreghelp "Poseidon only loads classes from MOSSYS:Classes/USB by itself. Registering adds rndis.class to its configuration, so it is loaded at every boot. The old configuration is kept once as ENVARC:Sys/poseidon.prefs.rndisbak.")
(set #t_cpcls "Copying rndis.class")
(set #t_cptool "Copying RNDISClass")
(set #t_reg "Registering rndis.class with Poseidon...")
(set #t_regok "rndis.class is registered with Poseidon and the USB configuration is saved.\n\n")
(set #t_regfail "rndis.class could not be registered with Poseidon automatically.\nPlease add rndis.class in Prefs > USB > Classes, then press Save.\n\n")
(set #t_regskip "rndis.class was not registered with Poseidon. Later: \"RNDISClass ADD\" in Shell, or add it in Prefs > USB > Classes and press Save.\n\n")
(set #t_wasloaded "An older rndis.class is still in memory: reboot the computer to use the new version.\n\n")
(set #t_net
	(cat
		"Last step, only once: add the network interface by hand.\n\n"
		"{B}usbrndis.device{N} is a virtual SANA-II device: it is provided by rndis.class and only exists "
		"while the phone is connected. It is NOT in SYS:Devs/Networks and NOT in the device list "
		"of Prefs > Network, so do not look for it there: type its name.\n\n"
		"1. Connect the phone with a USB cable and switch on USB tethering on the phone.\n"
		"2. Open Prefs > Network, page Network Interfaces, and click Add Device... at the bottom.\n"
		"3. In the window Add a 3rd Party Device type  {B}usbrndis.device{N}  in the Device field "
		"(do not use the file requester button, it is not a file), leave Unit at 0, click Add.\n"
		"4. A new group {B}usbrndis.device:0{N} appears with an interface (ethN): tick it and choose Dynamic IP Address (DHCP).\n"
		"5. Untick the other Ethernet interface (for example eth0): only one can be ticked. loopback stays ticked.\n"
		"6. Press Save (not only Use).\n\n"
		"After that the connection comes back by itself whenever the phone is connected and tethering is on."
	)
)
(set #t_askrmreg "Remove rndis.class from Poseidon and from its configuration?")
(set #t_askrmreghelp "Unloads the class (the phone is released) and removes its entry from the saved Poseidon configuration. Nothing else in the configuration is changed.")
(set #t_askrmcls "Delete SYS:Classes/USB/rndis.class?")
(set #t_askrmtool "Delete SYS:C/RNDISClass?")
(set #t_rmhelp "Answer No to keep the file.")
(set #t_rmregok "rndis.class has been removed from Poseidon and its configuration.\n\n")
(set #t_rmfail "rndis.class may still be in the Poseidon configuration: open Prefs > USB > Classes, remove it and press Save.\n\n")
(set #t_rmdone "Uninstall finished.\nIf you added the usbrndis.device interface, remove it in Prefs > Network (select it, Remove, Save).\nReboot to unload the class from memory.")
'''

hun = r'''
;----------------------------------------------------------------------
; Magyar szövegek (ISO-8859-2)

(if (= @language "magyar")
	(
		(set #t_welcome
			(cat
				"Üdvözöl az rndis.class 1.1 telepítője.\n\n"
				"Ezzel a driverrel a MorphOS használni tudja az RNDIS-t használó Android "
				"telefonok USB-internetmegosztását, például a Samsung Galaxy sorozatét.\n\n"
				"A telepítő átmásolja:\n"
				"  rndis.class -> SYS:Classes/USB\n"
				"  RNDISClass  -> SYS:C\n"
				"és regisztrálja a class-t a Poseidonban (az USB rendszerben).\n\n"
				"Folytatás előtt zárd be a Prefs > USB ablakot, ha nyitva van."
			)
		)
		(set #t_already "Az rndis.class már telepítve van.\n\nMit szeretnél tenni?")
		(set #t_update "Telepítés / frissítés")
		(set #t_uninstall "Eltávolítás")
		(set #t_modehelp "Telepítés / frissítés: átmásolja a fájlokat és regisztrálja a class-t a Poseidonban.\n\nEltávolítás: kiveszi a class-t a Poseidonból és törli a fájlokat. A hálózati interfészt (ha létrehoztad) a Beállítások > Hálózat alatt kell törölni.")
		(set #t_yes "Igen")
		(set #t_no "Nem")
		(set #t_askcls "Telepítsem az rndis.class-t (a drivert)?")
		(set #t_askclshelp "Az rndis.class az RNDIS telefonok Poseidon class-a (drivere). Nélküle semmi sem működik; csak akkor hagyd ki, ha már magad bemásoltad.")
		(set #t_wherecls "Hová másoljam az rndis.class-t?\n(Alapértelmezett és ajánlott: SYS:Classes/USB)")
		(set #t_asktool "Telepítsem az RNDISClass parancsot?")
		(set #t_asktoolhelp "Az RNDISClass egy kis Shell parancs: regisztrálja az rndis.class-t a Poseidonban (RNDISClass ADD), eltávolítja (REMOVE), vagy kiírja az állapotát (CHECK). A telepítő is ezzel regisztrál.")
		(set #t_wheretool "Hová másoljam az RNDISClass parancsot?\n(Alapértelmezett és ajánlott: SYS:C)")
		(set #t_askreg "Regisztráljam az rndis.class-t a Poseidonban, és mentsem az USB beállításokat?")
		(set #t_askreghelp "A Poseidon magától csak a MOSSYS:Classes/USB mappából tölt be class-okat. A regisztrálás beírja az rndis.class-t a beállításaiba, így minden indításkor betöltődik. A régi beállításról egyszer másolat készül: ENVARC:Sys/poseidon.prefs.rndisbak.")
		(set #t_cpcls "Az rndis.class másolása")
		(set #t_cptool "Az RNDISClass másolása")
		(set #t_reg "Az rndis.class regisztrálása a Poseidonban...")
		(set #t_regok "Az rndis.class regisztrálva van a Poseidonban, az USB beállítások elmentve.\n\n")
		(set #t_regfail "Az rndis.class-t nem sikerült automatikusan regisztrálni a Poseidonban.\nAdd hozzá kézzel: Beállítások > USB > Classes, majd Mentés.\n\n")
		(set #t_regskip "Az rndis.class nincs regisztrálva a Poseidonban. Később: \"RNDISClass ADD\" a Shellben, vagy Beállítások > USB > Classes, majd Mentés.\n\n")
		(set #t_wasloaded "Egy régebbi rndis.class még a memóriában van: indítsd újra a gépet az új verzióhoz.\n\n")
		(set #t_net
			(cat
				"Utolsó lépés, csak egyszer kell: a hálózati interfész kézi felvétele.\n\n"
				"Az {B}usbrndis.device{N} virtuális SANA-II eszköz: az rndis.class hozza létre, és csak akkor létezik, "
				"amikor a telefon csatlakoztatva van. NINCS benne a SYS:Devs/Networks mappában, és a "
				"Beállítások > Hálózat eszközlistájában sem, ezért ne ott keresd: a nevét be kell írni.\n\n"
				"1. Csatlakoztasd a telefont USB kábellel, és kapcsold be rajta az USB-internetmegosztást.\n"
				"2. Nyisd meg a Beállítások > Hálózat ablakot, a Network Interfaces lapon kattints alul az Add Device... gombra.\n"
				"3. Az Add a 3rd Party Device ablakban a Device mezőbe írd be:  {B}usbrndis.device{N}  "
				"(a fájlválasztó gombot ne használd, ez nem fájl), a Unit maradjon 0, majd Add.\n"
				"4. Megjelenik egy új {B}usbrndis.device:0{N} csoport egy interfésszel (ethN): pipáld be, és válaszd a Dynamic IP Address (DHCP) lehetőséget.\n"
				"5. A másik Ethernet interfészről (például eth0) vedd ki a pipát: egyszerre csak egy lehet bepipálva. A loopback maradjon bepipálva.\n"
				"6. Nyomd meg a Save gombot (ne csak a Use-t).\n\n"
				"Ezután a kapcsolat magától visszajön, valahányszor a telefon csatlakozik és be van kapcsolva a megosztás."
			)
		)
		(set #t_askrmreg "Vegyem ki az rndis.class-t a Poseidonból és a beállításaiból?")
		(set #t_askrmreghelp "Kiveszi a class-t a memóriából (a telefon leválik), és törli a bejegyzését a mentett Poseidon beállításokból. Mást nem változtat a beállításokon.")
		(set #t_askrmcls "Töröljem a SYS:Classes/USB/rndis.class fájlt?")
		(set #t_askrmtool "Töröljem a SYS:C/RNDISClass fájlt?")
		(set #t_rmhelp "Nem = a fájl megmarad.")
		(set #t_rmregok "Az rndis.class kikerült a Poseidonból és a beállításaiból.\n\n")
		(set #t_rmfail "Az rndis.class lehet, hogy még a Poseidon beállításai között van: Beállítások > USB > Classes, töröld, majd Mentés.\n\n")
		(set #t_rmdone "Az eltávolítás kész.\nHa felvetted az usbrndis.device interfészt, töröld a Beállítások > Hálózat alatt (kijelölés, Törlés, Mentés).\nIndítsd újra a gépet, hogy a class kikerüljön a memóriából.")
	)
)
'''

body = r'''
;----------------------------------------------------------------------
; Main part

(welcome #t_welcome)

; Novice mode skips every question (also Install/Uninstall) and takes the
; defaults, so raise it to Average. Expert stays Expert.
(if (= @user-level 0) (user 1))
(set #expert (= @user-level 2))

(set #mode 1)
(if (exists "SYS:Classes/USB/rndis.class" (noreq))
	(if (= 1
			(askchoice
				(prompt #t_already)
				(help #t_modehelp)
				(choices #t_update #t_uninstall)
				(default 0)
			)
		)
		(set #mode 2)
	)
)

(if (= #mode 2)
	; ---------------- Uninstall ----------------
	(
		; Average: do everything. Expert: ask for each step.
		(set #rmreg 1)
		(set #rmcls 1)
		(set #rmtool 1)
		(if #expert
			(
				(set #rmreg
					(askbool (prompt #t_askrmreg) (help #t_askrmreghelp)
						(choices #t_yes #t_no) (default 1)))
				(if (exists "SYS:Classes/USB/rndis.class" (noreq))
					(set #rmcls
						(askbool (prompt #t_askrmcls) (help #t_rmhelp)
							(choices #t_yes #t_no) (default 1)))
				)
				(if (exists "SYS:C/RNDISClass" (noreq))
					(set #rmtool
						(askbool (prompt #t_askrmtool) (help #t_rmhelp)
							(choices #t_yes #t_no) (default 1)))
				)
			)
		)

		; RNDISClass must run before it is deleted.
		(set #rmmsg "")
		(if #rmreg
			(if (exists "SYS:C/RNDISClass" (noreq))
				(if (>= (run "SYS:C/RNDISClass REMOVE QUIET >NIL:") 10)
					(set #rmmsg #t_rmfail)
					(set #rmmsg #t_rmregok)
				)
				(set #rmmsg #t_rmfail)
			)
		)
		(if #rmcls
			(delete "SYS:Classes/USB/rndis.class" (optional "nofail" "force"))
		)
		(if #rmtool
			(delete "SYS:C/RNDISClass" (optional "nofail" "force"))
		)

		; Installer's own last page, one button
		(exit (cat #rmmsg #t_rmdone))
	)
)

; ---------------- Install / update ----------------

(set #clsdir "SYS:Classes/USB")
(set #tooldir "SYS:C")
(set #docls 1)
(set #dotool 1)

; Was the class already loaded before we copy the new file?
; (CHECK returns 0 only if it is loaded and in the configuration)
(set #wasloaded 0)
(if (exists "SYS:C/RNDISClass" (noreq))
	(if (= 0 (run "SYS:C/RNDISClass CHECK QUIET >NIL:"))
		(set #wasloaded 1)
	)
)

; Expert: install or skip each file, and choose where it goes
(if #expert
	(
		(set #docls
			(askbool (prompt #t_askcls) (help #t_askclshelp)
				(choices #t_yes #t_no) (default 1)))
		(if #docls
			(set #clsdir
				(askdir (prompt #t_wherecls) (help @askdir-help)
					(default #clsdir) (newpath)))
		)
		(set #dotool
			(askbool (prompt #t_asktool) (help #t_asktoolhelp)
				(choices #t_yes #t_no) (default 1)))
		(if #dotool
			(set #tooldir
				(askdir (prompt #t_wheretool) (help @askdir-help)
					(default #tooldir) (newpath)))
		)
	)
)

(if #docls
	(
		(if (= #clsdir "SYS:Classes/USB")
			(
				(makedir "SYS:Classes" (optional "nofail"))
				(makedir "SYS:Classes/USB" (optional "nofail"))
			)
			(makedir #clsdir (optional "nofail"))
		)
		(copyfiles
			(prompt #t_cpcls)
			(help @copyfiles-help)
			(source "Classes/USB/rndis.class")
			(dest #clsdir)
			(optional "force")
		)
	)
)
(if #dotool
	(
		(makedir #tooldir (optional "nofail"))
		(copyfiles
			(prompt #t_cptool)
			(help @copyfiles-help)
			(source "C/RNDISClass")
			(dest #tooldir)
			(optional "force")
		)
	)
)

; Which RNDISClass and which class file to use for the registration
(set #tool "")
(if #dotool
	(set #tool (tackon #tooldir "RNDISClass"))
	(if (exists "SYS:C/RNDISClass" (noreq))
		(set #tool "SYS:C/RNDISClass")
	)
)
(set #clsfile (tackon #clsdir "rndis.class"))

(set #doreg 0)
(if (and (<> #tool "") (exists #clsfile (noreq)))
	(set #doreg 1)
)
(if (and #expert #doreg)
	(set #doreg
		(askbool (prompt #t_askreg) (help #t_askreghelp)
			(choices #t_yes #t_no) (default 1)))
)

(set #donemsg #t_regskip)
(if #doreg
	(
		(working #t_reg)
		(if (= 0 (run (cat "\"" #tool "\" ADD QUIET FILE=\"" #clsfile "\" >NIL:")))
			(set #donemsg #t_regok)
			(set #donemsg #t_regfail)
		)
	)
)
(if (= #wasloaded 1)
	(set #donemsg (cat #donemsg #t_wasloaded))
)

; Installer's own last page, one button
(exit (cat #donemsg #t_net))
'''

with open(os.path.join(ROOT, 'installer', 'Install'), 'wb') as f:
    # {B}/{N}: MUI text escapes ESC b (bold) / ESC n (normal), written as the
    # real ESC byte, because Installer strings have no escape for it.
    def mui(t):
        return t.replace('{B}', '\x1bb').replace('{N}', '\x1bn')
    f.write(mui(head).encode('ascii'))
    f.write(mui(hun).encode('iso-8859-2'))
    f.write(mui(body).encode('ascii'))
print("ok")
