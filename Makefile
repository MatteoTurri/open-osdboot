# osdboot-decomp. The build runs inside the osdboot-env Docker image (make setup).

DOCKER = docker run --rm --network none --user $(shell id -u):$(shell id -g) -e HOME=/tmp \
         -v "$(CURDIR):/work" osdboot-env

AS      = mipsel-linux-gnu-as -EL -march=r5900 -mabi=eabi -G0 -no-pad-sections -Iinclude
IOP_AS  = mipsel-linux-gnu-as -EL -march=r3000 -mabi=32 -no-pad-sections -Iinclude/iop
LD      = mipsel-linux-gnu-ld -EL
OBJCOPY = mipsel-linux-gnu-objcopy
# The .bss kept as assembly (asm/) and the binary pieces (assets/) are contiguous, exact
# ranges: give their sections the alignment of the original objects instead of gas's
# default of 16 everywhere (bss is 16, crt0 clears it with sq).
ALIGN   = $(OBJCOPY) --set-section-alignment .data=1 \
          --set-section-alignment .rodata=1 --set-section-alignment .bss=$(BSS_ALIGN)
BSS_ALIGN = 1
build/%.bss.s.o: BSS_ALIGN = 16
# The .bss of the SCE libraries starts with libpad's, aligned to 64.
build/asm/data/sce_libs.bss.s.o: BSS_ALIGN = 64
# In the launcher, with sifcmd's, aligned to 64 as well.
build/asm/launcher/data/sce_libs.bss.s.o: BSS_ALIGN = 64
# The bitmaps of the font built in are arrays aligned to 8, like the C objects around them.
build/assets/font_bitmaps.bin.o: ALIGN += --set-section-alignment .data=8

# Sony's OSDBOOT.ELF, the file the build makes (SONY_SHA1 in tools/extract.py as well).
SONY_SHA1 = 4157d125ad463d6c9ed1aea7fcbeb3081bef7866

.DELETE_ON_ERROR:

.PHONY: all setup env venv toolchain extract split build check format format-check diff progress progress-svg clean image \
        orig-missing

all: check

## Setup

setup: env toolchain

env:
	docker build --build-arg CLANG_FORMAT_VERSION=$$(python3 tools/format.py --version) -t osdboot-env docker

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
# The IOP reset images and those modules, as taken out of the original.
IOP_ORIG := build/orig/modrt.bin build/orig/modlinux.bin $(IOP_MODULES:build/%=build/orig/%)

extract: build/orig/osdboot.bin $(IOP_ORIG)

# The starting file: Sony's OSDBOOT.ELF or the osdboot.elf that circulates (tools/extract.py
# tells them apart by their content; on a file system that ignores case the two names are one).
ORIG_ELF := $(firstword $(wildcard orig/OSDBOOT.ELF orig/osdboot.elf))

build/orig/osdboot.bin: $(if $(ORIG_ELF),$(ORIG_ELF),orig-missing) tools/extract.py tools/xxtea.py \
		tools/nrv2e.py tools/patch.py tools/elf.py
	@python3 tools/extract.py $<

$(IOP_ORIG) &: build/orig/osdboot.bin tools/iopimg.py tools/elf.py
	@python3 tools/iopimg.py extract build/orig

orig-missing:
	@echo "error: neither orig/OSDBOOT.ELF nor orig/osdboot.elf is there: see Building in README.md" >&2; exit 1

