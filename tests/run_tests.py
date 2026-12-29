"""Runs the car's code on a PC. The game is built as a 32-bit Linux program, like the head unit's word size, with undefined
behaviour turned into a crash, and played through scripts. On Windows the programs run in WSL."""
import concurrent.futures, os, re, shutil, struct, subprocess, sys, time
from pathlib import Path

# The music passes through a temporary file. Games that run side by side need one each.
TEMPORARY = ["-DM_TempFile=own_temporary_file"]
TARGET = ["-target", "x86-linux-musl", "-static", "-g", "-O1"]


def unix(path):
    path = Path(path).resolve()
    return "/mnt/%s%s" % (path.drive[0].lower(), path.as_posix()[2:]) if os.name == "nt" else str(path)


def execute(program, *args, env=None, timeout=40, cwd=None):
    cmd = ["env"] + ["%s=%s" % kv for kv in (env or {}).items()] + ["timeout", "-s", "KILL", str(timeout), unix(program), *map(str, args)]
    if os.name == "nt":
        cmd = ["wsl", "-e"] + cmd
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    return r.returncode, r.stdout + r.stderr


class Script:
    """Presses and pedals over time, in the words of fake_car.c."""
    def __init__(self):
        self.t, self.knob, self.count, self.lines, self.car = 500, 100, 0, [], ["0", "0", "0", "3", "0", "0"]

    def add(self, text):
        self.lines.append("%d %s" % (self.t, text))
        return self

    def wait(self, ms):
        self.t += ms
        return self

    def controller(self, push=0, tilt=0):
        self.count = (self.count + 1) % 255
        return self.add("most e5 3 c46 %02x%04x%02x%02x0000ff" % (self.count, self.knob & 0xFFFF, push, tilt))

    def turn(self, clicks, gap=60):
        for _ in range(abs(clicks)):
            self.knob += 1 if clicks > 0 else -1
            self.controller().wait(gap)
        return self

    def push(self, ms=100):
        return self.controller(push=1).wait(ms).controller().wait(250)

    def tilt(self, way, ms=100):
        return self.controller(tilt={"up": 1, "right": 4, "down": 7, "left": 10}[way]).wait(ms).controller().wait(250)

    def button(self, name, ms=100):
        i = ["menu", "back", "option", "com", "media", "nav", "map"].index(name)
        self.add("most e5 3 c47 " + "".join("01" if k == i else "00" for k in range(7))).wait(ms)
        return self.add("most e5 3 c47 " + "00" * 7).wait(100)

    def drive(self, ms=0, **values):
        for k, v in values.items():
            self.car[["pedal", "brake", "steering", "gear", "parking", "speed"].index(k)] = str(v)
        return self.add("car " + " ".join(self.car)).wait(ms)

    def new_game(self):     # title, New Game, first episode, skill as offered
        return self.push().wait(300).push().wait(300).push().wait(300).push().wait(3500)     # the level's automatic save comes after 2 s

    def state(self):
        return self.add("state")


class Game:
    def __init__(self, exe, work, name, wad, conf="", size="1280x480"):
        self.exe, self.dir, self.name, self.size = exe, work / name, name, size
        shutil.rmtree(self.dir, ignore_errors=True)
        self.dir.mkdir(parents=True)
        shutil.copy(wad, self.dir / Path(wad).name)
        (self.dir / "doom.conf").write_text(("" if "SHOW_CONTROLS" in conf else "SHOW_CONTROLS=0\n") + conf)

    def play(self, script, linked=True, limit=40, **more):
        (self.dir / "script.txt").write_text("\n".join(script.lines) + "\n", newline="\n")
        (self.dir / "link.car").write_bytes(b"\0" * 28)
        env = {"DOOM_SCRIPT": unix(self.dir / "script.txt"), "DOOM_SIZE": self.size, "DOOM_LINK": unix(self.dir), **more}
        code, out = execute(self.exe, "--home", unix(self.dir), *(["--child"] if linked else []), env=env, timeout=limit)
        log = self.dir / "link.log"
        out += log.read_text(errors="replace") if linked and log.exists() else ""
        (self.dir / "output.txt").write_text(out)
        states = [dict(re.findall(r"(\w+)=(\S+)", l)) for l in out.splitlines() if l.startswith("STATE")]
        states = [{k: int(v) if re.fullmatch(r"-?\d+", v) else v for k, v in s.items()} for s in states]
        assert code == 0, "%s: exit %s\n%s" % (self.name, code, "\n".join(l for l in out.splitlines() if re.match("STATE|LATE|leaving|quit|autosave", l)))
        assert "FAKE CAR" not in out, out[-2000:]
        calls = re.findall(r"audioconn (-.) \d", out)
        assert not calls or calls[-1] == "-r", "the radio did not come back"
        assert "LATE" not in out, "the computer was too busy for a fair test: " + re.search("LATE.*", out)[0]
        return states, out

    def shot(self, name):
        return "shot " + unix(self.dir / name)

    def keys(self):
        return struct.unpack("<II", (self.dir / "link.keys").read_bytes())


