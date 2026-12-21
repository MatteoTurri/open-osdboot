# osdboot-decomp

A matching decompilation of `osdboot`, the loader of the PlayStation BB Navigator (PSBBN),
installed as `__system/p2lboot/osdboot.elf` on the HDD. It resets the IOP with its own set of
modules, loads the Linux kernel from the HDD and boots it, or hands over to OSDSYS through a
small launcher linked into it.

The sources rebuild Sony's `OSDBOOT.ELF` byte for byte with the original compilers. No Sony
binaries are included: you need your own copy of the file.

## Status

Complete. Everything is built from source:

- osdboot itself, the launcher, and the code both copy elsewhere (the Linux boot stub, the IOP
  module loader, the alarm handlers libkernl installs in the kernel);
- the SCE libraries (libkernl, libgraph, libpad, libdma, libcdvd, libmc, libscf, libusbkb);
- the third-party code: zlib 1.1.4, newlib's libc and libm, libgcc, the XDR routines of Sun RPC
  and XXTEA;
- the SBIOS (`mod234_ee`) the Linux kernel calls;
- the two IOP reset images, `modrt` and `modlinux`, with their loader UDNL and all 42 IOP module
  builds (38 modules, four of them in two versions);
- the XXTEA wrapper of `OSDBOOT.ELF`.

One function of UDNL is still assembly.

![Progress](docs/progress/bars.svg)

![Map](docs/progress/map.svg)

`make progress` prints the table by module.

## Toolchains

| Part | Compiler |
|---|---|
| osdboot, launcher, zlib, newlib, libgcc, libgraph, libcdvd | ee-gcc 2.96-ee-001003 (June 2001), `-O2 -G0` |
| libkernl, libpad, libdma, libmc, libscf, libusbkb | ee-gcc 2.9-ee-991111 |
| IOP modules | iop-gcc 2.8.1 or ee-gcc 2.9-ee-991111 |
| SBIOS | the PS2 Linux Kit's gcc 2.95.2 and binutils 2.9EE |
| `OSDBOOT.ELF` wrapper | ee-gcc 2.96-ee-001003, `-Os` |

The flags of every file are in `config/compilers.txt`.

| File | SHA1 |
|---|---|
| Sony's `OSDBOOT.ELF` (decrypted) | `4157d125ad463d6c9ed1aea7fcbeb3081bef7866` |
| the program it carries | `95045912fb2c04f40f4fd5482f640b0364b09f1d` |
| the circulating `osdboot.elf` | `d9c3886d954c0490994179ea4380b7a7ccafd1ee` |
| the same, inside the PSBBN Definitive Project loader | `f650994e442b1da33999191556a2208e7b9bac16` |

## Building

You need an x86-64 Linux with `git`, `make`, `curl`, Python 3.12 or later, and Docker with buildx,
usable without `sudo`. `make setup` downloads the compilers and builds the Docker images; the build
itself runs offline.

```sh
sudo apt install git make curl python3 docker.io docker-buildx
sudo usermod -aG docker $USER    # then log out and back in
git clone https://github.com/MatteoTurri/osdboot-decomp.git
cd osdboot-decomp
```

Put one of these in `orig/`:

- `orig/OSDBOOT.ELF`: Sony's file, decrypted from `SYSTEM/P2LBOOT/OSDBOOT.XLF` on the PSBBN 0.32
  installation disc;
