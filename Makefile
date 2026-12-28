# open-osdboot. The build runs inside the osdboot-env Docker image (make setup).

DOCKER = docker run --rm --network none --user $(shell id -u):$(shell id -g) -e HOME=/tmp \
         -v "$(CURDIR):/work" osdboot-env

AS      = mipsel-linux-gnu-as -EL -march=r5900 -mabi=eabi -G0 -no-pad-sections -Iinclude
IOP_AS  = mipsel-linux-gnu-as -EL -march=r3000 -mabi=32 -no-pad-sections -Iinclude/iop \
          --defsym OSDBOOT_DEBUG=$(DEBUG)
LD      = mipsel-linux-gnu-ld -EL --orphan-handling=error
OBJCOPY = mipsel-linux-gnu-objcopy
STRIP   = mipsel-linux-gnu-strip

.DELETE_ON_ERROR:

.PHONY: all setup env venv toolchain build format format-check clean image orig-missing FORCE

all: build

## Setup

setup: env toolchain

env:
	docker build -t osdboot-env docker

toolchain:
	python3 tools/fetch_toolchain.py

# The pinned clang-format on the host, in .venv (gitignored), for tools/format.py outside the container.
venv:
	@[ -x .venv/bin/python ] || python3 -m venv .venv
	@.venv/bin/pip install -q --disable-pip-version-check clang-format==$$(python3 tools/format.py --version)
	@echo "venv       $$(.venv/bin/clang-format --version)"

## Build

# The IOP modules built here, put into the reset images.
SHARED_MODULES   := build/eesync.irx build/eesync2.irx build/romdrv.irx build/sifcmd.irx \
                    build/sifman.irx build/sio2man.irx build/stdio.irx build/timemani.irx \
                    build/sysclib.irx build/ioman.irx build/fileio.irx build/threadman.irx \
                    build/loadcore.irx build/modload.irx build/padman.irx
MODRT_MODULES    := build/atad.irx build/bbsys101.irx build/dev9.irx build/hdd.irx build/loadfile.irx \
                    build/mcman_226.irx build/mcserv_214.irx \
                    build/pfs.irx build/usbd.irx build/usbkb.irx build/cdvdfsv_227.irx build/cdvdman_227.irx $(SHARED_MODULES)
MODLINUX_MODULES := build/bbsys102.irx build/bbsys103.irx build/dmarelay.irx build/iopintr.irx \
                    build/rmman.irx build/rmman2.irx build/mcman_227.irx build/mcserv_215.irx \
                    build/libsd.irx build/modmidi.irx build/modhsyn.irx build/osdsdrdrv.irx build/cdvdstm.irx build/cdvdfsv_232.irx build/cdvdman_232.irx $(SHARED_MODULES)
IOP_MODULES      := $(sort $(MODRT_MODULES) $(MODLINUX_MODULES))

# The bitmaps of the font come from the original file: Sony's OSDBOOT.ELF or the osdboot.elf
# that circulates (tools/extract.py tells them apart by their content; on a file system that
# ignores case the two names are one).
ORIG_ELF := $(firstword $(wildcard orig/OSDBOOT.ELF orig/osdboot.elf))

build/orig/font.bin: $(if $(ORIG_ELF),$(ORIG_ELF),orig-missing) tools/extract.py tools/xxtea.py \
		tools/nrv2e.py tools/elf.py
	@python3 tools/extract.py $< $@

orig-missing:
	@echo "error: neither orig/OSDBOOT.ELF nor orig/osdboot.elf is there: see Building in README.md" >&2; exit 1

# make DEBUG=1: the debug build, with the log on the screen (src/boot/dbg.h).
DEBUG ?= 0
ifeq ($(filter 0 1,$(DEBUG)),)
$(error DEBUG must be 0 or 1, not '$(DEBUG)')
endif

# The build in the container, with as many jobs as it has processors.
IMAGE_BUILD = make --no-print-directory -j$$(nproc) image DEBUG=$(DEBUG)
FORMAT_CHECK = python3 tools/format.py --check

# Check the formatting and build build/osdboot.elf.
build: build/orig/font.bin
	@$(DOCKER) sh -c '$(FORMAT_CHECK) && $(IMAGE_BUILD)'

# Format src/ and include/ with the pinned clang-format (tools/format.py).
format:
	@$(DOCKER) python3 tools/format.py

format-check:
	@$(DOCKER) $(FORMAT_CHECK)

