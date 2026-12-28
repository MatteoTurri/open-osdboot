# open-osdboot

`osdboot` is the loader of the PlayStation BB Navigator (PSBBN), installed as
`__system/p2lboot/osdboot.elf` on the HDD. It resets the IOP with its own modules, loads the Linux
kernel from the HDD and boots it, or hands over to OSDSYS.

The code comes from [osdboot-decomp](https://github.com/MatteoTurri/osdboot-decomp), a matching
decompilation that rebuilds Sony's file byte for byte. This repository starts from that code and
changes it: fixes and new features.

## Building

You need an x86-64 Linux with `git`, `make`, `curl`, Python 3.12 or later, and Docker with buildx,
usable without `sudo`.

```sh
git clone https://github.com/MatteoTurri/open-osdboot.git
cd open-osdboot
```

The bitmaps of the font built in are taken from an original file, so put one in `orig/`: Sony's
`OSDBOOT.ELF` (decrypted) or the `osdboot.elf` of the [PSBBN Definitive Project](https://github.com/CosmicScale/PSBBN-Definitive-Project):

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
make          # build/OSDBOOT.ELF
```

`make DEBUG=1` builds a version that shows its log on the screen. Until the IOP is reset and the
log can be drawn, the whole screen takes the color of each step: magenta (the wrapper), blue
(osdboot starts), yellow (IOP reset), green (IOP back). On an error it stops, with the message in
the log or a red screen. `make` without `DEBUG=1` goes back to the normal build.

## Arguments

| Argument | Default | |
|---|---|---|
| `--kernel`, `-k` | `pfs0:/p2lboot/vmlinux` | the Linux kernel |
| `--ramdisk`, `-rd` | none | the initial RAM disk |
| `--module`, `-m` | `234` | the set of modules for the IOP |
| `--root`, `-rt` | `/dev/hda1` | the root partition: `/dev/hdaN` is `__linux.N` |
| `--ntsc`, `-n`; `--pal`, `-p`; `--vga`, `-v` | `--ntsc` | the screen mode of osdboot and of the kernel |
| `--crtmode` | that of `--ntsc`, `--pal` or `--vga` | the screen mode of the kernel, as in its `crtmode=` option; osdboot follows it, except for `dtv` |
| `--console` | `/dev/null` | the console of `init`; when given, the kernel shows its text console |

The first argument not in the table and everything after it are added to the kernel options.

For example, to boot PS2 Linux from `__linux.3`:

```
--root /dev/hda3 --crtmode ntsc1 --console /dev/console
```

## License

The tools, build files and documentation are MIT ([`LICENSE`](LICENSE)). The decompiled sources
in `src/` and the headers in `include/` reconstruct software by Sony Computer Entertainment; no
rights over them are claimed. Third-party code keeps its own license (see
[`docs/upstream.md`](docs/upstream.md)).
