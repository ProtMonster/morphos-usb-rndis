#
# Makefile for rndis.class (MorphOS)
#
# Native build on MorphOS (SDK installed):   make
# Cross build on Linux (ppc-morphos-gcc):    make CC=ppc-morphos-gcc
# Debug build (kprintf output):              make DEBUG=1
# Release drawer (dist/usb-rndis):          make package
#
# Result: rndis.class  -> copy to SYS:Classes/USB/
#         RNDISClass   -> copy to SYS:C/ (registers the class with Poseidon)
#

CC      ?= gcc
STRIP   ?= $(subst gcc,strip,$(CC))

# On MorphOS "gcc" is the native compiler. If make's built-in default "cc"
# is used, switch to gcc.
ifeq ($(CC),cc)
CC := gcc
endif

# -noixemul         : use libnix (no ixemul.library needed)
# -nostartfiles     : a library has no C startup code
# -fno-toplevel-reorder / -fno-reorder-functions:
#                     keep LibNoExecute() as the first code in the file
# -mcpu=750         : runs on G3, G4 and G5 (G4/G5 are supersets)
# -Wno-int-conversion: tag lists pass pointers as ULONG (normal Amiga style)
# -DUSE_INLINE_STDARG: varargs calls like psdGetAttrs(...) become inline
#                     macros that use OUR library base variable ("ps")
#                     instead of a global PsdBase from the link library
CFLAGS  = -O2 -Wall -Wno-pointer-sign -Wno-int-conversion -noixemul -mcpu=750 \
          -fno-toplevel-reorder -fno-reorder-functions -fno-strict-aliasing \
          -DUSE_INLINE_STDARG
LDFLAGS = -noixemul -nostartfiles -Wl,-e,LibNoExecute
LIBS    = -lc -labox

ifdef DEBUG
CFLAGS += -DDEBUG=1
LIBS   += -ldebug
endif

TARGET  = rndis.class
# lib.o MUST come first (contains LibNoExecute and the ROMTag).
OBJS    = src/lib.o src/rndis.class.o src/dev.o src/if_urndis.o src/debug.o
HEADERS = $(wildcard src/*.h)

TOOL    = RNDISClass
TOOLCFLAGS = -O2 -Wall -Wno-pointer-sign -Wno-int-conversion -noixemul -mcpu=750

all: $(TARGET) $(TOOL)

# Helper that registers the class with Poseidon (used by the installer)
$(TOOL): tools/RNDISClass.c
	$(CC) $(TOOLCFLAGS) -o $@.db $< 
	$(STRIP) --remove-section=.comment -o $@ $@.db

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@.db $(OBJS) $(LIBS)
	$(STRIP) --remove-section=.comment -o $@ $@.db

src/%.o: src/%.c $(HEADERS)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET) $(TARGET).db $(TOOL) $(TOOL).db
	rm -rf dist

# Release drawer, same layout as usb-rndis.lha on Aminet:
#   dist/usb-rndis.info, dist/usb-rndis/{Install, *.guide, C, Classes/USB,
#   Docs, Licences, Source}, plus dist/usb-rndis.readme.
# Pack it on MorphOS with:  cd dist  +  lha -r a usb-rndis.lha usb-rndis usb-rndis.info
PKG = dist/usb-rndis

package: all
	rm -rf dist
	mkdir -p $(PKG)/C $(PKG)/Classes/USB $(PKG)/Docs $(PKG)/Licences \
	         $(PKG)/Source/src $(PKG)/Source/tools
	cp installer/usb-rndis.info installer/usb-rndis.readme dist/
	cp installer/Install installer/Install.info $(PKG)/
	cp usb-rndis.guide usb-rndis.hu.guide $(PKG)/
	cp installer/usb-rndis.guide.info installer/usb-rndis.hu.guide.info $(PKG)/
	cp $(TOOL) $(PKG)/C/
	cp $(TARGET) $(PKG)/Classes/USB/
	cp readme.md readme.hu.md $(PKG)/Docs/
	cp LICENSE.APL $(PKG)/Licences/LICENSE.AROS.txt
	cp LEGAL.BSD $(PKG)/Licences/LICENSE.OpenBSD.txt
	cp LICENSE $(PKG)/Licences/LICENSE.MIT.txt
	cp CHANGES.md $(PKG)/Docs/
	cp Makefile $(PKG)/Source/
	cp src/*.c src/*.h $(PKG)/Source/src/
	cp tools/RNDISClass.c $(PKG)/Source/tools/

.PHONY: all clean package
