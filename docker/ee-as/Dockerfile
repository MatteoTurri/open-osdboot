# Debian 2.2 "potato", i386: gcc 2.95.2 and glibc 2.1.3, close to the host Sony
# built its June 2001 tool chain on. tools/build_ee_as.py builds ee-as in it,
# tools/build_ee_ld.py ee-ld and ee-strip.
FROM debian/eol:potato@sha256:b05dfa1aeed86cfd40244097d8566b5b29882de53d07635f3a39dfc7ad7b095b
RUN apt-get update && apt-get install -y gcc libc6-dev make binutils bison flex m4 && apt-get clean