# The split (asm/, assets/, expected/, the linker scripts) is made again when
# the splat configs or the symbol lists change.
SPLIT_IN = build/orig/osdboot.bin tools/split.py $(wildcard config/*.yaml config/*_addrs*.txt tools/splat_ext/*.py)

build/split.stamp: $(SPLIT_IN)
	@$(DOCKER) python3 tools/split.py
	@touch $@

split:
	@rm -f build/split.stamp
	@$(MAKE) --no-print-directory build/split.stamp

# The build in the container, with as many jobs as it has processors.
IMAGE_BUILD = make --no-print-directory -j$$(nproc) image
FORMAT_CHECK = python3 tools/format.py --check

build: build/split.stamp
	@$(DOCKER) sh -c '$(IMAGE_BUILD)'

# Format src/ and include/ with the pinned clang-format (tools/format.py); check checks the
# formatting first, in the container of its build.
format:
	@$(DOCKER) python3 tools/format.py

format-check:
	@$(DOCKER) $(FORMAT_CHECK)

# Check the formatting and build, then compare the rebuilt programs with Sony's, the SBIOS with
# the one of Sony's program, the IOP reset images and modules with those taken out of it, and the
# rebuilt OSDBOOT.ELF with Sony's file.
check: build/split.stamp $(IOP_ORIG)
	@$(DOCKER) sh -c '$(FORMAT_CHECK) && $(IMAGE_BUILD)'
	@same() { cmp -s build/$$1 $$2 && printf '%-13s OK\n' $$1 || { printf '%-13s differs%s\n' $$1 "$$3"; exit 1; }; }; \
	same launcher.bin build/orig/launcher.bin ' (make diff shows where)'; \
	same mod234_ee.bin assets/mod234_ee.bin; \
	same osdboot.bin build/orig/osdboot.bin ' (make diff shows where)'; \
	[ "$$(sha1sum < build/OSDBOOT.ELF | cut -d' ' -f1)" = "$(SONY_SHA1)" ] \
	    && echo "OSDBOOT.ELF   OK  $(SONY_SHA1)" || { echo "OSDBOOT.ELF   differs"; exit 1; }; \
	for m in $(notdir $(IOP_ORIG)); do same $$m build/orig/$$m; done

# After a failed check: the first difference in each program and the disassembly around it.
diff:
	@$(DOCKER) python3 tools/diff.py

progress:
	@$(DOCKER) python3 tools/progress.py

progress-svg:
	@$(DOCKER) python3 tools/progress.py --svg

# Generated files only: orig/, build/orig/, the downloads of make setup (build/dl/) and the
# toolchain stay.
clean:
	rm -rf asm assets expected
	find build -mindepth 1 -maxdepth 1 ! -name orig ! -name dl -exec rm -rf {} +

## Inside the container

# The objects of each program, from its linker script. The launcher also links objects of the main
# program (libkernl, libc). The code both programs copy elsewhere (srcfile, lbbyee) is linked apart
# and embedded as bytes, as the SBIOS is.
LAUNCHER_OBJ := $(shell grep -o 'build/[^ ()]*\.o' build/launcher.ld 2>/dev/null)
MAIN_OBJ     := $(shell grep -o 'build/[^ ()]*\.o' build/osdboot.ld 2>/dev/null)
# The constructor and destructor lists come from the tool chain's crtbegin.o and
# crtend.o. objcopy writes their symbol tables again: the old assembler counts
# fewer local symbols in them than they have, which our linker refuses. The
# lists libgcc reads are made global, so that they are found where they land.
CRT_DIR  := docker/toolchain/ee-gcc2.96-001003/lib/gcc-lib/ee/2.96-ee-001003-1
CRT_OBJ  := build/crt/crtbegin.o build/crt/crtend.o
CRT_GLOBALS := --globalize-symbol=__CTOR_LIST__ --globalize-symbol=__DTOR_LIST__ \
               --globalize-symbol=__EH_FRAME_BEGIN__
# The SBIOS (mod234_ee), linked from its objects in the order of config/sbios.txt
# by the Kit's linker.
SBIOS_OBJ        := $(patsubst %,build/%.o,$(shell grep -v '^\#' config/sbios.txt))
KIT_LD           := docker/toolchain/kit-gcc2.95.2/bin/ld

# The IOP images first: their chain (modules, packed images, loader) is the longest.
image: build/modrt.bin build/modlinux.bin build/OSDBOOT.ELF

build/asm/%.s.o: asm/%.s
	@mkdir -p $(dir $@)
	$(AS) -o $@ $<
	@$(ALIGN) $@

# The objects tools/cc.py makes depend on the line of config/compilers.txt of their source, kept
# in build/<source>.flags, which tools/cc.py --flags writes again only where the line changed; a C
# object also on the files it includes, as tools/cc.py lists them next to it (<obj>.d).
build/flags.stamp: config/compilers.txt tools/cc.py
	python3 tools/cc.py --flags
	@touch $@

build/%.flags: build/flags.stamp ;
.PRECIOUS: build/%.flags

-include $(shell find build/src -name '*.c.o.d' 2>/dev/null)

build/%.c.o: %.c build/%.c.flags tools/cc.py tools/elf.py
	python3 tools/cc.py $< $@

build/src/%.s.o: src/%.s build/src/%.s.flags tools/cc.py tools/elf.py
	python3 tools/cc.py $< $@

build/src/%.S.o: src/%.S build/src/%.S.flags tools/cc.py tools/elf.py
	python3 tools/cc.py $< $@

# A binary piece, with the labels of the symbols inside it.
define BINOBJ
@mkdir -p $(dir $@)
python3 tools/binobj.py $< $@ | $(AS) -o $@ -
@$(ALIGN) $@
endef

build/%.bin.o: %.bin tools/binobj.py build/splat/asset_labels.txt
	$(BINOBJ)

# The import tables of the IOP modules.
build/src/iop/%.s.o: src/iop/%.s include/iop/imports.inc include/iop/exports.inc
	@mkdir -p $(dir $@)
	$(IOP_AS) -o $@ $<

build/crt/%.o: $(CRT_DIR)/%.o
	@mkdir -p $(dir $@)
	$(OBJCOPY) $(CRT_GLOBALS) $< $@

# The main program embeds the launcher as built, not as extracted, the IOP
# reset images with the IOP modules built here, and the SBIOS built here; both
# programs embed the code they copy elsewhere (srcfile, lbbyee_stub) as built.
BUILT_PIECES := launcher modrt modlinux mod234_ee lbbyee_stub srcfile

$(BUILT_PIECES:%=build/assets/%.bin.o): build/assets/%.bin.o: build/%.bin tools/binobj.py \
		build/splat/asset_labels.txt
	$(BINOBJ)

build/assets/launcher/srcfile.bin.o: build/srcfile.bin tools/binobj.py build/splat/asset_labels.txt
	$(BINOBJ)

# The IOP code reboot.c sends to the IOP: its object as assembled, .text then
# .data, in the 128 bytes of the block it sends.
build/lbbyee_stub.bin: build/src/boot/lbbyee.s.o
	$(OBJCOPY) -O binary -j .text $< $@.text
	$(OBJCOPY) -O binary -j .data $< $@.data
	cat $@.text $@.data > $@
	truncate -s 128 $@
	rm $@.text $@.data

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
# IOPBTCONF and the modules built here; the key, the fourth word of the header and the
# build stamp come from the extracted image.
build/modrt/image.bin: $(MODRT_MODULES)
build/modlinux/image.bin: $(MODLINUX_MODULES)
build/modrt/image.bin build/modlinux/image.bin: build/%/image.bin: build/orig/%.bin \
		config/iop/%/romdir.txt config/iop/%/IOPBTCONF tools/iopimg.py tools/elf.py
	python3 tools/iopimg.py pack $@ $< config/iop/$*/romdir.txt config/iop/$*/IOPBTCONF \
	        $(filter %.irx,$^)

build/modrt/image.s.o build/modlinux/image.s.o: build/%/image.s.o: src/iop/udnl/image.s build/%/image.bin
	$(IOP_AS) -I build/$* -o $@ $<

# The symbols the linker script gives crt0 besides _gp, _end and the stack: the start
# of .bss and the size of the heap (-1: up to the stack). The launcher's also ends
# the second LoadExecPS2 routine, the last of its .text.
build/launcher.image.elf: $(LAUNCHER_OBJ) $(CRT_OBJ)
	$(LD) -T build/launcher.ld -T build/splat/launcher_undefined_syms_auto.txt \
	      -T build/splat/launcher_undefined_funcs_auto.txt -Map build/launcher.map \
	      --defsym _fbss=launcher_BSS_START --defsym _heap_size=0x2000 \
	      --defsym osd101_loadexec_end=launcher_TEXT_END -o $@

build/osdboot.image.elf: $(MAIN_OBJ) $(CRT_OBJ)
	$(LD) -T build/osdboot.ld -T build/splat/undefined_syms_auto.txt \
	      -T build/splat/undefined_funcs_auto.txt -Map build/osdboot.map \
	      --defsym _fbss=main_BSS_START --defsym _heap_size=-1 -o $@

build/launcher.bin: build/launcher.image.elf
	$(OBJCOPY) -O binary -j .launcher $< $@

build/osdboot.bin: build/osdboot.image.elf
	$(OBJCOPY) -O binary -j .main $< $@

# OSDBOOT.ELF: the wrapper (src/wrapper) with the program encrypted by the key in
# its source, linked by the SDK's ee-ld (config/wrapper.ld), then stripped by its
# ee-strip. Sony's file ends with zero bytes up to a multiple of 256, which
# neither of them writes.
EE_BIN      := docker/toolchain/ee-gcc2.96-001003/bin
WRAPPER_OBJ := $(CRT_DIR)/crtbegin.o build/src/wrapper/crt0.s.o build/src/wrapper/main.c.o \
               build/wrapper/image.o build/src/wrapper/syscall.s.o $(CRT_DIR)/crtend.o

build/wrapper/key.bin: build/src/wrapper/main.c.o
	@mkdir -p $(dir $@)
	$(OBJCOPY) -O binary -j .data $< $@

build/wrapper/image.bin: build/osdboot.bin build/wrapper/key.bin tools/xxtea.py
	python3 tools/xxtea.py $< build/wrapper/key.bin $@

# The encrypted program, 16-byte aligned in .data. The June assembler has no .incbin, so the
# build's assembles it: no .pdr, and its empty .bss aligned to 1 as in Sony's file (ee-ld leaves
# out the .MIPS.abiflags and .gnu.attributes it adds).
build/wrapper/image.o: src/wrapper/image.s build/wrapper/image.bin
	$(AS) -mno-pdr -I build/wrapper -o $@ $<
	@$(OBJCOPY) --set-section-alignment .bss=1 $@

build/wrapper/OSDBOOT.link.elf: $(WRAPPER_OBJ) config/wrapper.ld $(EE_BIN)/ee-ld
	$(EE_BIN)/ee-ld -T config/wrapper.ld -Map build/wrapper/OSDBOOT.map -o $@ $(WRAPPER_OBJ)

build/OSDBOOT.ELF: build/wrapper/OSDBOOT.link.elf $(EE_BIN)/ee-strip
	$(EE_BIN)/ee-strip -o $@ $<
	truncate -s %256 $@

$(EE_BIN)/ee-ld $(EE_BIN)/ee-strip:
	@echo "error: $@ is missing: run make toolchain" >&2; exit 1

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
                imports.s.o)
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
# EESYNC's file is padded to its place in the ROMDIR image
build/eesync.irx: IRXFLAGS = --pad
# LIBSD, MODHSYN, MODMIDI and both MCMAN versions place all common symbols in .bss.
build/libsd.irx build/modhsyn.irx build/modmidi.irx build/mcman_226.irx build/mcman_227.irx: IRXFLAGS = -G 0
$(IOP_MODULES): tools/irx.py tools/elf.py
	python3 tools/irx.py $(IRXFLAGS) $@ $(filter %.o,$^)

# The reset images: the loader (UDNL), with the cache routines of LOADCORE, linked with the packed
# image. They have no ModuleInfo, and are padded to their place in osdboot.
UDNL_OBJ := $(addprefix build/src/iop/udnl/,execobj.c.o romdir.c.o) build/src/iop/loadcore/cache.s.o \
            $(addprefix build/src/iop/udnl/,unpack.c.o udnl.c.o imports.s.o)
build/modrt.bin build/modlinux.bin: build/%.bin: $(UDNL_OBJ) build/%/image.s.o tools/irx.py tools/elf.py
	python3 tools/irx.py --pad $@ $(filter %.o,$^)
# The function UDNL keeps as assembly (INCLUDE_ASM).
build/src/iop/udnl/execobj.c.o: src/iop/udnl/nonmatching/loadrelelf.s