def moved(a, b):
    return ((a["x"] - b["x"]) ** 2 + (a["y"] - b["y"]) ** 2) ** 0.5


def bearing(a, b):      # direction of the movement from a to b, relative to where a looks: 0 ahead, 90 left
    import math
    return (math.degrees(math.atan2(b["y"] - a["y"], b["x"] - a["x"])) - a["angle"]) % 360


def turn_of(a, b):      # + is left, as Doom counts
    return (b["angle"] - a["angle"] + 180) % 360 - 180


def test_knob(new):
    """Started over SSH: no menu page, so no pedals. The knob does everything."""
    g = new("knob")
    s = Script().new_game().add(g.shot("game.ppm")).state()
    s.turn(6, 150).wait(300).state().turn(-6, 150).wait(300).state()
    s.tilt("up", 500).state().push(300).wait(300).state().wait(1500)
    s.button("option").wait(300).state().add(g.shot("menu.ppm")).tilt("right").wait(300).state().add("term")
    (start, right, back, ahead, shot, menu, closed, end), out = g.play(s, linked=False)
    assert start["gamestate"] == 0 and start["usergame"] == 1 and start["health"] == 100
    assert start["order"] == "0x500,0x50d,0x100,0x20" and start["visible"] == 1, start
    assert -36 < turn_of(start, right) < -24, turn_of(start, right)
    assert abs(turn_of(start, back)) <= 1
    assert moved(back, ahead) > 40 and min(bearing(back, ahead), 360 - bearing(back, ahead)) < 10, bearing(back, ahead)
    assert shot["ammo"] < ahead["ammo"]
    assert menu["menu"] == 1 and closed["menu"] == 0
    assert "autosave: done" in out
    return g


def test_pedals(new):
    g = new("pedals")
    s = Script().drive().new_game().add(g.shot("game.ppm")).state()
    s.drive(600, pedal=50).drive(pedal=0).wait(500).state()             # 1 walk
    s.drive(600, brake=1).drive(brake=0).wait(500).state()              # 2 back
    s.drive(600, pedal=100).drive(pedal=0).wait(500).state()            # 3 run
    s.drive(600, brake=1).drive(600, brake=1).drive(brake=0).wait(500).state()  # 4
    s.tilt("left", 400).wait(400).state().tilt("right", 400).wait(400).state()  # 5, 6 strafe
    s.drive(500, steering=600).drive(steering=0).wait(200).state()      # 7 wheel right
    s.drive(500, steering=-600).drive(steering=0).wait(200).state()     # 8 wheel left
    s.turn(5, 150).wait(200).state().turn(-5, 150).wait(200).state()    # 9, 10 knob
    s.push(300).wait(300).state().wait(400).tilt("down", 300).wait(300).state()     # 11, 12 fire
    s.add("most e5 3 c47 00000000010000").wait(100).turn(10, 100).wait(200).state()  # 13 MEDIA + knob strafes
    s.add("most e5 3 c47 00000000000000").wait(300).tilt("up", 1200).wait(300).state()   # 14 the next weapon, however long it is held
    s.button("option").wait(300).state().tilt("left").wait(300).state().add("term")      # 15, 16 the menu, closed
    st, out = g.play(s)
    walk, run = moved(st[0], st[1]), moved(st[2], st[3])
    assert walk > 30 and run > 1.5 * walk, (walk, run)
    assert 170 < bearing(st[1], st[2]) < 190, bearing(st[1], st[2])
    assert 80 < bearing(st[4], st[5]) < 100 and 260 < bearing(st[5], st[6]) < 280, (bearing(st[4], st[5]), bearing(st[5], st[6]))
    assert turn_of(st[6], st[7]) < -15 and turn_of(st[7], st[8]) > 15
    assert abs(turn_of(st[6], st[8])) < 12
    assert -32 < turn_of(st[8], st[9]) < -18 and abs(turn_of(st[8], st[10])) <= 1
    assert st[11]["ammo"] < st[10]["ammo"] and st[12]["ammo"] < st[11]["ammo"]
    assert abs(turn_of(st[12], st[13])) <= 1 and moved(st[12], st[13]) > 5 and 250 < bearing(st[12], st[13]) < 290
    assert (st[14]["menu"], st[15]["menu"], st[16]["menu"]) == (0, 1, 0)
    assert g.keys()[1], "a tilt to the left must tell the menu page to come back"
    return g