# Generated files only: build/orig/ and the downloads of make setup (build/dl/) stay.
clean:
	find build -mindepth 1 -maxdepth 1 ! -name orig ! -name dl -exec rm -rf {} +

## Inside the container

# The objects of each program, from the lists of their sources.
OSDBOOT_OBJ  := $(patsubst %,build/%.o,$(shell grep -v '^#' config/osdboot.txt))
LAUNCHER_OBJ := $(patsubst %,build/%.o,$(shell grep -v '^#' config/launcher.txt))
# The SBIOS (mod234_ee), linked from its objects in the order of config/sbios.txt
# by the Kit's linker.
SBIOS_OBJ    := $(patsubst %,build/%.o,$(shell grep -v '^#' config/sbios.txt))
KIT_LD       := docker/toolchain/kit-gcc2.95.2/bin/ld

# The IOP images first: their chain (modules, packed images, loader) is the longest.
image: build/modrt.bin build/modlinux.bin build/osdboot.elf

# The objects tools/cc.py makes, with the compiler and flags of config/compilers.txt; a C object
# also depends on the files it includes, as tools/cc.py lists them next to it (<obj>.d).
-include $(shell find build/src -name '*.c.o.d' 2>/dev/null)

build/%.c.o: %.c config/compilers.txt tools/cc.py tools/elf.py | build/include/debug_build.h
	python3 tools/cc.py $< $@

# The choice of make DEBUG=1 for the sources, rewritten only when it changes: what includes it
# is rebuilt then.
DEBUG_BUILD_H = \#define OSDBOOT_DEBUG $(DEBUG)
build/include/debug_build.h: FORCE
	@mkdir -p $(dir $@)
	@echo '$(DEBUG_BUILD_H)' | cmp -s - $@ || echo '$(DEBUG_BUILD_H)' > $@

build/src/%.s.o: src/%.s config/compilers.txt tools/cc.py tools/elf.py
	python3 tools/cc.py $< $@

build/src/%.S.o: src/%.S config/compilers.txt tools/cc.py tools/elf.py
	python3 tools/cc.py $< $@

# The import and export tables of the IOP modules; a debug build adds entries to some.
build/src/iop/%.s.o: src/iop/%.s include/iop/imports.inc include/iop/exports.inc build/include/debug_build.h
	@mkdir -p $(dir $@)
	$(IOP_AS) -o $@ $<

# The pieces the programs carry, put in by .incbin, which only binutils' assembler has.
PIECES_OBJ := build/src/boot/pieces.s.o build/src/gfx/bitmaps.s.o build/src/sce/libkernl/alarm/srcfile.s.o

build/src/boot/pieces.s.o: build/mod234_ee.bin build/modrt.bin build/modlinux.bin build/lbbyee_stub.bin \
		build/launcher.bin
build/src/gfx/bitmaps.s.o: build/orig/font.bin
build/src/sce/libkernl/alarm/srcfile.s.o: build/srcfile.bin
$(PIECES_OBJ): build/%.s.o: %.s
	@mkdir -p $(dir $@)
	$(AS) -I build -o $@ $<

# The IOP code reboot.c sends to the IOP: its object as assembled, .text then
# .data, in the 128 bytes of the block it sends.
build/lbbyee_stub.bin: build/src/boot/lbbyee.s.o
	$(OBJCOPY) -O binary -j .text $< $@.text
	$(OBJCOPY) -O binary -j .data $< $@.data
	cat $@.text $@.data > $@
	rm $@.text $@.data
	@[ $$(stat -c %s $@) -le 128 ] || { echo "error: $@ is larger than the 128 bytes reboot.c sends" >&2; exit 1; }
	truncate -s 128 $@

# The fixed alarm calls libkernl copies into the kernel (srcfile), in both
# programs: linked where they run, their .text and .data.
SRCFILE_OBJ := build/src/sce/libkernl/alarm/alarm.c.o build/src/sce/libkernl/alarm/handler.s.o

build/srcfile.elf: $(SRCFILE_OBJ) config/srcfile.ld
	$(LD) -T config/srcfile.ld -Map build/srcfile.map -o $@ $(SRCFILE_OBJ)

build/srcfile.bin: build/srcfile.elf
	$(OBJCOPY) -O binary -j .text -j .data $< $@

