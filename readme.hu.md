# rndis.class MorphOS-hez

Poseidon USB class (driver), amellyel a MorphOS használni tudja az
**Android telefonok USB-internetmegosztását** (RNDIS). A hálózati rendszer
felé **`usbrndis.device`** néven, SANA-II eszközként jelenik meg.

Fejlesztési és tesztkörnyezet: Samsung Galaxy A56 (USB ID `04e8:6863`,
RNDIS vezérlő interfész `E0/01/03`), MorphOS 3.22, PowerPC
(Power Mac G5, Mac mini G4).

Az AROS `rndis.class` portja (ami az OpenBSD `urndis` driveren alapul),
MorphOS-specifikus illesztéssel és több protokolljavítással.

## Állapot

1.1-es verzió. Power Mac G5-ön (MorphOS 3.22) Samsung Galaxy A56-tal tesztelve:
a DHCP működik, kb. 6,8 MB/s letöltés és 3,8 MB/s feltöltés.

## Követelmények

* MorphOS 3.x Poseidon USB rendszerrel (tesztelve: MorphOS 3.22, poseidon.library 4.6)
* Android telefon, amely RNDIS-t használ az USB-megosztáshoz (a legtöbb Samsung ilyen)
* Adatátvitelre alkalmas USB kábel (nem csak töltő kábel)

## Telepítés

Futtasd az `Install` szkriptet a MorphOS Installerrel (Shellből:
`Installer Install`). Az `rndis.class` a `SYS:Classes/USB/` mappába, az
`RNDISClass` a `SYS:C/` mappába kerül, a telepítő pedig regisztrálja a
class-t a Poseidonban (a Poseidon magától csak a `MOSSYS:Classes/USB`
mappában keres), és elmenti az USB beállításokat. Expert módban minden lépés
kihagyható vagy módosítható (mappák, regisztrálás).

Telepítés előtt zárd be a *Beállítások → USB* ablakot, ha nyitva van.

Kézi telepítés: másold át a két fájlt, majd futtasd az `RNDISClass ADD`
parancsot (vagy vedd fel a class-t a *Beállítások → USB → Classes* alatt, és
mentsd).

### Hálózati interfész (egyszer, kézzel)

Az **`usbrndis.device`** virtuális SANA-II eszköz: az `rndis.class` hozza
létre, és csak akkor létezik, amikor a telefon csatlakozik. **Nincs** benne a
`SYS:Devs/Networks` mappában, és a *Beállítások → Hálózat* eszközlistájában
sem, ezért a nevét be kell írni:

1. Csatlakoztasd a telefont USB kábellel, és kapcsold be rajta:
   *Beállítások → Kapcsolatok → Mobil hotspot és internetmegosztás → USB-internetmegosztás*.
   A Trident naplójában ennek kell megjelennie:
   `'...' linked to usbrndis.device unit 0, MAC ...`.
2. Nyisd meg a *Beállítások → Hálózat* ablakot, a **Network Interfaces**
   lapon kattints alul az **Add Device...** gombra.
3. Az **Add a 3rd Party Device** ablakban a **Device** mezőbe írd be:
   `usbrndis.device` (a fájlválasztó gombot ne használd, ez nem fájl).
   A **Unit** maradjon `0`, majd **Add**.
4. Megjelenik egy új `usbrndis.device:0` csoport egy interfésszel (`ethN`):
   pipáld be, és válaszd a **Dynamic IP Address (DHCP)** lehetőséget.
5. A másik Ethernet interfészről (például `eth0`) vedd ki a pipát: egyszerre
   csak egy lehet bepipálva. A `loopback` maradjon bepipálva.
6. Nyomd meg a **Save** gombot (ne csak a *Use*-t).

Ezután a kapcsolat magától visszajön, valahányszor a telefon csatlakozik, és be
van kapcsolva rajta a megosztás.

(Kipróbáltuk az `ENVARC:Sys/interface.prefs` programból való írását: a fájl
jó lett, de a MorphOS még újraindítás után sem használta, amíg a beállítást
egyszer el nem mentettük a *Beállítások → Hálózat* ablakban. Ezért ez a lépés
kézi marad.)

## Hibaelhárítás