def test_car_moves(new):
    """The game must stop for a moving car or a gear, and pedals must not play then."""
    g = new("moving")
    s = Script().drive().new_game().state()
    s.drive(200, speed=20, pedal=60).add(g.shot("moving.ppm")).wait(1000).state().wait(1500).state()
    s.drive(400, speed=0, pedal=0).state()
    s.drive(300, gear=5, pedal=60).add(g.shot("gear.ppm")).wait(900).state()
    s.drive(300, gear=3, pedal=0).wait(300).state()
    s.add("most 5 0 621 0a00").wait(500).state().add("most 5 0 621 0000").wait(500).button("back").state().add("term")
    st, out = g.play(s)
    assert st[2]["leveltime"] - st[1]["leveltime"] == 0, "the game ran while the car moved"
    assert st[3]["leveltime"] - st[2]["leveltime"] < 25, "the game caught up on the time it was paused"
    assert moved(st[0], st[2]) == 0 and moved(st[3], st[4]) == 0
    assert st[4]["leveltime"] < st[5]["leveltime"]
    assert g.keys()[1] == 0, "BACK must leave"
    return g


def test_reverse_and_resume(new):
    """Reverse saves and ends the game at once; the next start goes on from there."""
    g = new("resume", size="1920x720")
    s = Script().drive().new_game().drive(500, pedal=50).drive(300, pedal=0).turn(9, 150).wait(400).state().drive(3000, gear=2)
    (before,), out = g.play(s)
    assert "leaving: reverse gear" in out and "autosave: done" in out, out[-800:]
    s = Script().drive().controller().wait(1800).state().add(g.shot("resumed.ppm"))
    s.button("option").wait(300).turn(-1).wait(200).add(g.shot("quit.ppm")).push().wait(300).add(g.shot("sure.ppm")).push().wait(3000).state()
    st, out = g.play(s)
    assert moved(before, st[0]) < 2 and abs(turn_of(before, st[0])) < 2 and st[0]["usergame"] == 1, (before, st[0])
    assert "quit from the menu" in out and len(st) == 1
    s = Script().wait(1500).state().add("term")
    st, out = g.play(s)
    assert st[0]["usergame"] == 0, "after Quit Game the next start is a new one"
    return g


def test_store_folders(new):
    """As the store installs it: the WAD beside the program, settings and saves in a folder of their own. Settings as people type them."""
    g = new("store", conf="x" * 390 + "SHOW_CONTROLS=1" * 20 + "\nSHOW_CONTROLS=Off\r\nALWAYS_RUN=maybe\nSOUND=off")
    app = g.dir / "app"
    app.mkdir()
    g.exe = Path(shutil.copy(g.exe, app / "nbt-doom"))
    for wad in g.dir.glob("*.wad"):
        wad.rename(app / wad.name)
    st, out = g.play(Script().new_game().state().add("term"))
    assert st[0]["usergame"] == 1 and "/app/freedoom1.wad" in out and "audioconn" not in out, out[-600:]
    assert list(g.dir.glob("data/freedoom1.wad/.savegame/*")) and len(list(app.iterdir())) == 2, "saves belong in the data folder"
    return g


