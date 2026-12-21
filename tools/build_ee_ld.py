#!/usr/bin/env python3
"""Build ee-ld and ee-strip 2.10-ee-001003, the linker and the strip of Sony's
first EE 2.96 tool chain (June 2001): build_ee_ld.py <ee-ld> <ee-strip>

As for the assembler (build_ee_as.py), no binary of them survives, and they
are built again from what the Runtime Library 2.4.2 tool chain disc (DTL-S2324)
keeps:
- binutils (strip), bfd and the top-level configure scripts, from the June
  source. Its src.tar.gz is cut short in gcc/config, and ld/ came after gcc/;
- ld/ from binutils of 2000-09-03, about when the June source last took bfd
  and binutils from the public tree (its bfd/elf.c, bfd/elflink.h and binutils/objcopy.c
  are those of that week), with the EE parts of SCE's 2.9-ee-991111-01 ld
  (DTL-S13010): the elf32l5900 emulation, which ee (mips64r5900-sky-elf)
  selects, and the placing of the VU overlay sections;
- the headers of the assembler's build, and four more that ld and strip read;
- libbfd.a and libiberty.a of 2001-06-12, against which both are linked as
  they are: the layout of the files they write is that of Sony's BFD.

Both are built in Debian 2.2 (docker/ee-as) and linked statically.
"""
import os
import sys

from build_ee_as import INCLUDE_FILES, build_in_image, check, ee_991111, fetch, install, prepare, \
    replace, workdir, write

# ld as of 2000-09-03, inside the week whose bfd/elf.c is the June source's (2000-09-02 to 09-07)
LD_TREE = ('https://sourceware.org/git/?p=binutils-gdb.git;a=blob_plain;'
           'hb=aa76cae82ef19bfff0bb5885eaaf1b504be6613e;f=')
