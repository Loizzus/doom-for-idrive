#!/usr/bin/env python3
"""Puts Doom on an NBT Evo head unit and looks after it there. Build it first: python build.py

Without a PC in the car:
  usb FOLDER         prepare a USB stick (FOLDER is its drive, such as E:). The rest is typed on the phone: see README.md

Over SSH, with an ENET cable:
  install            copy the game to the car. Nothing in iDrive changes. Without --wad it takes the free game Freedoom.
  play               start the game from here, to see whether it works before iDrive knows about it
  stop               save and end the game
  menu on | off      add the DOOM entry to iDrive's menu, or take it out. iDrive notices when it restarts.
  restart            restart iDrive
  set NAME=VALUE     change a setting (see README.md)
  log                print the log of the last game started from the menu
  status             what is installed, and the space left
  uninstall          remove everything, saved games too

Every SSH command logs in once. ssh itself asks for the password; it is not stored. The head unit blocks SSH for about ten
minutes after many logins in a short time.
"""
import argparse, hashlib, io, shlex, shutil, struct, subprocess, sys, urllib.request, zipfile, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FILES = ROOT / "dist/Doom"
WADS = ("doom2.wad", "doom.wad", "tnt.wad", "plutonia.wad", "doom1.wad", "freedoom2.wad", "freedoom1.wad")    # as in src/doom/main.c
FREEDOOM = "https://github.com/freedoom/freedoom/releases/download/v0.13.0/freedoom-0.13.0.zip"
FREEDOOM_SHA256 = "3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59"
DONE = "nbtdoom: done"

# SSH arrives on one of the head unit's two computers; iDrive and its display are on the other, hu-omap.
ENTER = """S=%s
PATH=$PATH:/bin:/usr/bin:/proc/boot:/opt/os/bin:/opt/sys/bin:/opt/core/bin; export PATH
case "$(uname -n)" in
hu-omap*) exec /bin/sh -c "$S";;
*) exec on -f /net/hu-omap/ /bin/sh -c "$S";;
esac"""


def car_script(wad=""):
    """What runs on the head unit. wad: the game to play from now on, or none to leave that as it is."""
    text = (FILES / "doom.sh").read_text(encoding="ascii")
    assert "\nWAD_GIVEN=\n" in text
    return text.replace("\nWAD_GIVEN=\n", "\nWAD_GIVEN=%s\n" % wad)


def ssh_command(a, script, words):
    """The head unit's SSH server only knows methods that ssh no longer offers by itself. Name those this ssh still has."""
    def known(kind, names):
        have = subprocess.run([a.ssh, "-Q", kind], capture_output=True, text=True).stdout.split()
        return ",".join(n for n in names if n in have)
    options = []
    for option, kind, names in (("HostKeyAlgorithms", "key", ["ssh-rsa", "ssh-dss"]), ("MACs", "mac", ["hmac-sha1"]),
                                ("KexAlgorithms", "kex", ["diffie-hellman-group14-sha1", "diffie-hellman-group1-sha1"]),
                                ("Ciphers", "cipher", ["aes128-cbc", "3des-cbc"])):
        if known(kind, names):
            options += ["-o", "%s=+%s" % (option, known(kind, names))]
    script = "DONE='%s'\nset -- %s\n%s\necho \"$DONE\"\n" % (DONE, " ".join(map(shlex.quote, words)), script)
    return [a.ssh, *options, "-o", "ConnectTimeout=15", "-o", "ServerAliveInterval=15", "-p", str(a.port), "root@" + a.host,
            ENTER % shlex.quote(script)]


def remote(a, *words, payload=b"", wad=""):
    """Runs doom.sh with these words on the head unit, with payload as its input, and shows what it prints."""
    command = ssh_command(a, car_script(wad), words)
    print("Connecting to %s, port %d ..." % (a.host, a.port), flush=True)
    p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    try:
        for i in range(0, len(payload), 1 << 18):
            p.stdin.write(payload[i:i + (1 << 18)])
            print("\r  %d of %d MB " % ((i >> 20) + 1, (len(payload) >> 20) + 1), end="", flush=True)
        p.stdin.close()
    except OSError:
        pass                        # the other end gave up, and says why below
    if payload:
        print()
    done = False
    for line in p.stdout:
        line = line.decode("utf-8", "replace").rstrip()
        if line == DONE:
            done = True
        else:
            print(line, flush=True)
    p.wait()
    if p.returncode == 255 and not done:
        sys.exit("""There was no connection to the head unit. Is this PC joined to the car by the ENET cable, with the ignition on and SSH open?
If the head unit has another address: --host ADDRESS (see README.md). To install from a USB stick and your phone: usb""")
    if not done:
        sys.exit("That did not work.")


def bundle(files):
    """The program with all files behind it, as src/doom/unpack.c reads them. files: (name, content, keep existing)."""
    program = (FILES / "nbt-doom").read_bytes()
    out = io.BytesIO()
    out.write(program)
    for name, data, keep in files:
        out.write(struct.pack("<48sIIII", name.encode(), len(data), zlib.crc32(data), keep, 0))
        out.write(data)
    out.write(struct.pack("<8sII", b"NBTDOOM1", len(program), out.tell() + 16))
    return out.getvalue()