def test_controls_screen(new):
    """Every start shows the controls; the game waits behind them. Without the menu page BACK ends it from there."""
    g = new("controls", conf="SHOW_CONTROLS=1\nSOUND=off\n")
    s = Script().wait(1000).add(g.shot("knob.ppm")).drive(400).add(g.shot("pedals.ppm")).state().push().wait(700).state()
    s.new_game().state().add("term")
    (waiting, title, game, end), out = g.play(s)
    assert waiting["menu"] == 0 and title["menu"] == 0, "the push that starts the game must do nothing else"
    assert title["posted"] > waiting["posted"] and game["usergame"] == 1, game
    assert (g.dir / "knob.ppm").read_bytes() != (g.dir / "pedals.ppm").read_bytes() and "audioconn" not in out
    s = Script().wait(500).button("back").wait(3000)
    st, out = g.play(s, linked=False)
    assert "leaving: asked to" in out and not st, out[-500:]
    return g


def test_second_library(new):
    """When the C library brings no messages, the C++ one takes over, and the controller works through it."""
    g = new("second", conf="SOUND=off\n")
    s = Script().drive().new_game().state().turn(4, 250).wait(500).state().button("option").wait(500).state().add("term")
    (game, turned, menu, end), out = g.play(s, DOOM_SILENT="1")
    assert "trying the other library" in out and game["usergame"] == 1 and menu["menu"] == 1, out[-1500:]
    assert -26 < turn_of(game, turned) < -14, turn_of(game, turned)
    return g


def test_options(new):
    """MENU opens Doom's menu, and Options in it the settings; the knob moves a slider; the settings are there again after a restart."""
    g = new("options", conf="SOUND=off\n")
    s = Script().drive().new_game().state().button("menu").wait(500).state().turn(1).wait(100).push().add(g.shot("options.ppm"))
    s.turn(4, 150).push().add(g.shot("adjust.ppm")).turn(3, 150).push().wait(200).state()           # turning speed 5 -> 8
    s.turn(1, 150).push().wait(300).push().turn(-3, 150).push().wait(200).add(g.shot("volume.ppm")).state()     # effects 8 -> 5
    s.button("menu").wait(500).state().turn(4, 250).wait(500).state().button("menu").wait(300).tilt("right").wait(300).state().add("term")
    (game, opened, speed, quiet, closed, turned, again, end), out = g.play(s)
    assert game["menu"] == 0 and opened["menu"] == 1 and speed["speed"] == 8, (opened, speed)
    assert quiet["sfx"] == 5 and quiet["menu"] == 1 and closed["menu"] == 0, (quiet, closed)
    assert -31 < turn_of(closed, turned) < -23, "four clicks at 1.3 times the speed: %d" % turn_of(closed, turned)
    assert again["menu"] == 0 and g.keys()[1], "iDrive must be told that MENU was for the game"
    (kept, end), out = g.play(Script().drive().wait(1500).state().add("term"))
    assert kept["speed"] == 8 and kept["sfx"] == 5, kept
    return g


def test_weapons_map_dying(new):
    g = new("weapons", conf="SOUND=off\n")
    s = Script().drive().new_game().state().push(2500).wait(300).state().add("do arm").wait(200)      # the knob held down
    for _ in range(8):                                      # 0-7: every weapon in turn, and round again
        s.tilt("up").wait(1300).state()
    s.button("map").wait(300).add(g.shot("map.ppm")).state().button("map").wait(300).state()        # 8, 9
    s.add("do die").wait(2500).add(g.shot("dead.ppm")).state().push().wait(2500).state().add("term")    # 10, 11
    st, out = g.play(s)
    before, after = st.pop(0), st.pop(0)
    assert before["ammo"] - after["ammo"] >= 4 and after["menu"] == 0, "held down, it must keep firing: %s" % after
    weapons = [x["weapon"] for x in st[:8]]
    # Doom has the chainsaw take the place of the fist, so seven of the eight can be chosen.
    assert weapons == [2, 3, 4, 5, 6, 7, 1, 2], "weapons: %s" % weapons
    assert (st[8]["automap"], st[9]["automap"]) == (1, 0) and g.keys()[1], "MAP opens and closes the map"
    assert st[10]["dead"] == 1 and st[11]["dead"] == 0 and st[11]["health"] == 100 and st[11]["map"] == 1, (st[10], st[11])