LD_FILES = [
    ('ld/Makefile.in', 'de338cc58465521b9b7f33fa042cf90bca834d7258f638efaff549b03ad7460e'),
    ('ld/configure', '4437006b266eb2027d3a0d2092f1b50ab602c8d42389dd88993ccaebb7116b21'),
    ('ld/config.in', 'db8413d2bdd11b5b61ef183db8e0a7f111bb7da50d176bb9cd6c2e83d8341cf9'),
    ('ld/configure.host', 'b18e7cd1c94cba450e70240bb7ea99ee2c7cac67a30068e335a938901c555d3e'),
    ('ld/configure.tgt', '694ee7e019269a52dde29fe9d5e02489b5d62c0fe79ff80deaa280928849e8de'),
    ('ld/stamp-h.in', '2cd8ec3de6a07e1fd39676100db57ba62372e820c19812fee55899f65746e192'),
    ('ld/po/Make-in', '7ccd00d507cb6c8ffa65cededfdd7f29dd17e03e22b9a2b06b1d6069eb12d5d0'),
    ('ld/po/POTFILES.in', '00f94e9ffce075a4b880f21445ef7bd37a2095b227a89bc1471016bd7d945f3c'),
    ('ld/genscripts.sh', '769488fbe14e71dedcb36b7d36e46acdd3efd525b2925d8bf01a358eaad9ed1b'),
    ('ld/emultempl/elf32.em', '795ddfac7e1f9146b286e5e8f2d9909210ac4b955f6704aac398b32959dc5719'),
    ('ld/emultempl/astring.sed', 'fe3cd24de75dc96b2b96762a8c22d8d6e8865168902a06816e8fea821e5df2e4'),
    ('ld/scripttempl/elf.sc', 'e955591638e37cabdc7ad5964f750bfdc15df1e64d2d827ef14bd1090cecb6fb'),
    ('ld/ld.h', 'd4e74fa74e80e3e88dc2723ce81fab737d3adaf94bdb7599da01f693be947b73'),
    ('ld/ldctor.h', 'b5a51a8d3fad672a9d8d5504000ea148679db51771fde32b0239e875c638ca70'),
    ('ld/ldemul.h', '185d231a16f591663ed5a6509f23cb6339ca852ae700acda4e856ac63f6d7220'),
    ('ld/ldexp.h', 'a71f67185373604a0d43495f565c8cafc227d0448bdb75f4a5328ed51b2c6a8d'),
    ('ld/ldfile.h', 'ff2909741af195789e07be890e6f73883e7dcef2e0328d78be3573b00cb111d6'),
    ('ld/ldlang.h', 'de29d9e126081a0bc7a1e4619cc30bc3789d60449ce107c2e5f63f930bc3260a'),
    ('ld/ldlex.h', 'e283cf7af45e15d4de6dbc830cfe294c764e8ef13df03187acedb5c9f66d585b'),
    ('ld/ldmain.h', '440203a4569be4f1bc48792a0da6a46551f85ef1cab3c18872b2b15e855e35d2'),
    ('ld/ldmisc.h', 'c8146aac254fb2aca3b91638d91a75dd91c64039ffe72d1f5022cc02554f121b'),
    ('ld/ldver.h', 'b887c20db702b7ca2cae58c75ea2c431b068a61ef86a52355d4e31e16efc9884'),
    ('ld/ldwrite.h', '95e7cc889032b6dbf191483423b3d4b6a2569fed05e9e20e9243dfe64a01d471'),
    ('ld/mri.h', '49a63b88c9de4276a0bcf7307a91c8e69640046dc9e94bac0012804965a5f716'),
    ('ld/sysdep.h', '60bc6931c347424bab1e412e7322c414b638707a2a3d6367e77d0ffd857043bb'),
    ('ld/ldgram.y', 'e0b81b64538374be2d01671a0dc923745b443d9cf95edc081e10b6548dffe590'),
    ('ld/ldlex.l', 'b9df4520f9a06e4d4694f9735ec687667c722ffd6417c26393cfb35e4f55028a'),
    ('ld/lexsup.c', '11e13e056c73b5cd461104f78446b5f46af07df490370e0633684209cc73a836'),
    ('ld/ldlang.c', '82e17d295423e86d724f99cf10a2f086b48098476d6ac6c7eb190da43be6b1c6'),
    ('ld/mri.c', '6c76a74082dbe088edfd5e6a54838747d7b362c526171e2d5bca80c07c6cd663'),
    ('ld/ldctor.c', '1e869414a07acaf03ac93812c2efe84f7b4e0d7f3fa0f79fb76f9d06b37effe1'),
    ('ld/ldmain.c', '98ca9c40009097dff6e32bce0338ff467b7cb93552fe2ffad27145b8d828e726'),
    ('ld/ldwrite.c', '6f15f5ab3e71be1032c9e9469ec6d68c904b0fd5c20752b2def8eadb22633bff'),
    ('ld/ldexp.c', '221a1471e92de628ae0ccbd91c6d669d8745e261b700efd41bd793edfcf6d6bb'),
    ('ld/ldemul.c', '42585e2974fd1ad5035719f4a220340769a6fa28a7c8234ca399b34173975c76'),
    ('ld/ldver.c', '08366aa43ede5ac99c1de884f805f38011e8b1e289a086ef152299338153052c'),
    ('ld/ldmisc.c', '2e7edf6a4767a2a2356c36b098947522ce3361e21d1c30afddc4806b457a143d'),
    ('ld/ldfile.c', '0b96fc5bb4e31e5e703e5dbc827119c1cd58415c939275f8f06d3a2d1156787a'),
    ('ld/ldcref.c', '12af684a542b0af5fd706b5fc0c4dae7a8721dd86b06ff70d10393f3ef40da03'),
]
MORE_INCLUDE_FILES = [
    ('include/demangle.h', '8d23f6ec0e7b30c6c8b78a01985a966355383bfaab99666b7e646420f518ef09'),
    ('include/filenames.h', 'fcacc54c7ed34973d5d97c1b128e10a4e081a50c65768274dfac62ea5272947c'),
    ('include/fnmatch.h', '95a4e4b6b4143cc2f506234847afcce6df0904a1d3f023fdd61b7bae5d829555'),
    ('include/ieee.h', 'ec8507c28e7b53ba215d96858def194e895a36df2b99070c10cc68bb292bcd6a'),
]
EMULPARAMS = 'ld/emulparams/elf32l5900.sh'
EMULPARAMS_SHA256 = 'c7af97617794244e416d9ecb8b307c8992e5b33b3b9173368fc76a9d37197501'
LD_SHA256 = '51d01b1f5670bb85b2de297cd3fe934a72338954befb0f81ad81c3511345374c'
STRIP_SHA256 = '17e80dad9f72e0f1c199263d52ed28b872ec0cbce9bc37f5a7a326605468d9bc'


