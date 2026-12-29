#!/usr/bin/env python3
"""Puts together the package for the NBTApps store. Build the program first: python build.py

  python tools/store_package.py      writes dist/store/, the folder that NBTApps' nbtpkg.py turns into a signed package:
                                     nbtpkg.py build dist/store -o dist --key YOUR.key

package/store.json says what goes where on the car. The game data is Freedoom, downloaded and checked by nbtdoom.py.
"""
import io, shutil, zipfile

from nbtdoom import FILES, ROOT, freedoom


def main():
    to = ROOT / "dist/store"
    name, wad = freedoom()
    shutil.rmtree(to, ignore_errors=True)
    files = {"manifest.json": (ROOT / "package/store.json").read_bytes(), "scripts/end-game.sh": (ROOT / "package/end-game.sh").read_bytes(),
             "payload/bin/nbt-doom": (FILES / "nbt-doom").read_bytes(), "payload/app/" + name: wad}
    for n in ("libDoom.so", "Doom.xml", "Doom.manifest"):
        files["payload/plugin/" + n] = (FILES / "menu" / n).read_bytes()
    for n in ("LICENSE", "THIRD-PARTY.md"):
        files["payload/app/" + n] = (ROOT / n).read_bytes()
    with zipfile.ZipFile(io.BytesIO((ROOT / "build/freedoom-0.13.0.zip").read_bytes())) as z:
        for n in ("COPYING", "CREDITS", "CREDITS-MUSIC"):
            files["payload/app/freedoom-%s.txt" % n] = z.read("freedoom-0.13.0/%s.txt" % n)
    for n, data in files.items():
        (to / n).parent.mkdir(parents=True, exist_ok=True)
        (to / n).write_bytes(data)
    print("dist/store: %d files, %d MB" % (len(files), sum(map(len, files.values())) >> 20))


if __name__ == "__main__":
    main()