MENU_SPOT = {n: i for i, n in enumerate("god kfa fa walls level reveal strength invulnerable invisible suit computer light saw music position".split())}


class CheatMenu:
    """Finds its way in the list as a player does, with the knob."""
    def __init__(self, script):
        self.s, self.at = script, 0

    def open(self, first=False):
        self.s.button("option").wait(200)
        if first:
            self.s.turn(4, 120).wait(150)
        self.s.push().wait(150)
        return self

    def pick(self, name):
        self.s.turn(MENU_SPOT[name] - self.at, 80).wait(150).push().wait(100)
        self.at = MENU_SPOT[name]
        return self


def test_cheats_that_switch(new):
    """Every code that changes the player, each on its own, straight from the list."""
    g = new("cheats", conf="SOUND=off\n")
    s = Script().drive().wait(500).push().wait(200).turn(4, 120).push().wait(200).add(g.shot("early.ppm")).state().push().wait(200).state()    # 0, 1: no game yet
    s.tilt("up").wait(200).turn(-4, 120).push().wait(300).push().wait(300).push().wait(3500).state()     # 2
    m = CheatMenu(s).open(first=True)
    s.add(g.shot("list.ppm"))
    for name in ("god", "fa", "kfa", "walls", "reveal", "strength", "invulnerable", "invisible", "suit", "computer", "light", "saw", "position"):
        m.pick(name)
        s.state()                                                                               # 3-15
    s.add(g.shot("end.ppm")).tilt("right").wait(400).state()                                    # 16 playing again
    m.open().pick("god").pick("walls").pick("light").pick("reveal").pick("reveal")
    s.add(g.shot("off.ppm")).tilt("right").wait(400).add(g.shot("back.ppm")).state().add("term")       # 17
    st, out = g.play(s, limit=60)
    assert st[0]["menu"] == 1 and st[1]["menu"] == 0 and st[2]["usergame"] == 1 and st[2]["guns"] == 2, st[:3]
    god, fa, kfa, walls, reveal, strength, vulnerable, invisible, suit, computer, light, saw, position, playing, off = st[3:18]
    assert all(x["menu"] == 1 for x in st[3:16]) and playing["menu"] == 0
    assert god["cheats"] == 2 and fa["guns"] >= 8 and fa["armor"] == 200 and fa["cards"] == 0 and kfa["cards"] == 6, (god, fa, kfa)
    assert walls["cheats"] == 3 and reveal["revealed"] == 1, (walls, reveal)
    # In the order of the list: strength, invulnerability, invisibility, suit, computer map, light.
    assert [x["powers"] for x in (strength, vulnerable, invisible, suit, computer, light)] == [2, 3, 7, 15, 31, 63], [x["powers"] for x in st[8:14]]
    assert off["cheats"] == 0 and off["powers"] & 32 == 0 and off["revealed"] == 0 and off["usergame"] == 1, off


def test_map_zoom_and_cheat_levels(new):
    """The knob zooms the open map and turns the player otherwise; the cheats that open a second list."""
    g = new("zoom", conf="SOUND=effects\n")
    s = Script().drive().new_game().state().button("map").wait(300).add(g.shot("map.ppm")).turn(4, 120).wait(300).add(g.shot("closer.ppm"))
    s.turn(-6, 120).wait(300).add(g.shot("away.ppm")).turn(60, 30).wait(300).add(g.shot("closest.ppm")).turn(-90, 30).wait(300).add(g.shot("furthest.ppm")).state()    # 0, 1
    s.button("map").wait(200).turn(3, 150).wait(300).state()                                    # 2 turned
    m = CheatMenu(s).open(first=True).pick("music")
    s.add(g.shot("music.ppm")).turn(2, 120).push().wait(300).add(g.shot("music2.ppm")).state().tilt("right").wait(300)      # 3
    m.open().pick("level")
    s.add(g.shot("levels.ppm")).turn(-1, 120).push().wait(3500).state()                         # 4 round to the last one, E4M9
    m.open().pick("level")
    s.turn(-8, 120).turn(-8, 120).push().wait(3500).state().add("term")                         # 5
    st, out = g.play(s, limit=60)
    assert st[1]["automap"] == 1 and abs(turn_of(st[0], st[1])) <= 1 and turn_of(st[1], st[2]) < -10 and st[2]["automap"] == 0, st[:3]
    pictures = [(g.dir / (n + ".ppm")).read_bytes() for n in ("map", "closer", "away", "closest", "furthest")]
    assert len(set(pictures)) == 5, "every zoom looks different"
    assert st[3]["menu"] == 1 and (st[4]["episode"], st[4]["map"], st[4]["menu"]) == (4, 9, 0), st[3:5]
    assert (st[5]["episode"], st[5]["map"], st[5]["health"]) == (3, 2, 100), st[5]


