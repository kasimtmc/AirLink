#!/usr/bin/env bash
# Builds the Linux release binary: build-linux.sh [build dir] (default app/build-release).
# Kompoz must be at ../kompoz (at KOMPOZ_REF) with its vendored dependencies fetched
# (scripts/fetch-deps.sh): FreeType, HarfBuzz, zlib and libpng are linked in statically, and so is
# GCC's C++ library: the GCC 14 one is newer than an older system's (linux-deps.sh).
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
build="${1:-$root/app/build-release}"
export CC="${CC:-gcc-14}" CXX="${CXX:-g++-14}"
cmake -S "$root/app" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DKOMPOZ_VENDORED_DEPS=ON \
    -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc" \
    -DKOMPOZ_WITH_JPEG=ON -DKOMPOZ_WITH_WEBP=ON -DKOMPOZ_WITH_CURL=ON
cmake --build "$build"
strip "$build/airlink"
# What it needs of the system's C library: glibc 2.35 (Ubuntu 22.04) at most.
need="$(objdump -T "$build/airlink" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)"
echo "Needs $need"
printf '%s\n' "$need" GLIBC_2.35 | sort -VC || { echo "Needs a newer glibc than 2.35: $need" >&2; exit 1; }
! objdump -T "$build/airlink" | grep -q 'GLIBCXX_\|CXXABI_' || { echo "Links the system's libstdc++" >&2; exit 1; }
echo "$build/airlink"
