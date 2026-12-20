#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
zig="${ZIG:-$root/_deps/zig/zig}"
prefix="${PORTMASTER_SDK:-$root/_deps/portmaster}"
target="aarch64-linux-gnu.2.17"
jobs="${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)}"
[ -x "$zig" ] || { echo "zig not found: $zig (run scripts/setup-zig.sh first)"; exit 1; }
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$prefix/bin" "$prefix/lib" "$prefix/include"

wrap() {
  printf '#!/bin/sh\nout=\nfor a do\n  shift\n  if [ -n "$out" ]; then\n    out=\n    [ "$a" = - ] || set -- "$@" -o "$a"\n  elif [ "$a" = -o ]; then\n    out=1\n  elif [ "$a" != -Wl,-v ]; then\n    set -- "$@" "$a"\n  fi\ndone\nexec "%s" %s "$@"\n' "$zig" "$2" > "$prefix/bin/$1"
  chmod +x "$prefix/bin/$1"
}
wrap cc "cc -target $target"
wrap c++ "c++ -target $target"
wrap ar ar
wrap ranlib ranlib
export CC="$prefix/bin/cc" CXX="$prefix/bin/c++" AR="$prefix/bin/ar" RANLIB="$prefix/bin/ranlib" CFLAGS="-O2 -fPIC"

fetch() { curl -fsSL --retry 3 -o "$tmp/$2" "$1" && tar -xf "$tmp/$2" -C "$tmp"; }
cross=(--host=aarch64-linux-gnu --prefix="$prefix" --disable-shared --enable-static)

if [ ! -f "$prefix/lib/libz.a" ]; then
  fetch https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz zlib.tar.gz
  (cd "$tmp/zlib-1.3.1" && CHOST=aarch64-linux-gnu ./configure --prefix="$prefix" --static && make -j"$jobs" libz.a && make install) >"$tmp/zlib.log" 2>&1 || { tail -40 "$tmp/zlib.log"; exit 1; }
fi
if [ ! -f "$prefix/lib/libogg.a" ]; then
  fetch https://downloads.xiph.org/releases/ogg/libogg-1.3.5.tar.gz ogg.tar.gz
  (cd "$tmp/libogg-1.3.5" && ./configure "${cross[@]}" && make -j"$jobs" && make install) >"$tmp/ogg.log" 2>&1 || { tail -40 "$tmp/ogg.log"; exit 1; }
fi
if [ ! -f "$prefix/lib/libvorbisfile.a" ]; then
  fetch https://downloads.xiph.org/releases/vorbis/libvorbis-1.3.7.tar.gz vorbis.tar.gz
  (cd "$tmp/libvorbis-1.3.7" && OGG_CFLAGS="-I$prefix/include" OGG_LIBS="-L$prefix/lib -logg" ./configure "${cross[@]}" --disable-oggtest --disable-docs --disable-examples && make -j"$jobs" && make install) >"$tmp/vorbis.log" 2>&1 || { tail -40 "$tmp/vorbis.log"; exit 1; }
fi
if [ ! -f "$prefix/lib/libturbojpeg.a" ]; then
  fetch https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.0.4/libjpeg-turbo-3.0.4.tar.gz jpeg.tar.gz
  (cmake -S "$tmp/libjpeg-turbo-3.0.4" -B "$tmp/jpeg" -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_ASM_COMPILER="$CC" -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_TURBOJPEG=ON -DREQUIRE_SIMD=ON \
    && cmake --build "$tmp/jpeg" -j"$jobs" --target turbojpeg-static && cp "$tmp/jpeg/libturbojpeg.a" "$prefix/lib/" && cp "$tmp"/libjpeg-turbo-3.0.4/*turbojpeg.h "$prefix/include/") >"$tmp/jpeg.log" 2>&1 || { tail -40 "$tmp/jpeg.log"; exit 1; }
fi
if [ ! -f "$prefix/lib/libSDL2.so" ]; then
  fetch https://www.libsdl.org/release/SDL2-2.0.10.tar.gz sdl.tar.gz
  mkdir -p "$prefix/include/SDL2"
  cp "$tmp"/SDL2-2.0.10/include/*.h "$prefix/include/SDL2/"
  {
    printf '#ifndef SDL_config_h_\n#define SDL_config_h_\n#include "SDL_platform.h"\n'
    for h in STDARG STDDEF STDINT INTTYPES STDIO STDLIB STRING STRINGS CTYPE MATH SYS_TYPES; do printf '#define HAVE_%s_H 1\n' "$h"; done
    printf '#define STDC_HEADERS 1\n#define SIZEOF_VOIDP 8\n#define HAVE_GCC_ATOMICS 1\n#endif\n'
  } > "$prefix/include/SDL2/SDL_config.h"
  sed -n 's/^SDL_DYNAPI_PROC([^,]*,\(SDL_[A-Za-z0-9_]*\),.*/void \1(void) {}/p' "$tmp/SDL2-2.0.10/src/dynapi/SDL_dynapi_procs.h" | sort -u > "$tmp/sdl_imports.c"
  "$CC" -shared -Wl,-soname,libSDL2-2.0.so.0 -o "$prefix/lib/libSDL2.so" "$tmp/sdl_imports.c"
fi
"$CC" --version | head -1