def test_cheats_doom2(new):
    if not new.doom2:
        return
    g = new("cheats2", wad=new.doom2, conf="SOUND=off\n")
    s = Script().drive().controller().wait(500).add("do map 1 1").wait(3000)
    m = CheatMenu(s).open(first=True).pick("walls")
    s.add(g.shot("list.ppm")).state()
    m.pick("level")
    s.add(g.shot("levels.ppm")).turn(-1, 120).push().wait(3500).state()
    s.button("option").wait(200).add(g.shot("main.ppm")).turn(-4, 120).push().wait(200).turn(2, 120).push().wait(200).push().wait(3000)          # a new game, on Nightmare
    m.open(first=True).pick("god")       # the list opens where it was left
    s.add(g.shot("nightmare.ppm")).state().add("term")
    st, out = g.play(s)
    assert st[0]["cheats"] == 1 and st[1]["map"] == 32 and st[2]["map"] == 1 and (st[2]["cheats"], st[2]["menu"], st[2]["line"]) == (0, 1, 0), st


def test_saves_and_levels(new):
    """Saving and loading in the menu, the way to the next level, and leaving between two levels."""
    g = new("saves", conf="SOUND=off\n")
    s = Script().drive().new_game()
    s.button("option").wait(200).turn(3, 150).push().wait(200).push().wait(200).push().wait(500).state()     # 0 saved in the first place
    s.drive(700, pedal=100).drive(400, pedal=0).turn(9, 100).wait(300).state()                      # 1 gone elsewhere
    s.button("option").wait(200).turn(-1, 150).push().wait(200).push().wait(2500).state()            # 2 loaded
    s.add("do exit").wait(1500).state().push().wait(1200).push().wait(1200).push().wait(2500).state()   # 3 counting, 4 next level
    s.add("do exit").wait(1500).state().add("term")                                                 # 5 left while counting
    st, out = g.play(s)
    assert st[0]["menu"] == 0 and moved(st[0], st[1]) > 40 and moved(st[0], st[2]) < 2 and abs(turn_of(st[0], st[2])) < 2, st[:3]
    assert st[3]["gamestate"] == 1 and (st[4]["gamestate"], st[4]["map"]) == (0, 2) and st[5]["gamestate"] == 1, st[3:]
    assert "autosave: done" in out
    (after, end), out = g.play(Script().drive().wait(1800).state().add("term"))
    assert after["map"] == 3 and after["usergame"] == 1, "the finished level must stay finished: %s" % after


def test_doom2_story(new):
    """The story pages of Doom II: one between levels, one with the cast at the end."""
    if not new.doom2:
        return print("     no freedoom2.wad beside freedoom1.wad: Doom II is not tested")
    g = new("story", wad=new.doom2, conf="SOUND=off\n")
    s = Script().drive().wait(500).add("do map 1 6").wait(2500).state().add("do exit").wait(1200).push().wait(1200).push().wait(3500).state()
    s.push().wait(3000).state().add("do map 1 30").wait(2500).add("do exit").wait(1500).push().wait(1200).push().wait(3000).add(g.shot("end.ppm")).state()
    s.button("option").wait(300).state().add("term")
    st, out = g.play(s)
    assert (st[0]["map"], st[1]["gamestate"], st[2]["gamestate"], st[2]["map"]) == (6, 2, 0, 7), st[:3]
    assert st[3]["gamestate"] == 2 and st[4]["menu"] == 1, st[3:]
    return g


