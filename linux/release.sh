#!/usr/bin/env bash
# Makes GettingUp-Linux.tar.gz, the native Linux version. In the container of linux/Dockerfile (Ubuntu 22.04, so it runs
# on older systems too), with your game in assets and the compiler of build-compiler.sh:
#   docker build -t gettingup-linux linux
#   docker run --rm -v gettingup:/work gettingup-linux ...build-compiler.sh /work/llvm
#   docker run --rm -v "%CD%:/src" -v gettingup:/work gettingup-linux bash /src/linux/release.sh /work/build /work/llvm
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build=$1
llvm=$2
out=${OUT:-$root}
cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19 \
    -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2 -DCMAKE_NM="$(command -v llvm-nm-19)" \
    -DXBE_PLAYER_LLVM="$llvm" >/dev/null
ninja -C "$build" GettingUp GettingUpLauncher

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
stage=$work/GettingUp
mkdir -p "$stage/assets" "$stage/compiler"
# no game code goes in: compiler/work and GettingUp.so stay out, the first start builds them
cp -R "$build/prompts" "$build/fonts" "$stage/"
cp -R "$build/compiler/"{config,include,xdk,LLVM-LICENSE.txt,GettingUp_overrides.txt} "$stage/compiler/"
install -m 755 "$build/compiler/"{clang,ld.lld,xbe_recomp} "$stage/compiler/"
install -m 755 "$build/GettingUp" "$build/GettingUpLauncher" "$stage/"
install -m 644 "$build/libdxcompiler.so" "$root/README.md" "$root/linux/README-Linux.md" "$root/linux/gettingup.png" \
    "$root/sdk/THIRD_PARTY.txt" "$stage/"
install -m 644 "$root/sdk/LICENSE" "$stage/SDK-LICENSE.txt"
llvm-strip-19 "$stage/GettingUp" "$stage/GettingUpLauncher" "$stage/compiler/"{clang,ld.lld,xbe_recomp}
# RecompLauncher's file, for what this package has in it
python3 - "$root/recomplauncher.json" "$stage/recomplauncher.json" <<'PY'
import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8"))
for step in ("prepare", "start"):
    d[step]["program"] = ["GettingUp-x86_64.AppImage", "GettingUp"]
    d[step].pop("env", None)
d["prepare"]["done"] = ["{data}/GettingUp.so", "{data}/GettingUp_built.txt"]
d["settings"] = [s for s in d["settings"] if s["id"] not in ("renderer", "hdr_output")]  # Vulkan alone, without HDR
json.dump(d, open(sys.argv[2], "w", encoding="utf-8"), indent=2, ensure_ascii=False)
PY
# a source folder on a Windows drive marks every file as a program
chmod -R u=rwX,go=rX "$stage"
find "$stage" -type f -exec chmod 644 {} +
chmod 755 "$stage"/{GettingUp,GettingUpLauncher} "$stage/compiler/"{clang,ld.lld,xbe_recomp}
tar -C "$work" --owner=0 --group=0 --numeric-owner -cf - GettingUp | gzip -6 >"$out/GettingUp-Linux.tar.gz"
echo "GettingUp-Linux.tar.gz written, $(($(stat -c %s "$out/GettingUp-Linux.tar.gz") / 1000000)) MB"
