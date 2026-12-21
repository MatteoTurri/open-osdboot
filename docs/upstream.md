# Third-party code

| Directory | Source | Changes |
|---|---|---|
| `src/zlib` | zlib 1.1.4 | `gzio.c`: no `fdopen`, no header on write, no `gzdopen` |
| `src/libc`, `src/libm` | newlib, December 2000 | `malloc` locking for EE threads |
| `src/libc/machine/r5900` | newlib of ee-gcc 2.9-ee-991111 | short loops padded with `nop`s |
| `src/libgcc` | gcc, July 2000 | Sony's `fp-bit.c`; SCE thread hooks |
| `src/sunrpc` | glibc 2.2.4 `xdr.c`, `xdr_mem.c` | minimal headers |
| `src/auth/encpack.c`, `src/wrapper/main.c` | XXTEA (Wheeler and Needham) | 32-bit words |
| `src/gfx/dbgfont.c` | font8x8 by Daniel Hepper, public domain | 0x21-0x7e only |

The SCE libraries in `src/sce` are split along the objects of the SDK archives and use SCE's
names, taken from the debug info of SLES-50386, the Kingdom Hearts link map, ICO and the SDK
headers.