def tour_test(which, episode, first, last):
    """Every level loads, runs and is drawn, on the hardest skill, which has the most in it."""
    def test(new):
        wad = new.doom2 if which == 2 else None
        if which == 2 and not wad:
            return
        count = last - first + 1
        g = new("tour%d%d%02d" % (which, episode, first), conf="SOUND=off\n", **({"wad": wad} if wad else {}))
        st, out = g.play(Script().drive().wait(300).add("do tour %d %d %d" % (episode, first, last)).wait(2200 * count + 2000).state().add("term"), limit=60)
        seen = re.findall(r"LEVEL (\d+) (\d+)", out)
        assert seen == [(str(episode), str(m)) for m in range(first, last + 1)], seen
    test.__name__ = "test_levels_doom%d_e%d_%d_to_%d" % (which, episode, first, last)
    return test


def heard(g):
    """What the speakers played: the louder channel's level for every 1/20 s."""
    data = memoryview((g.dir / "sound.raw").read_bytes()).cast("h")
    n = 2205 * 2
    return [max(sum(abs(v) for v in data[i + c:i + n:16]) / (n / 16) for c in (0, 1)) for i in range(0, len(data) - n, n)]


def test_effects(new):
    """Shots are heard at once, on time; the first connection is refused, as the car does at times."""
    g = new("effects", conf="SOUND=effects\n")
    s = Script().wait(5500).new_game().wait(1500).state().push(100).wait(1000).state().add("term")
    (before, after, end), out = g.play(s, linked=False, DOOM_REFUSE="1")
    levels = heard(g)
    at = before["heard"] // 2205
    assert re.findall(r"audioconn (-. \d+)", out) == ["-b 256", "-b 0", "-r 0"], out[-800:]
    quiet, shot = max(levels[at - 6:at - 1]), max(levels[at:at + 14])
    assert quiet < 40 and shot > 1000, (quiet, shot)
    first = next(i for i, v in enumerate(levels[at:]) if v > 500)
    assert first <= 7, "the shot is heard only after %d ms" % (first * 50)
    return g


def test_music(new):
    """Music plays from the title on; a car that drives off hears the radio again, and the music goes on when it stops."""
    g = new("music")
    s = Script().drive().wait(2500).state().new_game().drive(200, speed=20).wait(600).state().wait(2500).state()
    s.drive(200, speed=0).wait(2500).state().add("term")
    (title, moving, gone, back, end), out = g.play(s)
    levels = heard(g)
    assert title["connected"] and moving["connected"] and not gone["connected"] and back["connected"], (title, moving, gone, back)
    assert g.keys()[1], "iDrive must be told to stay when the sound source changes"
    t = title["heard"] // 2205
    assert sum(levels[5:t]) / (t - 5) > 150, levels[:t]
    stop = moving["heard"] // 2205
    assert max(levels[stop - 4:stop]) == 0, "silent while the car moves"
    assert sum(levels[-20:]) / 20 > 100, levels[-20:]
    return g


def size_test(size, conf):
    def test(new):
        g = new("size" + size, conf=conf, size=size)
        g.play(Script().drive().new_game().add(g.shot("game.ppm")).state().add("term"))
    test.__name__ = "test_size_" + size
    return test


TOURS = [tour_test(1, e, 1, 9) for e in (1, 2, 3, 4)] + [tour_test(2, 1, m, m + 7) for m in (1, 9, 17, 25)]
TESTS = [test_store_folders, test_controls_screen, test_second_library, test_options, test_weapons_map_dying, test_saves_and_levels, test_cheats_that_switch, test_map_zoom_and_cheat_levels, test_cheats_doom2, test_doom2_story, test_effects, test_music, test_knob, test_pedals, test_car_moves, test_reverse_and_resume, size_test("800x480", ""),
         size_test("1440x540", "SCREEN=wide\n"), size_test("960x480", "SCREEN=full\n")] + TOURS