# The SBIOS: its objects made into one relocatable object, linked at 0 by
# config/sbios.ld, then written as the file ld_boot reads, with the relocations
# the relocatable object keeps (tools/sbios.py).
build/sbios.o: $(SBIOS_OBJ) config/sbios.txt
	$(KIT_LD) -r -o $@ $(SBIOS_OBJ)

build/sbios.elf: build/sbios.o config/sbios.ld
	$(KIT_LD) -T config/sbios.ld -Map build/sbios.map -o $@ build/sbios.o

build/mod234_ee.bin: build/sbios.elf build/sbios.o tools/sbios.py tools/elf.py
	python3 tools/sbios.py $@ build/sbios.elf build/sbios.o

# The IOP reset images: the loader (UDNL) linked with the packed image of the modules,
# made by tools/iopimg.py from the files and dates of config/iop/<image>/romdir.txt, its
# IOPBTCONF and the modules built here.
build/modrt/image.bin: $(MODRT_MODULES)
build/modlinux/image.bin: $(MODLINUX_MODULES)
build/modrt/image.bin build/modlinux/image.bin: build/%/image.bin: config/iop/%/romdir.txt \
		config/iop/%/IOPBTCONF tools/iopimg.py tools/elf.py
	python3 tools/iopimg.py pack $@ config/iop/$*/romdir.txt config/iop/$*/IOPBTCONF $(filter %.irx,$^)

build/modrt/image.s.o build/modlinux/image.s.o: build/%/image.s.o: src/iop/udnl/image.s build/%/image.bin
	$(IOP_AS) -I build/$* -o $@ $<

# The two programs, osdboot itself (program.elf) and the launcher, linked by their scripts in
# config/.
build/launcher.elf: $(LAUNCHER_OBJ) config/launcher.ld
	$(LD) -T config/launcher.ld -Map build/launcher.map -o $@ $(LAUNCHER_OBJ)

build/program.elf: $(OSDBOOT_OBJ) config/osdboot.ld
	$(LD) -T config/osdboot.ld -Map build/program.map -o $@ $(OSDBOOT_OBJ)

build/launcher.bin: build/launcher.elf
	$(OBJCOPY) -O binary -j .launcher $< $@

build/program.bin: build/program.elf
	$(OBJCOPY) -O binary -j .main $< $@

# osdboot.elf: the wrapper (src/wrapper) with the program encrypted by the key in
# its source, linked by config/wrapper.ld.
WRAPPER_OBJ := build/src/wrapper/crt0.s.o build/src/wrapper/main.c.o build/wrapper/image.o \
               build/src/wrapper/syscall.s.o

build/wrapper/key.bin: build/src/wrapper/main.c.o
	@mkdir -p $(dir $@)
	$(OBJCOPY) -O binary -j .data $< $@

build/wrapper/image.bin: build/program.bin build/wrapper/key.bin tools/xxtea.py
	python3 tools/xxtea.py $< build/wrapper/key.bin $@

build/wrapper/image.o: src/wrapper/image.s build/wrapper/image.bin
	$(AS) -I build/wrapper -o $@ $<

build/wrapper/osdboot.link.elf: $(WRAPPER_OBJ) config/wrapper.ld
	$(LD) -T config/wrapper.ld -Map build/wrapper/osdboot.map -o $@ $(WRAPPER_OBJ)

build/osdboot.elf: build/wrapper/osdboot.link.elf
	$(STRIP) -o $@ $<

# Each IOP module is linked from its objects, in the order given.
build/atad.irx: $(addprefix build/src/iop/atad/,atad.c.o exports.s.o atadebug.c.o atamode.c.o imports.s.o)
# The three BBSYS modules link the DES routines of src/iop/bbsys; BBSYS102 and BBSYS103 also its
# random generator and the header of the authentication image.
BBSYS_OBJ := $(addprefix build/src/iop/bbsys/,des.c.o random.c.o header.c.o)
build/bbsys101.irx: build/src/iop/bbsys/des.c.o \
                    $(addprefix build/src/iop/bbsys101/,record.c.o driver.c.o exports.s.o imports.s.o)
build/bbsys102.irx: build/src/iop/bbsys102/bbsys102.c.o $(BBSYS_OBJ) build/src/iop/bbsys102/imports.s.o
build/bbsys103.irx: build/src/iop/bbsys103/image.c.o $(BBSYS_OBJ) \
                    $(addprefix build/src/iop/bbsys103/,record.c.o driver.c.o exports.s.o imports.s.o)
