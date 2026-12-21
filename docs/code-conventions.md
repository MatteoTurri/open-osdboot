# Code conventions

Run `make` after every change: it checks the formatting and builds `build/OSDBOOT.ELF`. Nothing
compares the result with Sony's file: a change is tested by booting it.

- Formatting: `make format` (clang-format). Third-party code in `src/zlib`, `src/libc`,
  `src/libm`, `src/libgcc` and `src/sunrpc` is left as upstream wrote it.
- Comments: English, `/* */`, about what the code does. A short header at the top of each file.
- Markers at the end of the line, from the decompilation; a change may remove what they mark:
  - `/* NOTE: bug: ... */` for a bug of the original not fixed yet
  - `/* unused, but part of the layout */`
  - `/* redundant as written */`
- Debug traces compiled out in the release build are `DPRINTF((...))`, enabled per file.
- Names: SCE's own names in the SDK libraries and IOP modules; `snake_case` with a module prefix
  (`ld_`, `cnf_`, `hdd_`, ...) for osdboot's own code. `func_`/`D_` only where the purpose is
  unknown.
- Headers sit next to their sources; SDK headers are in `include/sce`, `include/iop` and
  `include/common`.
- Hand-written assembly is in `.s` files next to the C, with numbered registers and
  `.set noreorder`.
