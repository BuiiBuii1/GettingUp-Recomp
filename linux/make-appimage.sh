#!/usr/bin/env bash
# Makes the AppImage from the Linux package of this VERSION (release.bat, then tools/release_linux.py). On Linux, with
# squashfs-tools and curl; on Windows in a container:
#   docker run --rm -v "%CD%:/src" debian:trixie sh -c "apt-get update && apt-get install -y squashfs-tools curl && bash /src/linux/make-appimage.sh"
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
version=$(tr -d '\r\n' <"$root/VERSION")
package=$root/GettingUp-v$version-Linux-x86_64.tar.gz
out=$root/GettingUp-v$version-Linux-x86_64.AppImage
# what opens the image: AppImage's own, https://github.com/AppImage/type2-runtime
runtime_url=https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64
runtime_sha256=617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
curl -fsSL -o "$work/runtime" "${RUNTIME_URL:-$runtime_url}"
echo "${RUNTIME_SHA256:-$runtime_sha256}  $work/runtime" | sha256sum -c --quiet

app=$work/AppDir
mkdir -p "$app/usr/share"
tar -xzf "$package" -C "$app/usr/share"
mv "$app/usr/share/GettingUp" "$app/usr/share/gettingup"
sha256sum "$package" | cut -d ' ' -f 1 >"$app/usr/share/gettingup/build-id"
install -m 755 "$root/linux/AppRun" "$app/AppRun"
mv "$app/usr/share/gettingup/recomplauncher.json" "$app/recomplauncher.json"  # where RecompLauncher reads it
cp "$app/usr/share/gettingup/gettingup.png" "$app/gettingup.png"
cp "$app/gettingup.png" "$app/.DirIcon"
cat >"$app/gettingup.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=Getting Up
Comment=Marc Ecko's Getting Up
Exec=AppRun
Icon=gettingup
Categories=Game;
DESKTOP
mksquashfs "$app" "$work/image" -root-owned -noappend -no-progress -quiet -comp zstd -Xcompression-level 19 -b 1M
cat "$work/runtime" "$work/image" >"$out"
chmod +x "$out"
echo "$(basename "$out") written, $(($(stat -c %s "$out") / 1000000)) MB"
