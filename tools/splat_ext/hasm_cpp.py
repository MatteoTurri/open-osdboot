"""splat segment type hasm_cpp: an assembly source in src/ that goes through the
C preprocessor, a .S file (newlib's R5900 routines). It is a hasm subsegment
whose source and object are <name>.S and <name>.S.o instead of <name>.s and
<name>.s.o; as for hasm, splat writes the file only where it is missing."""
from pathlib import Path

from splat.segtypes.common.hasm import CommonSegHasm
from splat.util import options


class PS2SegHasm_cpp(CommonSegHasm):
    def asm_out_path(self) -> Path:
        if options.opts.hasm_in_src_path:
            return options.opts.src_path / self.dir / f'{self.name}.S'
        return super().asm_out_path()