- `orig/osdboot.elf`: the file that circulates. It is krHACKen's build for non-Sony hard disks
  (Sony's program with a 6-byte HDD patch, repacked with UCL NRV2E); `tools/extract.py` unpacks it
  and removes the patch.

To get `osdboot.elf` from the
[PSBBN Definitive Project](https://github.com/CosmicScale/PSBBN-Definitive-Project):

```sh
mkdir -p orig && cd orig
curl -LO 'https://archive.org/download/psbbn-definitive-patch-v4.1/psbbn-definitive-patch-v4.2.0.tar.gz'
tar xzf psbbn-definitive-patch-v4.2.0.tar.gz './__system/p2lboot/osdboot.elf'
mv __system/p2lboot/osdboot.elf . && rm -r __system psbbn-definitive-patch-v4.2.0.tar.gz
cd ..
```

Then:

```sh
make setup    # build image and compilers, a few minutes
make          # extract, split, build and compare
```

`make` checks the formatting, builds everything and prints one `OK` line for each program, the
SBIOS, the two IOP images and every IOP module, ending with the SHA1 of `OSDBOOT.ELF`.

Other targets: `make diff` (the first difference after a failed check), `make format`,
`make progress`, `make progress-svg`, `make clean`.

A few pieces are not built and are taken from your file: the font bitmaps, the `.reginfo` of the
program, and the key and build stamp of each IOP reset image.

## Layout

| Path | Contents |
|---|---|
| `src/boot/` | entry point, boot sequence, kernel loader, IOP reboot, config files |
| `src/fs/` | file layer: memory card, HDD partitions, ext2, files in memory |
| `src/dev/` | DEV9 power-up and SMAP self test |
| `src/gfx/`, `src/ui/` | GS setup, font, boot menu, pad and keyboard input |
| `src/auth/` | boot authentication, DES, encrypted packages |
| `src/launcher/` | the launcher left behind to start OSDSYS |
| `src/wrapper/` | the wrapper of `OSDBOOT.ELF` |
| `src/sce/` | the SCE libraries, one file per SCE object |
| `src/sbios/` | the SBIOS |
| `src/iop/` | UDNL and the IOP modules, one directory per build |
| `src/zlib/`, `src/libc/`, `src/libm/`, `src/libgcc/`, `src/sunrpc/` | third-party code |
| `include/` | SDK headers (`sce/`, `iop/`, `common/`) and a few standard headers |
| `config/` | splat configs, symbol lists, compiler flags, linker scripts, IOP image contents |
| `tools/` | extraction, split, compiler driver, IOP linker and image packer, progress |
| `docker/` | build images and the PS2 Linux Kit toolchain |

See [`docs/code-conventions.md`](docs/code-conventions.md) for how the code is written and
[`docs/upstream.md`](docs/upstream.md) for where the third-party code comes from.

## References

- [splat](https://github.com/ethteck/splat), [spimdisasm](https://github.com/Decompollaborate/spimdisasm)
  and [rabbitizer](https://github.com/Decompollaborate/rabbitizer)
- [decomp.me's compilers](https://github.com/decompme/compilers)
- [ps2sdk](https://github.com/ps2dev/ps2sdk), for register and function names
- The PS2 SDK discs on archive.org ([ps2_sdks](https://archive.org/details/ps2_sdks),
  [PS2_SDK_CD-ROM_DUMPS](https://archive.org/details/PS2_SDK_CD-ROM_DUMPS)): the June 2001
  toolchain (DTL-S2324) and the 2.9-ee-991111 sources
- [GNU binutils](https://sourceware.org/binutils/), from which the June assembler and linker are
  rebuilt
- The PS2 Linux kernel of the PSBBN Definitive Project, for DMARELAY's interface and the meaning
  of the IOP interrupts
- [UCL](https://www.oberhumer.com/opensource/ucl/) and krHACKen's ATADpatcher, for the
  circulating `osdboot.elf`

## License

The tools, build files and documentation are MIT ([`LICENSE`](LICENSE)). The decompiled sources
in `src/` and the headers in `include/` reconstruct software by Sony Computer Entertainment; no
rights over them are claimed. Third-party code keeps its own license: zlib, newlib (BSD-style and
fdlibm), libgcc (GPL 2 or later with the runtime exception), Sun RPC, and the XXTEA reference code
by Wheeler and Needham. The changes `tools/build_ee_as.py` and `tools/build_ee_ld.py` make to
binutils are GPL 2.
