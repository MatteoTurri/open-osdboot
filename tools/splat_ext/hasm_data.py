"""splat segment type hasm_data: an assembly source in src/ that holds only .data
(ld_stub, code that is copied elsewhere before it runs). It is a .data
subsegment whose object is <name>.s.o; the source is in src/ and splat writes
nothing for it."""
from pathlib import Path
from typing import Optional

from splat.segtypes.common.data import CommonSegData
from splat.util import options


class PS2SegHasm_data(CommonSegData):
    def out_path(self) -> Optional[Path]:
        return options.opts.src_path / self.dir / f'{self.name}.s'

    def should_self_split(self) -> bool:
        return False
