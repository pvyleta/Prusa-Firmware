#!/bin/bash
# Builds the avr-gcc toolchain that this fork's CI uses: GCC 15.3.0 for AVR with one fix
# (avr-peep2-symbol.patch: GCC 15 crashes on SdBaseFile::open without it), packed together with the
# Ubuntu 24.04 binutils-avr (2.26) and avr-libc (2.0.0), the same versions as in Microchip's
# toolchain 3.7.0 that the stock build uses. Only the compiler changes.
#
# Usage: utils/avr-gcc/build-toolchain.sh OUTDIR
#   Needs: Ubuntu 24.04 with build-essential flex libgmp-dev libmpfr-dev libmpc-dev binutils-avr avr-libc
#   (flex: a git checkout of GCC has no generated lexer).
#   Writes OUTDIR/avr-gcc-$VERSION-linux-x86_64.tar.xz (~25 min on 4 cores).
#   The workflow .github/workflows/avr-gcc.yml runs this and publishes the tarball as asset of the
#   GitHub release "avr-gcc-$VERSION", where utils/bootstrap.py downloads it from.
set -euo pipefail

GCC_REPO=https://github.com/gcc-mirror/gcc
GCC_TAG=releases/gcc-15.3.0
GCC_COMMIT=4db0e8df15bef836558857c291c323add11d035c
VERSION=15.3.0-p1   # bump the -pN suffix whenever the patch or the packing changes

here=$(cd "$(dirname "$0")" && pwd)
out=$(mkdir -p "$1" && cd "$1" && pwd)
work=$(mktemp -d)
name=avr-gcc-$VERSION
prefix=$work/$name

git clone -q --depth 1 -b "$GCC_TAG" "$GCC_REPO" "$work/gcc"
test "$(git -C "$work/gcc" rev-parse HEAD)" = "$GCC_COMMIT"
git -C "$work/gcc" apply "$here/avr-peep2-symbol.patch"

# binutils and avr-libc first, so that GCC's configure finds as/ld in the prefix
mkdir -p "$prefix/bin" "$prefix/avr/bin"
for t in addr2line ar as c++filt elfedit gprof ld ld.bfd nm objcopy objdump ranlib readelf size strings strip; do
  cp "/usr/bin/avr-$t" "$prefix/bin/"
done
for t in ar as ld ld.bfd nm objcopy objdump ranlib readelf strip; do
  ln -s "../../bin/avr-$t" "$prefix/avr/bin/$t"
done
cp -r /usr/lib/avr/include /usr/lib/avr/lib "$prefix/avr/"

mkdir "$work/build" && cd "$work/build"
"$work/gcc/configure" --prefix="$prefix" --target=avr --enable-languages=c,c++ \
  --disable-nls --disable-libssp --disable-libcc1 --disable-shared --enable-lto --with-avrlibc \
  --with-pkgversion="Prusa-Firmware fork $VERSION" >configure.log
make -j"$(nproc)" >make.log 2>&1 || { tail -50 make.log; exit 1; }
make install-strip >install.log 2>&1 || { tail -50 install.log; exit 1; }

# The toolchain must be relocatable: gcc has to find as/ld in its own tree, not in /usr/bin.
test "$("$prefix/bin/avr-gcc" -print-prog-name=as)" -ef "$prefix/avr/bin/as"
cp "$here/avr-peep2-symbol.patch" "$here/build-toolchain.sh" "$prefix/"
tar -C "$work" -cJf "$out/$name-linux-x86_64.tar.xz" "$name"
sha256sum "$out/$name-linux-x86_64.tar.xz"
rm -rf "$work"
