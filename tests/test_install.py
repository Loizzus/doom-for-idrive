"""tools/nbtdoom.py against a pretend head unit: its shell scripts run for real, in a folder, with the test build of the game.
Only ssh itself and the commands a PC does not have are made up."""
import contextlib, io, shutil, subprocess, sys
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import nbtdoom
from run_tests import Script, unix

TOOLS = {
    # SSH arrives on the other computer; `on` goes to the one with iDrive.
    "uname": 'echo "${NODE:-hu-jacinto}"',
    "on": '[ "$1 $2" = "-f /net/hu-omap/" ] || exit 9; shift 2; NODE=${OTHER:-hu-omap} exec "$@"',
    "df": 'echo "Filesystem 1024-blocks Used Available Capacity Mounted on"; echo "/dev/hd0t178 900000 1 ${FREE:-500000} 1% /var"',
    "slay": 'exit 0',
}


def test_install(build, exe, work, wad):
    shutil.rmtree(work, ignore_errors=True)
    car, tools, files = work / "car", work / "tools", work / "files"
    for d in (car / "shmem", car / "opt/hmi/data/ID5/Plugins/Other", tools, files / "menu"):
        d.mkdir(parents=True)
    for name, text in TOOLS.items():
        (tools / name).write_text("#!/bin/sh\n%s\n" % text, newline="\n")
    for f in ("menu/libDoom.so", "menu/Doom.xml", "menu/Doom.manifest", "doom.conf", "doom.sh"):
        shutil.copy(build.DIST / "Doom" / f, files / f)
    shutil.copy(exe, files / "nbt-doom")
    conf = (files / "doom.conf").read_text()
    assert "\nSHOW_CONTROLS=1\n" in conf and "\nSOUND=all\n" in conf
    (files / "doom.conf").write_text(conf.replace("SHOW_CONTROLS=1", "SHOW_CONTROLS=0"), newline="\n")
    game, menu = car / "opt/nbt-doom", car / "opt/hmi/data/ID5/Plugins/Doom"
    script = Script().new_game().add("term")
    (work / "script.txt").write_text("\n".join(script.lines) + "\n", newline="\n")
    env, real, damage = {}, nbtdoom.ssh_command, [None]

    def ssh_command(a, script, words):
        command = real(a, script, words)
        assert command[-2] == "root@car" and command[command.index("-p") + 1] == "6969", command
        assert len(command[-1]) < 8900, "Dropbear takes no longer commands"
        return on_car(command[-1])

    def on_car(command):
        command = command.replace("/var/opt", unix(car / "opt")).replace("/dev/shmem", unix(car / "shmem"))
        settings = {"PATH": unix(tools) + ":/usr/bin:/bin", "DOOM_SCRIPT": unix(work / "script.txt"), "DOOM_LINK": unix(car / "shmem"), **env}
        return (["wsl", "-e"] if sys.platform == "win32" else []) + ["env", *("%s=%s" % kv for kv in settings.items()), "sh", "-c", command]

    def bundle(files):
        data = nbtdoom_bundle(files)
        return damage[0](data) if damage[0] else data
    nbtdoom_bundle, nbtdoom.bundle = nbtdoom.bundle, bundle
    nbtdoom.ssh_command, nbtdoom.FILES, nbtdoom.freedoom = ssh_command, files, lambda: ("freedoom1.wad", Path(wad).read_bytes())

    def do(*args, ok=True):
        """One command as typed; its output."""
        out, argv, result = io.StringIO(), sys.argv, None
        sys.argv = ["nbtdoom.py", "--host", "car", "--port", "6969", *args]
        try:
            with contextlib.redirect_stdout(out):
                nbtdoom.main()
        except SystemExit as e:
            result = e.code
        finally:
            sys.argv = argv
        assert (result is None) == ok, "%s: %s\n%s" % (args, result, out.getvalue())
        return out.getvalue()

    same = lambda a, b: a.read_bytes() == Path(b).read_bytes()
    names = lambda d: sorted(p.name for p in d.iterdir())
    # Refusals leave nothing behind.
    assert "not installed" in do("play", ok=False) and "not installed" in do("status")
    env["OTHER"] = "something"
    assert "not the iDrive side" in do("install", ok=False)
    env.clear()
    env["FREE"] = "40000"
    assert "Only 40000 KB are free" in do("install", ok=False) and not game.exists()
    env.clear()

    assert "  sound: ok" in do("install")
    assert names(game) == ["data", "doom.conf", "doom.sh", "freedoom1.wad", "menu", "nbt-doom"], names(game)
    assert same(game / "freedoom1.wad", wad) and same(game / "nbt-doom", exe) and same(game / "menu/libDoom.so", files / "menu/libDoom.so") and same(game / "doom.sh", files / "doom.sh")
    assert not menu.exists(), "installing must not touch iDrive"

    do("play")
    saves = list(game.glob("data/freedoom1.wad/.savegame/*"))
    assert saves, "no autosave after playing"
    do("menu", "on")
    assert names(menu) == ["Doom.manifest", "Doom.xml", "libDoom.so"] and same(menu / "Doom.xml", files / "menu/Doom.xml")

    before = (game / "doom.conf").read_text()
    assert "SCREEN=wide" in do("set", "SCREEN=wide")
    assert (game / "doom.conf").read_text() == before.replace("SCREEN=original", "SCREEN=wide")
    for bad in ("SCREEN=x", "TURN_DEGREES=46", "WAD=a;b", "WAD=../x", "NOPE=1", "WAD"):
        do("set", bad, ok=False)

    # A damaged or cut transfer changes nothing; a good update keeps settings and saves, and renews the menu entry.
    (files / "menu/Doom.xml").write_text("new")
    flip = lambda d: d[:-60000] + bytes([d[-60000] ^ 1]) + d[-59999:]
    for hurt in (flip, lambda d: d[:-1], lambda d: d[:len(d) // 2]):
        damage[0] = hurt
        do("install", "--program-only", ok=False) if hurt is not flip else do("install", ok=False)
        assert names(game) == ["data", "doom.conf", "doom.sh", "freedoom1.wad", "menu", "nbt-doom"] and not same(game / "menu/Doom.xml", files / "menu/Doom.xml")
    damage[0] = None
    do("install", "--program-only")
    assert same(menu / "Doom.xml", files / "menu/Doom.xml") and "SCREEN=wide" in (game / "doom.conf").read_text() and saves[0].exists()
    own = work / "DOOM.WAD"
    own.write_bytes(b"IWAD" + bytes(100))
    do("install", "--wad", str(own))
    assert "\nWAD=doom.wad\n" in (game / "doom.conf").read_text() and same(game / "doom.wad", own)
    own.write_bytes(b"PWAD" + bytes(100))
    do("install", "--wad", str(own), ok=False)

    (car / "shmem/nbt-doom.log").write_text("hello\n")
    assert "hello" in do("log") and "Menu entry: on" in do("status")
    # The store's copy has the same place in the menu: this script leaves that alone.
    store = car / "opt/nbtapp/apps/com.github.loizzus.doom"
    store.mkdir(parents=True)
    do("menu", "off")
    assert menu.exists() and "store" in do("menu", "on", ok=False) and "store" in do("install", ok=False)
    store.rmdir()
    do("menu", "off")
    assert not menu.exists() and game.exists()
    do("menu", "on")
    do("uninstall", "--yes")
    assert not menu.exists() and not game.exists() and names(car / "opt/hmi/data/ID5/Plugins") == ["Other"]
    # The stick, and what is typed on the phone.
    stick = work / "stick"
    stick.mkdir()
    own.write_bytes(b"IWAD" + bytes(100))
    assert "doom.sh install" in do("usb", str(stick), "--wad", str(own))
    env["NODE"] = "hu-omap"

    def typed(*words, script=None, ok=True, answer=""):
        # The stick's script names the car's folders itself: put this test's in their place.
        script = script or game / "doom.sh"
        text = script.read_text()
        here = work / "typed" / script.parent.name
        here.mkdir(parents=True, exist_ok=True)
        (here / "doom.sh").write_text(text.replace("/var/opt", unix(car / "opt")).replace("/dev/shmem", unix(car / "shmem")), newline="\n")
        if (script.parent / "doom.bin").exists():
            shutil.copy(script.parent / "doom.bin", here / "doom.bin")
        r = subprocess.run(on_car(" ".join(["sh", unix(here / "doom.sh"), *words])), input=answer.encode(), capture_output=True)
        assert (r.returncode == 0) == ok, (words, r.stdout, r.stderr)
        return r.stdout.decode()
    assert "Now try it" in typed("install", script=stick / "doom/doom.sh")
    assert same(game / "doom.wad", own) and "\nWAD=doom.wad\n" in (game / "doom.conf").read_text()
    assert names(game) == ["data", "doom.conf", "doom.sh", "doom.wad", "menu", "nbt-doom"], names(game)
    assert "appears under My Vehicle" in typed("menu", "on") and "Menu entry: on" in typed("status") and "Menu entry: off" in typed("menu", "off") + typed("status")
    assert "SOUND=effects" in typed("set", "SOUND=effects") and "Settings:" in typed("set", "SOUND=loud", ok=False)
    assert typed("check").count(": ok") == 4
    good = (game / "nbt-doom").read_bytes()
    (game / "nbt-doom").write_text('#!/bin/sh\n[ "$2" != display ] || { echo broken; kill -SEGV $$; }\necho "$2: ok"\n', newline="\n")
    said = typed("check", ok=False)
    assert said.count(": ok") >= 3 and "display: FAILED" in said and "report" in said, said
    (game / "nbt-doom").write_bytes(good)
    assert "Commands:" in typed("dance", ok=False)
    typed("uninstall", answer="no\n", ok=False)
    assert game.exists() and "Removed" in typed("uninstall", answer="yes\n") and not game.exists()
    env.clear()
    # Restarting ends the connection, so only the refusal can be tried here.
    assert "volume knob" in do("restart", "--yes", ok=False)
    # The options for the head unit's old SSH must be ones this PC's ssh accepts.
    r = subprocess.run(real(SimpleNamespace(ssh="ssh", host="car", port=22), "", [])[:-2] + ["-G", "car"], capture_output=True, text=True)
    assert r.returncode == 0 and "ssh-rsa" in r.stdout, r.stderr