def freedoom():
    archive = ROOT / "build/freedoom-0.13.0.zip"
    if not archive.exists():
        print("Downloading Freedoom (23 MB) ...", flush=True)
        archive.parent.mkdir(exist_ok=True)
        with urllib.request.urlopen(FREEDOOM, timeout=60) as r, open(str(archive) + ".part", "wb") as f:
            shutil.copyfileobj(r, f)
        Path(str(archive) + ".part").replace(archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != FREEDOOM_SHA256:
        sys.exit("%s is not the file it should be. Delete it and try again." % archive)
    with zipfile.ZipFile(archive) as z:
        return "freedoom1.wad", z.read("freedoom-0.13.0/freedoom1.wad")


def read_wad(path):
    name, data = path.name.lower(), path.read_bytes()
    if name not in WADS:
        sys.exit("Doom tells its games apart by file name. Name the file one of: " + ", ".join(WADS))
    if data[:4] != b"IWAD":
        sys.exit("%s is not a complete Doom game (IWAD)." % path)
    return name, data


def package(a):
    """The bundle, and the name of the WAD if the user chose one."""
    names = ("nbt-doom", "doom.sh", "menu/libDoom.so", "menu/Doom.xml", "menu/Doom.manifest", "doom.conf")
    if any(not (FILES / n).exists() for n in names):
        sys.exit("Build it first: python build.py")
    files, chosen = [(n, (FILES / n).read_bytes(), n == "doom.conf") for n in names], ""
    if not a.program_only:
        name, data = read_wad(a.wad) if a.wad else freedoom()
        files.append((name, data, False))
        chosen = name if a.wad else ""
    return bundle(files), chosen


def install(a):
    payload, wad = package(a)
    remote(a, "install", str(len(payload)), payload=payload, wad=wad)
    print("Try it now:                      python tools/nbtdoom.py play\n"
          "Then add it to iDrive's menu:    python tools/nbtdoom.py menu on")


def usb(a):
    payload, wad = package(a)
    if not a.folder.is_dir():
        sys.exit("There is no %s." % a.folder)
    # "E:" alone means the current folder of that drive.
    to = Path(str(a.folder) + "/" if str(a.folder).endswith(":") else a.folder) / "doom"
    to.mkdir(exist_ok=True)
    (to / "doom.bin").write_bytes(payload)
    (to / "doom.sh").write_bytes(car_script(wad).encode("ascii"))
    if (to / "doom.bin").read_bytes() != payload:
        sys.exit("The stick did not keep what was written to it.")
    print("Ready: %s. Eject the stick, put it in the car, and in the terminal of the NBTApps app type:\n\n"
          "  sh /fs/usb0/doom/doom.sh install\n\nIf it finds no such file:  sh /mnt/umass*/doom/doom.sh install" % to)


def play(a):
    print("BACK on the controller ends the game, or here in another window: python tools/nbtdoom.py stop")
    remote(a, "play")


def menu(a):
    remote(a, "menu", a.state)
    print("To restart it: python tools/nbtdoom.py restart")
    if a.state == "on":
        print("If iDrive does not come up properly: python tools/nbtdoom.py menu off, then restart again.")


def restart(a):
    if not a.yes and input("Is the car parked? The display goes dark for a minute or so. [y/N] ").strip().lower() != "y":
        sys.exit("Nothing was done.")
    remote(a, "restart")


def uninstall(a):
    if not a.yes and input("Remove Doom from the car, with its saved games? [y/N] ").strip().lower() != "y":
        sys.exit("Nothing was done.")
    remote(a, "uninstall", "yes")


def plain(a):
    remote(a, a.command, *([a.setting] if a.command == "set" else []))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--host", default="169.254.199.119", help="the head unit's address (default: %(default)s)")
    p.add_argument("--port", type=int, default=22)
    p.add_argument("--ssh", default="ssh", help=argparse.SUPPRESS)
    commands = p.add_subparsers(dest="command", required=True, metavar="COMMAND")

    def command(name, action):
        c = commands.add_parser(name)
        c.set_defaults(action=action)
        return c
    for name, action in (("install", install), ("usb", usb)):
        c = command(name, action)
        if name == "usb":
            c.add_argument("folder", type=Path, metavar="FOLDER")
        c = c.add_mutually_exclusive_group()
        c.add_argument("--wad", type=Path, help="your own doom.wad, doom2.wad or doom1.wad")
        c.add_argument("--program-only", action="store_true", help="only update the program; the WAD on the car stays")
    command("play", play)
    command("menu", menu).add_argument("state", choices=("on", "off"))
    command("set", plain).add_argument("setting", metavar="NAME=VALUE")
    for name in ("stop", "log", "status"):
        command(name, plain)
    for name, action in (("restart", restart), ("uninstall", uninstall)):
        command(name, action).add_argument("--yes", action="store_true", help="do not ask")
    a = p.parse_args()
    try:
        a.action(a)
    except KeyboardInterrupt:
        sys.exit("\nInterrupted." + (" Doom may still be running: python tools/nbtdoom.py stop" if a.command == "play" else ""))


if __name__ == "__main__":
    main()
