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

## License

The tools, build files and documentation are MIT ([`LICENSE`](LICENSE)). The decompiled sources
in `src/` and the headers in `include/` reconstruct software by Sony Computer Entertainment; no
rights over them are claimed. Third-party code keeps its own license (see
[`docs/upstream.md`](docs/upstream.md)).