def main(build, engine, wad):
    if not wad:
        sys.exit("the tests need a WAD: --wad freedoom1.wad")
    sys.path.insert(0, str(build.ROOT / "tests"))
    import check_elf
    for f in ("nbt-doom", "menu/libDoom.so"):
        check_elf.check(build.DIST / "Doom" / f)
    o, t = build.BUILD / "test", build.ROOT / "tests"
    link = ['-DLINK_CAR_FILE=(link_path("link.car"))', '-DLINK_KEYS_FILE=(link_path("link.keys"))', '-DLINK_PAGE_LOG=(link_path("link.page"))', '-DLOG_FILE=(link_path("link.log"))',
            "-include", str(t / "include/link_path.h")]
    base = TARGET + ["-fwrapv", "-fno-strict-aliasing", "-fsigned-char", "-I", str(t / "include"), "-DTESTING"]
    # The games mostly wait for the clock, so they can all run at once.
    # The engine itself relies on old habits (shifts of negative numbers), so only our own files are checked strictly.
    # But a misaligned access, which ends the program in the car, stops the engine here too.
    jobs = [(engine / (n + ".c"), o / (n + ".o"), base + build.DEFINES + (TEMPORARY if n == "i_oplmusic" else []) + ["-w", "-fno-sanitize=all", "-fsanitize=alignment", "-fsanitize-trap=alignment", "-isystem", str(engine)]) for n in build.ENGINE]
    strict = ["-fsanitize=undefined", "-fsanitize-trap=undefined", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-sign-compare"]
    jobs += [(build.SRC / "doom" / (n + ".c"), o / ("our_%s.o" % n), base + strict + link + build.DEFINES + ["-isystem", str(engine)]) for n in build.OURS]
    jobs += [(t / "fake_car.c", o / "fake_car.o", base + link + build.DEFINES + ["-w", "-isystem", str(engine)]),
             (t / "test_logic.c", o / "test_logic.o", base + strict + ["-isystem", str(engine)]),
             (t / "test_plugin.cpp", o / "test_plugin.o", base + strict + link + ["-std=c++11", "-fno-exceptions"])]
    build.compile_all(jobs)
    skip = ("test_logic.o", "test_plugin.o")
    build.run(build.ZIG + ["cc", "-o", o / "doom"] + TARGET + [j[1] for j in jobs if j[1].name not in skip])
    build.run(build.ZIG + ["cc", "-o", o / "logic"] + TARGET + [o / "test_logic.o", o / "our_controls.o", o / "our_carbus.o"])
    build.run(build.ZIG + ["c++", "-o", o / "plugin"] + TARGET + [o / "test_plugin.o"])

    def new(name, wad=wad, **kw):
        return Game(o / "doom", o / "games", name, wad, **kw)
    second = Path(wad).with_name("freedoom2.wad")
    new.doom2 = second if second.exists() else None

    def program(name):
        d = o / ("run_" + name)
        d.mkdir(exist_ok=True)
        code, out = execute(o / name, env={"DOOM_LINK": unix(d)})
        assert code == 0, "%s: exit %d\n%s" % (name, code, out)
        return out.strip()

    def emulate(*args):     # the finished ARM files, in a CPU emulator
        r = subprocess.run([sys.executable, str(t / "run_arm.py"), *args], capture_output=True, text=True, timeout=90)
        assert r.returncode == 0, (r.stdout + r.stderr)[-1500:]
        return r.stdout.strip()

    def install():
        import test_install
        test_install.test_install(build, o / "doom", o / "install", wad)
        return "ok   installer"

    def play(test):
        test(new)
        return "ok   " + test.__name__

    failed, began = 0, time.monotonic()
    with concurrent.futures.ThreadPoolExecutor(12) as pool:
        played = {f: pool.submit(play, f) for f in TESTS}

        def emulate_game():     # goes on from a save of this one
            played[test_pedals].exception()
            return emulate("game", str(wad))
        jobs = [pool.submit(program, "logic"), pool.submit(program, "plugin"), pool.submit(install), *played.values(),
                *(pool.submit(emulate, name) for name in ("unpack", "page", "math")), pool.submit(emulate_game)]
        ends = {}
        for job in jobs:
            job.add_done_callback(lambda j: ends.setdefault(j, time.monotonic() - began))
        concurrent.futures.wait(jobs)
    # Only now: the installer's test catches everything printed while it runs.
    for job in jobs:
        error = job.exception()
        failed += error is not None
        print("%s (%.0f s)" % ("FAILED %r" % error if error else job.result(), ends[job]))
    if failed:
        sys.exit("%d of %d tests failed" % (failed, len(jobs)))