def ee_parts(src):
    """The EE emulation of SCE's ld, in configure.tgt, Makefile.in and elf32.em."""
    p = os.path.join(src, 'ld', 'configure.tgt')
    s = replace(open(p).read(), 'mips*el-*-elf*)\t\ttarg_emul=elf32elmip ;;\n',
                'mips*r5900*-*-elf*)\ttarg_emul=elf32l5900 ;;\n'
                'mips*el-*-elf*)\t\ttarg_emul=elf32elmip ;;\n')
    write(p, s.encode())
    p = os.path.join(src, 'ld', 'Makefile.in')
    s = replace(open(p).read(), '\teelf32elmip.o \\\n', '\teelf32elmip.o \\\n\teelf32l5900.o \\\n')
    s = replace(s, 'eelf32bmipn32.c: ',
                'eelf32l5900.c: $(srcdir)/emulparams/elf32l5900.sh \\\n'
                '  $(srcdir)/emultempl/elf32.em $(srcdir)/scripttempl/elf.sc ${GEN_DEPENDS}\n'
                '\t${GENSCRIPTS} elf32l5900 "$(tdir_elf32l5900)"\n'
                'eelf32bmipn32.c: ')
    write(p, s.encode())
    # A section of a VU overlay is placed at address 0, in an output section
    # of its own name.
    p = os.path.join(src, 'ld', 'emultempl', 'elf32.em')
    s = replace(open(p).read(),
                '  secname = bfd_get_section_name (s->owner, s);\n\n'
                '  /* Look through the script to see where to place this section.  */\n',
                '  secname = bfd_get_section_name (s->owner, s);\n\n'
                '#if defined (TARGET_IS_elf32l5900) || defined (TARGET_IS_elf32elmip)\n'
                '/* ??? from elf/mips.h which we probably shouldn\'t include */\n'
                '#define SHNAME_DVP_OVERLAY_PREFIX ".DVP.overlay."\n'
                '  if (strncmp (secname, SHNAME_DVP_OVERLAY_PREFIX,\n'
                '\t       sizeof (SHNAME_DVP_OVERLAY_PREFIX) -1) == 0)\n'
                '    {\n'
                '      os = lang_output_section_statement_lookup (secname);\n'
                '      os->addr_tree = exp_intop (0);\n'
                '      wild_doit (&os->children, s, os, file);\n'
                '      return true;\n'
                '    }\n'
                '#endif\n\n'
                '  /* Look through the script to see where to place this section.  */\n')
    write(p, s.encode())


def build():
    """The linker and the strip, as bytes."""
    with workdir('ee-ld.') as tmp:
        src = prepare(tmp, {'binutils', 'bfd', 'config'}, INCLUDE_FILES + MORE_INCLUDE_FILES)
        for path, digest in LD_FILES:
            write(os.path.join(src, path), fetch(LD_TREE + path, digest, path))
        os.chmod(os.path.join(src, 'ld', 'configure'), 0o755)
        (data,) = ee_991111(EMULPARAMS)
        check(data, EMULPARAMS_SHA256, EMULPARAMS)
        write(os.path.join(src, EMULPARAMS), data)
        ee_parts(src)
        return build_in_image(tmp, 'ld', {'ee-ld': LD_SHA256, 'ee-strip': STRIP_SHA256})


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit('usage: build_ee_ld.py <ee-ld> <ee-strip>')
    for out, data in zip(sys.argv[1:], build()):
        install(out, data)
