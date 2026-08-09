#!/bin/sh
set -eu

if [ -z "${TH06_MINGW_SDL_PREFIX:-}" ]; then
    echo "TH06_MINGW_SDL_PREFIX must name a staged i686 MinGW SDL2 prefix" >&2
    exit 2
fi

premake_bin=${PREMAKE_BIN:-premake5}
build_jobs=${TH06_BUILD_JOBS:-4}

"$premake_bin" --os=windows --cc=mingw \
    --mingw-sdl-prefix="$TH06_MINGW_SDL_PREFIX" gmake2

make -C build config=release th06 -j"$build_jobs" \
    CC=i686-w64-mingw32-gcc \
    CXX=i686-w64-mingw32-g++ \
    AR=i686-w64-mingw32-ar \
    RESCOMP=i686-w64-mingw32-windres

echo "built $(pwd)/th06.exe"