* **A telefon nem kötődik be.** Nyisd meg a *Beállítások → USB* ablakot, és
  nézd meg az üzenetnaplót. Bedugáskor a telefon először fájlátviteli (MTP)
  módban jelenik meg, és más class-ok (például `ptp.class`, `cdcacm.class`)
  is lefoglalhatják. Amint bekapcsolod az USB-internetmegosztást, a telefon
  RNDIS módban újracsatlakozik, és az `rndis.class` beköti:
  `'...' linked to usbrndis.device unit 0, MAC ...`.
* **A class nincs a Poseidon listájában.** Futtasd Shellben az
  `RNDISClass CHECK` parancsot. Ha azt írja, hogy a class nincs betöltve vagy
  nincs a beállításokban, zárd be a *Beállítások → USB* ablakot, és futtasd az
  `RNDISClass ADD` parancsot.
* **Nincs IP cím.** Ellenőrizd, hogy az `usbrndis.device` interfész be van-e
  pipálva a *Beállítások → Hálózat* alatt, DHCP-re van-e állítva, és hogy a
  beállítás **mentve** van-e.
* **Kihúztad és visszadugtad.** A kapcsolat néhány másodperc múlva magától
  visszajön, nincs teendő.
* **"RNDIS handshake failed" az USB naplóban.** Kapcsold ki és be a
  megosztást a telefonon, vagy dugd ki és be a kábelt.

## Eltávolítás

Futtasd újra a telepítőt, és válaszd az *Eltávolítás* lehetőséget. Kiveszi a
class-t a Poseidonból, és törli az `rndis.class` és az `RNDISClass` fájlt. Az
`usbrndis.device` interfészt a *Beállítások → Hálózat* alatt kézzel töröld,
majd indítsd újra a gépet.

## RNDISClass

    RNDISClass ADD [NOSAVE] [QUIET] [FILE=SYS:Classes/USB/rndis.class]
    RNDISClass REMOVE [NOSAVE] [QUIET]
    RNDISClass CHECK [QUIET]

Az `ADD` betölti a class-t a Poseidonba, felajánlja neki a már csatlakoztatott
eszközöket, felveszi a Poseidon beállításai közé, és elmenti őket
(`ENVARC:Sys/poseidon.prefs` és `ENV:Sys/poseidon.prefs`), így a class minden
indításkor betöltődik. A `REMOVE` kiveszi a memóriából és a beállításokból.
A `CHECK` 0-t ad vissza, ha a class be van töltve *és* a beállításokban is
benne van, egyébként 5-öt (WARN).

Az `ADD`/`REMOVE` előtt zárd be a *Beállítások → USB* ablakot: a nyitott
ablak a class lista saját példányát tartja.

Működése: a `psdAddClass()` önmagában csak betölti a class-t; a Poseidon a
class listát a beállításaiban tartja (class-onként egy `FORM UCLS` a
`FORM STKC` alatt), és a beállítások minden írásakor kidob minden class-t,
aminek nincs ott bejegyzése. Ezért az `RNDISClass` felveszi a hiányzó `UCLS`
bejegyzéseket (minden éppen betöltött class-hoz), és minden futó USB
vezérlőhöz egy `UHWD` bejegyzést, mást nem töröl, és csak ezután ment. Az első
mentés előtt a régi fájlról másolat készül: `ENVARC:Sys/poseidon.prefs.rndisbak`.

## Támogatott eszközök

Minden USB eszköz, amelynek RNDIS vezérlő interfésze

* class `E0` / subclass `01` / protocol `03` (Wireless RNDIS), vagy
* class `02` / subclass `02` / protocol `FF` (CDC-ACM stílusú RNDIS),

és tartozik hozzá egy CDC-Data (class `0A`) interfész. Ilyenek az RNDIS
megosztás módban lévő Android telefonok és a Linux `g_ether`/`g_multi`
gadgetek. A CDC-NCM-et használó telefonokhoz (például Google Pixel 6 és
újabbak) másik driver kell.

## Fordítás

MorphOS-en, telepített SDK-val:

    make

Keresztfordítás Linuxon (például az `amigadev/crosstools:ppc-morphos`
Docker image-dzsel):

    make CC=ppc-morphos-gcc

Debug változat `kprintf()` kimenettel:

    make DEBUG=1

Kiadási könyvtár a `dist/` mappában (ugyanolyan elrendezés, mint az Aminet csomag):

    make package

