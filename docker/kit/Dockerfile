# The PS2 Linux Kit's tool chain, rebuilt as an x86 cross tool chain for the SBIOS:
# gcc 2.95.2-3a for mipsEEel-linux (C only: the driver, cpp and cc1) and the
# assembler and the linker of binutils 2.9EE. Sources: the Kit's SRPMs (disc 2),
# whose patches, spec files and binutils tarball are here; gcc's tarball is GNU's,
# the one the SRPM holds. tools/fetch_toolchain.py runs this build and checks what
# it gives:
#
#   docker build --platform linux/amd64 --output=<dir> docker/kit
FROM --platform=linux/amd64 ubuntu:focal@sha256:8feb4d8ca5354def3d8fce243717141ce31e2c428701f6682bd2fafe15388214 AS build
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y build-essential gcc gcc-multilib bison flex wget

WORKDIR /work
RUN wget -q https://ftp.gnu.org/gnu/gcc/gcc-2.95.2.tar.gz \
    && echo '064e1cb06ea5d2f4a07ec46c1c64d771f74d04f404b6a6766bca2477f7d72482  gcc-2.95.2.tar.gz' \
       | sha256sum -c && tar xzf gcc-2.95.2.tar.gz
COPY *.patch binutils-2.9EE.tar.gz ./

# gcc: the Sony patches in the order of the spec file
WORKDIR /work/gcc-2.95.2
RUN patch -p1 < ../gcc-2.95.2-frankengcc-patches.patch \
    && patch -p1 < ../gcc-2.95.2-single-float-const.patch \
    && patch -p1 < ../gcc-ps2linux-1.0.0.patch
# fixes for a modern host
RUN sed -i -- 's/include <varargs.h>/include <stdarg.h>/g' **/*.c \
    && patch -u -p1 include/obstack.h -i ../obstack-2.95.2.h.patch \
    && find . -name configure -o -name config.in -o -name 'cstamp-h*' | xargs touch
RUN for dir in libiberty gcc; do (cd $dir && ./configure --target=mipsEEel-linux --prefix=/opt/cross \
        --with-gnu-as --disable-gprof --disable-gdb --disable-werror \
        --host=i386-pc-linux --build=i386-pc-linux) || exit 1; done
# The doubles gcc computes with (the priorities of the register allocator) are those
# of a 53-bit IEEE host, as on the Kit's: with the 80-bit x87 a tie breaks the other way.
RUN make -C libiberty CFLAGS="-std=gnu89 -m32 -static -msse2 -mfpmath=sse" \
    && make -C gcc -j$(nproc) cpp cc1 xgcc CFLAGS="-std=gnu89 -m32 -static -msse2 -mfpmath=sse"

# binutils: the Sony patch, then the assembler and the linker. ld's scanner reads
# yy_current_buffer, which flex has called YY_CURRENT_BUFFER since 2.5.31.
WORKDIR /work
RUN tar xzf binutils-2.9EE.tar.gz && cd binutils-2.9EE && patch -p1 < ../binutils-ps2linux-1.0.0.patch \
    && sed -i -- 's/include <varargs.h>/include <stdarg.h>/g' $(grep -rl 'include <varargs.h>' --include='*.c' .) \
    && sed -i 's/yy_current_buffer/YY_CURRENT_BUFFER/' ld/ldlex.l \
    && find . -name configure -o -name config.in -o -name 'cstamp-h*' | xargs touch
RUN mkdir build && cd build && /work/binutils-2.9EE/configure --target=mipsEEel-linux --prefix=/opt/cross \
        --disable-nls --disable-shared --host=i386-pc-linux --build=i386-pc-linux \
    && make -j$(nproc) all-gas all-ld CFLAGS="-std=gnu89 -m32 -Wno-error" LDFLAGS="-m32 -static"

# the layout the driver expects: bin/gcc, and its programs where -B finds them;
# bin/ld, which the build runs itself
RUN d=/out/lib/gcc-lib/mipsEEel-linux/2.95.2 && mkdir -p /out/bin $d \
    && cp gcc-2.95.2/gcc/xgcc /out/bin/gcc && cp build/ld/ld-new /out/bin/ld \
    && cp gcc-2.95.2/gcc/cpp gcc-2.95.2/gcc/cc1 $d/ \
    && cp build/gas/as-new $d/as

FROM scratch
COPY --from=build /out/ /
