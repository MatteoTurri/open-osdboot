#!/bin/sh
# Runs in the osdboot-ee-as image as "sh /build.sh as|ld": /src is the prepared
# source tree, /libs the June 2001 host libraries, /out receives the assembler
# (as) or the linker and strip (ld), and the log of their build.
set -e
exec > /out/ee-$1.log 2>&1
CONF="--host=i686-pc-linux-gnu --build=i686-pc-linux-gnu --target=ee --prefix=/usr/local/sce/ee/gcc --disable-nls"
# The libraries were built against glibc 2.0, whose stderr is _IO_stderr_.
LDFLAGS="-all-static -Wl,--defsym,_IO_stderr_=_IO_2_1_stderr_"
LIBS="BFDLIB=/libs/libbfd.a LIBIBERTY=/libs/libiberty.a"

configure() {
    mkdir -p /tmp/b/$1
    cd /tmp/b/$1
    CFLAGS="-g -O2" /src/$1/configure $CONF
}

rm -rf /tmp/b
# bfd is only configured for its bfd.h: the library is Sony's own.
configure bfd
make bfd.h
case $1 in
as)
    configure gas
    make as-new GASLIBS="/libs/libopcodes.a /libs/libbfd.a /libs/libiberty.a" \
         as_new_DEPENDENCIES='$(TARG_CPU_O) $(OBJ_FORMAT_O) $(ATOF_TARG_O) $(extra_objects)' \
         LDFLAGS="$LDFLAGS"
    cp as-new /out/ee-as
    ;;
ld)
    configure ld
    make ld-new $LIBS LDFLAGS="$LDFLAGS"
    configure binutils
    make strip-new $LIBS strip_new_DEPENDENCIES= LDFLAGS="$LDFLAGS"
    cp /tmp/b/ld/ld-new /out/ee-ld
    cp strip-new /out/ee-strip
    ;;
esac