# The CDVD modules link the memcpy of src/iop/cdvdman.
CDVD_MEMCPY := build/src/iop/cdvdman/memcpy.s.o
build/cdvdfsv_227.irx: build/src/iop/cdvdfsv_227/cdvdfsv.c.o $(CDVD_MEMCPY) \
                       $(addprefix build/src/iop/cdvdfsv_227/,exports.s.o imports.s.o)
build/cdvdfsv_232.irx: build/src/iop/cdvdfsv_232/cdvdfsv.c.o $(CDVD_MEMCPY) \
                       $(addprefix build/src/iop/cdvdfsv_232/,exports.s.o imports.s.o)
build/cdvdman_227.irx: $(addprefix build/src/iop/cdvdman_227/,cdvdman.c.o cdvd.c.o cdvdapi.c.o cdsearch.c.o) \
                       $(CDVD_MEMCPY) $(addprefix build/src/iop/cdvdman_227/,exports.s.o imports.s.o)
build/cdvdman_232.irx: $(addprefix build/src/iop/cdvdman_232/,cdvdman.c.o cdvdapi.c.o cdsearch.c.o) \
                       $(CDVD_MEMCPY) $(addprefix build/src/iop/cdvdman_232/,exports.s.o cdvd.c.o imports.s.o)
build/cdvdstm.irx: $(addprefix build/src/iop/cdvdstm/,cdvdstm.c.o eestream.c.o) $(CDVD_MEMCPY) \
                   $(addprefix build/src/iop/cdvdstm/,exports.s.o imports.s.o)
build/dev9.irx: $(addprefix build/src/iop/dev9/,dev9.c.o exports.s.o speed.c.o pcmcia.c.o expbay.c.o smap.c.o \
                log.c.o imports.s.o)
build/dmarelay.irx: $(addprefix build/src/iop/dmarelay/,dmarelay.c.o imports.s.o)
build/eesync.irx: build/src/iop/eesync/eesync.c.o
build/eesync2.irx: $(addprefix build/src/iop/eesync2/,eesync2.c.o exports.s.o imports.s.o)
build/fileio.irx: $(addprefix build/src/iop/fileio/,fileio.c.o fileserv.c.o iopheap.c.o iopinfo.c.o imports.s.o)
build/hdd.irx: $(addprefix build/src/iop/hdd/,hdd.c.o list.c.o cache.c.o des.c.o journal.c.o free.c.o misc.c.o \
               apa.c.o imports.s.o)
build/ioman.irx: $(addprefix build/src/iop/ioman/,ioman.c.o exports.s.o imports.s.o)
build/iopintr.irx: $(addprefix build/src/iop/iopintr/,iopintr.c.o imports.s.o)
build/libsd.irx: $(addprefix build/src/iop/libsd/,exports.s.o libsd.c.o effect.c.o effattr.c.o zerobuf.c.o \
                 spu2init.c.o init.c.o voice.c.o block.c.o trans.c.o batch.c.o note.c.o coreattr.c.o \
                 transcb.c.o irqcb.c.o imports.s.o)
build/loadcore.irx: $(addprefix build/src/iop/loadcore/,start.s.o loadcore.c.o execobj.c.o cache.s.o \
                    exports.s.o imports.s.o)
build/loadfile.irx: $(addprefix build/src/iop/loadfile/,loadfile.c.o loadelf.c.o heap.c.o imports.s.o)
# Both versions of MCMAN, and of MCSERV, have the same files.
MCMAN_OBJ := exports.s.o mcman.c.o mcsio2.c.o ps2mc.c.o ps1mc.c.o mccache.c.o badblock.c.o mcdev.c.o \
             imports.s.o
build/mcman_226.irx: $(addprefix build/src/iop/mcman_226/,$(MCMAN_OBJ))
build/mcman_227.irx: $(addprefix build/src/iop/mcman_227/,$(MCMAN_OBJ))
MCSERV_OBJ := exports.s.o mcserv.c.o imports.s.o
build/mcserv_214.irx: $(addprefix build/src/iop/mcserv_214/,$(MCSERV_OBJ))
build/mcserv_215.irx: $(addprefix build/src/iop/mcserv_215/,$(MCSERV_OBJ))
build/modhsyn.irx: $(addprefix build/src/iop/modhsyn/,modhsyn.c.o init.c.o bank.c.o channel.c.o events.c.o \
                   voices.c.o notes.c.o curves.c.o lfo.c.o random.c.o sound.c.o pitch_ramp.c.o \
                   volume_ramp.c.o pan_ramp.c.o exports.s.o imports.s.o)
