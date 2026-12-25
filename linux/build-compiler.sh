#!/usr/bin/env bash
# Builds the clang and lld that ship with the Linux download, which compile the game's code on the player's PC: for x86
# alone, and with nothing from the system but the C library, so they run on any distribution. LLVM's own builds need
# libraries that newer distributions no longer have. Usage: build-compiler.sh <folder for clang-19 and lld> [jobs]
set -euo pipefail

out=$1
jobs=${2:-$(nproc)}
version=19.1.7
sha256=82401fea7b79d0078043f7598b835284d6650a75b93e64b6f761ea7b63097501
work=${WORK:-$(mktemp -d)}
mkdir -p "$out" "$work"
if [ ! -d "$work/llvm-project-$version.src" ]; then
    curl -fsSL "https://github.com/llvm/llvm-project/releases/download/llvmorg-$version/llvm-project-$version.src.tar.xz" -o "$work/llvm.tar.xz"
    echo "$sha256  $work/llvm.tar.xz" | sha256sum -c --quiet
    tar -xf "$work/llvm.tar.xz" -C "$work" "llvm-project-$version.src/"{llvm,clang,lld,cmake,third-party,libunwind}
fi
cmake -S "$work/llvm-project-$version.src/llvm" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19 -DLLVM_USE_LINKER=lld \
    -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG -ffunction-sections" \
    -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc -Wl,--gc-sections -Wl,-s" \
    -DLLVM_ENABLE_PROJECTS="clang;lld" -DLLVM_TARGETS_TO_BUILD=X86 \
    -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF -DLLVM_ENABLE_TERMINFO=OFF -DLLVM_ENABLE_LIBEDIT=OFF \
    -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_DOCS=OFF \
    -DCLANG_ENABLE_STATIC_ANALYZER=OFF -DCLANG_ENABLE_ARCMT=OFF -DCLANG_PLUGIN_SUPPORT=OFF \
    -DLLVM_ENABLE_BINDINGS=OFF -DLLVM_ENABLE_PLUGINS=OFF
ninja -C "$work/build" -j "$jobs" clang lld
cp "$work/build/bin/clang-19" "$work/build/bin/lld" "$out/"
