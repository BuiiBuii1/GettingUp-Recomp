"""Writes GettingUp-Linux.tar.gz from the folder release.bat gathered, with the start script for Wine and Proton.

Run release.bat first. Python writes the archive because Windows' tar cannot mark the script as a program.
"""
import io
import struct
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STAGE = ROOT / "out/build/release/release"
TOP = "GettingUp"


def icon_png() -> bytes:
    """The largest picture in the launcher's icon, which is a PNG already."""
    ico = (ROOT / "src/launcher/app.ico").read_bytes()
    count = struct.unpack_from("<H", ico, 4)[0]
    entries = [struct.unpack_from("<BBBBHHII", ico, 6 + 16 * i) for i in range(count)]
    size, offset = max((e[6], e[7]) for e in entries)
    return ico[offset : offset + size]


def main() -> None:
    if not (STAGE / "GettingUpLauncher.exe").exists():
        raise SystemExit(f"{STAGE} is not there: run release.bat first")
    out = ROOT / "GettingUp-Linux.tar.gz"

    def plain(info: tarfile.TarInfo) -> tarfile.TarInfo:
        info.uid = info.gid = 0
        info.uname = info.gname = ""
        info.mode = 0o755 if info.isdir() or info.name.endswith(".sh") else 0o644
        return info

    with tarfile.open(out, "w:gz", compresslevel=6) as tar:
        tar.add(STAGE, TOP, filter=plain)
        for name in ("GettingUp.sh", "README-Linux.md"):
            tar.add(ROOT / "linux" / name, f"{TOP}/{name}", filter=plain)
        png = icon_png()
        info = tarfile.TarInfo(f"{TOP}/gettingup.png")
        info.size = len(png)
        info.mode = 0o644
        tar.addfile(info, io.BytesIO(png))
    print(f"{out.name} written, {out.stat().st_size / 1e6:.1f} MB")


main()