build/modload.irx: $(addprefix build/src/iop/modload/,modload.c.o reboot.c.o exports.s.o romfile.c.o list.c.o \
                   imports.s.o)
build/modmidi.irx: $(addprefix build/src/iop/modmidi/,modmidi.c.o sequence.c.o events.c.o track.c.o tempo.c.o \
                   song.c.o exports.s.o imports.s.o)
build/osdsdrdrv.irx: $(addprefix build/src/iop/osdsdrdrv/,osdsdrdrv.c.o rpc.c.o callbacks.c.o midi_rpc.c.o \
                     midi.c.o sound.c.o imports.s.o)
build/padman.irx: $(addprefix build/src/iop/padman/,padman.c.o paddata.c.o sio2cmds.c.o mouse.c.o digital.c.o \
                  analog.c.o negicon.c.o joystick.c.o konamigun.c.o namcogun.c.o jogcon.c.o config.c.o \
                  rpc.c.o exports.s.o imports.s.o)
build/pfs.irx: $(addprefix build/src/iop/pfs/,pfs.c.o list.c.o misc.c.o cache.c.o inode.c.o block.c.o \
               bitmap.c.o journal.c.o super.c.o dir.c.o attr.c.o imports.s.o _udivdi3.c.o _umoddi3.c.o)
build/rmman.irx: $(addprefix build/src/iop/rmman/,rmman.c.o rpc.c.o exports.s.o imports.s.o)
build/rmman2.irx: $(addprefix build/src/iop/rmman2/,rmman2.c.o rpc.c.o exports.s.o imports.s.o)
build/romdrv.irx: $(addprefix build/src/iop/romdrv/,romdrv.c.o exports.s.o imports.s.o)
build/sifcmd.irx: $(addprefix build/src/iop/sifcmd/,sifcmd.c.o sifrpc.c.o exports.s.o imports.s.o)
build/sifman.irx: $(addprefix build/src/iop/sifman/,sifman.c.o exports.s.o imports.s.o)
build/sio2man.irx: $(addprefix build/src/iop/sio2man/,sio2man.c.o exports.s.o imports.s.o)
build/stdio.irx: $(addprefix build/src/iop/stdio/,stdio.c.o exports.s.o fdio.c.o imports.s.o)
build/sysclib.irx: $(addprefix build/src/iop/sysclib/,sysclib.c.o exports.s.o stdioexp.s.o prnt.c.o ctype.c.o \
                   mem.c.o string.c.o setjmp.s.o sprintf.c.o wmem.s.o stdiostub.c.o imports.s.o)
build/threadman.irx: $(addprefix build/src/iop/threadman/,thbase.c.o thevent.c.o thsemap.c.o thmsgbx.c.o \
                     thvpool.c.o thfpool.c.o alarm.c.o list.c.o heap.c.o exports.s.o firstbit.s.o \
                     thrdman.s.o imports.s.o)
build/timemani.irx: $(addprefix build/src/iop/timemani/,timemani.c.o exports.s.o imports.s.o)
build/usbd.irx: $(addprefix build/src/iop/usbd/,exports.s.o hub.c.o host.c.o version.c.o usbd.c.o driver.c.o \
                imports.s.o)
build/usbkb.irx: $(addprefix build/src/iop/usbkb/,usbkb.c.o imports.s.o)
$(IOP_MODULES): tools/irx.py tools/elf.py
	python3 tools/irx.py $@ $(filter %.o,$^)

# The reset images: the loader (UDNL), with the cache routines of LOADCORE, linked with the packed
# image. They have no ModuleInfo, and are padded to a multiple of 16 bytes: osdboot sends them
# by SIF DMA.
UDNL_OBJ := $(addprefix build/src/iop/udnl/,execobj.c.o romdir.c.o) build/src/iop/loadcore/cache.s.o \
            $(addprefix build/src/iop/udnl/,unpack.c.o udnl.c.o imports.s.o)
build/modrt.bin build/modlinux.bin: build/%.bin: $(UDNL_OBJ) build/%/image.s.o tools/irx.py tools/elf.py
	python3 tools/irx.py --pad $@ $(filter %.o,$^)