MorphOS-en a `dist/` mappában csomagold be:
`lha -r a usb-rndis.lha usb-rndis usb-rndis.info`.

### A tároló felépítése

* `src/` - a class (library + SANA-II device + RNDIS protokoll)
* `tools/RNDISClass.c` - a Poseidon regisztráló parancs
* `installer/` - Installer szkript, ikonok és az Aminet readme
* `scripts/mkinstall.py` - előállítja az `installer/Install` fájlt (angol + magyar)
* `scripts/mkguide.py` - a readme-kből előállítja az AmigaGuide fájlokat
* `readme.md`, `readme.hu.md`, `usb-rndis.guide`, `usb-rndis.hu.guide` - dokumentáció

A readme-k módosítása után futtasd: `python3 scripts/mkguide.py`; a telepítő
szövegeinek módosítása után: `python3 scripts/mkinstall.py` (az
`installer/Install` fájlt ne kézzel szerkeszd: a magyar része ISO-8859-2).

## Változások az AROS driverhez képest

* MorphOS library/device belépési pontok (68k regiszteres ABI, `FUNCARRAY_32BIT_NATIVE`).
* A munkataszk `NewCreateTask()`-kal indul, natív PowerPC kódként.
* A SANA-II másoló callbackek a 68k emulációs interfészen keresztül hívódnak.
* Az RNDIS vezérlő kérések a valódi vezérlő interfész számát használják (eddig fixen 0 volt).
* Az RNDIS SET/QUERY üzenetek a tartalmukkal együtt mennek ki (a csomagszűrő
  értéke eddig el sem jutott a telefonhoz).
* A csomagszűrő tartalmazza a DIRECTED bitet; a válaszok lekérdezése
  újrapróbálkozással; keepalive és állapotüzenetek kezelése; kérésazonosító
  ellenőrzése.
* Nulla hosszú csomag helyett egybájtos kitöltés a bulk OUT csatornán.
* Sikertelen kézfogásnál a bekötés meghiúsul, és bekerül a Poseidon naplóba.
* A hálózati rendszer a telefon bedugása előtt is meg tudja nyitni a unitot.
* Újracsatlakozás-biztos: a telefon MAC címét a beérkező keretekből tanulja meg,
  és minden kimenő unicast keretnél azt használja (az Android minden
  megosztásnál új MAC-et választ, a hálózati rendszer ARP gyorsítótárában pedig
  még a régi van).
* Több apró javítás (hibakódok, egy hiányzó `Permit()`, megválaszolatlan
  sikertelen írások, ...).

## Dokumentáció

* `readme.md` - angol leírás
* `readme.hu.md` - ez a fájl (magyar)
* `usb-rndis.guide`, `usb-rndis.hu.guide` - AmigaGuide változatok MorphOS-hez
  (a magyar ISO-8859-2 kódolású), a csomag főkönyvtárában
* `installer/usb-rndis.readme` - az Aminet readme
* `CHANGES.md` - változások az eredeti AROS/OpenBSD kódhoz képest

## Szerző és licenc

Szerző: ProtMonster (Bertold Mayer). MorphOS 3.22-n, Samsung Android
telefonnal tesztelve.

A projekthez írt részeket bárki bármire felhasználhatja (MIT licenc). Az
AROS-ból és OpenBSD-ből átvett kód az eredeti licence alatt marad, az eredeti
közleményekkel együtt:

| Fájlok | Licenc |
|---|---|
| `src/dev.c`, `src/dev.h`, `src/rndis.class.c`, `src/rndis.class.h`, `src/rndis.h`, `src/debug.c`, `src/debug.h` | AROS Public License 1.1 (`LICENSE.APL`): az AROS `rndis.class`-ból származik, a változások a `CHANGES.md` fájlban |
| `src/if_urndis.c`, `src/if_urndisreg.h` | ISC/BSD (`LEGAL.BSD`): az OpenBSD `urndis` driverből származik |
| `src/lib.c`, `src/compat.h`, `tools/RNDISClass.c`, `scripts/`, `installer/`, `Makefile`, dokumentáció | MIT (`LICENSE`) |

Mindez "ahogy van" alapon, mindenféle garancia nélkül.

A port (MorphOS illesztés, protokolljavítások, RNDISClass, telepítő és
dokumentáció) Claude, az Anthropic MI asszisztense közreműködésével készült,
valódi gépen a szerző tesztelte.
