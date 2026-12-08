#!/bin/sh
# Builds OStimDirector.dll with clang-cl against the xwin sysroot, and the empty stage swf. No root needed.
set -e
T="${SKSE_TOOLCHAIN:-$HOME/Programs/skse-toolchain}"  # CommonLibSSE-NG, clang-cl toolchain file, xwin sysroot in msvc/
cd "$(dirname "$0")"
python3 -I tools/make_swf.py data/Interface/OStimDirector.swf
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$T/commonlibsse-ng/cmake/toolchain-linux-clangcl.cmake" -DXWIN_SYSROOT="$T/msvc" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded >/dev/null
nice -n 10 ninja -C build -j 4
