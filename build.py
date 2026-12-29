#!/usr/bin/env python3
"""Builds Doom for the NBT Evo head unit into dist/. Needs git and: pip install ziglang pyelftools

  python build.py            the head unit's program and menu page
  python build.py --test     also builds and runs the tests, in about a minute
                             (needs Linux or WSL, pip install unicorn, and a WAD: --wad FILE)
"""
import argparse, concurrent.futures, os, re, shutil, struct, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
BUILD, DIST, SRC = ROOT / "build", ROOT / "dist", ROOT / "src"
ENGINE_URL = "https://github.com/ozkl/doomgeneric"
ENGINE_COMMIT = "e257a09527062bfb986b6e5e0780839b6cbd5b71"
# The music: Chocolate Doom 2.1.0, the last kind with a synthesiser light enough for the car.
MUSIC_URL = "https://github.com/chocolate-doom/chocolate-doom"
MUSIC_COMMIT = "d61a8018fd43137342a587b6e05a487e8c3a566b"
MUSIC_FILES = ["opl/dbopl.c", "opl/dbopl.h", "opl/opl.h", "opl/opl_queue.c", "opl/opl_queue.h", "src/i_oplmusic.c", "src/midifile.c", "src/midifile.h"]
ZIG = [sys.executable, "-m", "ziglang"]

ENGINE = """dummy doomdef doomstat dstrings d_event d_items d_iwad d_loop d_main d_mode d_net f_finale f_wipe g_game
hu_lib hu_stuff info i_cdmus i_endoom i_joystick i_scale i_sound i_system i_timer memio m_argv m_bbox m_cheat m_config
m_controls m_fixed m_menu m_misc m_random p_ceilng p_doors p_enemy p_floor p_inter p_lights p_map p_maputl p_mobj p_plats
p_pspr p_saveg p_setup p_sight p_spec p_switch p_telept p_tick p_user r_bsp r_data r_draw r_main r_plane r_segs r_sky
r_things sha1 sounds statdump st_lib st_stuff s_sound tables v_video wi_stuff w_checksum w_file w_main w_wad z_zone
w_file_stdc i_input i_video doomgeneric mus2mid midifile i_oplmusic opl_queue dbopl""".split()
OURS = "main controls carbus most most_second display process panel unpack audio sound automap cheats".split()
DEFINES = ["-DCMAP256", "-DDOOMGENERIC_RESX=320", "-DDOOMGENERIC_RESY=200", "-DNORMALUNIX", "-DLINUX", "-D_DEFAULT_SOURCE",
           "-DFEATURE_SOUND", "-DDG_music_module=music_opl_module",
           "-DSDL_SwapBE16=__builtin_bswap16", "-DSDL_SwapBE32=__builtin_bswap32"]

# The 1993 limits end the game with an error, or corrupt memory, on larger levels such as Freedoom's.
LIMITS = [
    ("r_plane.c", "MAXVISPLANES", "1024"), ("r_plane.c", "MAXOPENINGS", "(SCREENWIDTH*512)"),
    ("r_defs.h", "MAXDRAWSEGS", "2048"), ("r_things.h", "MAXVISSPRITES", "1024"), ("r_bsp.c", "MAXSEGS", "(SCREENWIDTH/2+2)"),
    ("p_local.h", "MAXINTERCEPTS_ORIGINAL", "2048"), ("p_local.h", "MAXSPECIALCROSS", "264"),
    ("p_local.h", "MAXSPECIALCROSS_ORIGINAL", "256"), ("p_spec.h", "MAXPLATS", "512"), ("p_spec.h", "MAXCEILINGS", "512"),
    ("i_oplmusic.c", "MAXMIDLENGTH", "(1024*1024)"), ("p_spec.h", "MAXBUTTONS", "128"), ("p_spec.c", "MAXLINEANIMS", "4096"),
]

# strict_align: QNX ends a program that reads 2 or 4 bytes at an address that is not a multiple of that. It must be said
# here: Zig ignores -mno-unaligned-access without a word.
ARM = ["-target", "arm-freestanding-eabi", "-mcpu=generic+v7a+vfp3d16+strict_align", "-mfloat-abi=softfp",
       "-ffreestanding", "-fno-builtin", "-fsigned-char", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
       "-fno-stack-protector", "-fno-sanitize=all", "-D__QNX__", "-isystem", str(SRC / "qnx/include")]
# The engine puts its files' names into messages: without this PC's folders, so that every PC builds the same bytes.
LANGUAGE = ["-ffile-prefix-map=%s=." % ROOT, "-O2", "-fwrapv", "-fno-strict-aliasing", "-g0"]


def run(args, **kw):
    r = subprocess.run([str(a) for a in args], capture_output=True, text=True, **kw)
    if r.returncode:
        sys.exit("failed: %s\n%s%s" % (" ".join(str(a) for a in args[:12]), r.stdout, r.stderr))
    return r.stdout + r.stderr


def fetch(git, url, commit):
    """git checks the content against the commit."""
    if not (git / ".git").exists():
        git.mkdir(parents=True, exist_ok=True)
        run(["git", "init", "-q", git])
    have = subprocess.run(["git", "-C", str(git), "cat-file", "-e", commit + "^{commit}"], capture_output=True)
    if have.returncode:
        run(["git", "-C", git, "fetch", "-q", "--depth", "1", url, commit])
    run(["git", "-C", git, "checkout", "-q", "-f", commit])


def fetch_engine():
    """The pinned engine and its music player, with the limits above raised."""
    git, music, out, stamp = BUILD / "doomgeneric", BUILD / "chocolate-doom", BUILD / "engine", BUILD / "engine.txt"
    want = ENGINE_COMMIT + MUSIC_COMMIT + repr(MUSIC_FILES) + repr(LIMITS)
    if out.exists() and stamp.exists() and stamp.read_text() == want:
        return out, git / "LICENSE"
    fetch(git, ENGINE_URL, ENGINE_COMMIT)
    fetch(music, MUSIC_URL, MUSIC_COMMIT)
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(git / "doomgeneric", out, ignore=shutil.ignore_patterns("doomgeneric_*", "*.o"))
    for f in MUSIC_FILES:
        shutil.copy(music / f, out)
    (out / "SDL_mixer.h").write_text("")       # i_sound.c asks for it, and uses nothing of it
    for name, macro, value in LIMITS:
        text = (out / name).read_text(encoding="latin-1")
        text, n = re.subn(r"(?m)^(#define[ \t]+%s)[ \t]+.*$" % macro, lambda m: m[1] + " " + value, text)
        if n != 1:
            sys.exit("%s: expected one %s, found %d" % (name, macro, n))
        (out / name).write_text(text, encoding="latin-1")
    stamp.write_text(want)
    return out, git / "LICENSE"


def compile_all(jobs):
    """jobs: (source, object, flags). An object newer than its source, every header and this file is kept."""
    headers = [f for d in (SRC, ROOT / "tests", BUILD / "engine") for f in d.rglob("*") if f.suffix in (".h", ".cpp", "") and f.is_file()]
    newest = max(f.stat().st_mtime for f in headers + [Path(__file__), ROOT / "tests/run_tests.py"])

    def one(job):
        source, obj, flags = job
        if obj.exists() and obj.stat().st_mtime > max(newest, source.stat().st_mtime):
            return ""
        obj.parent.mkdir(parents=True, exist_ok=True)
        cxx = source.suffix == ".cpp"
        return run(ZIG + ["c++" if cxx else "cc", "-c", source, "-o", obj] + flags)
    # Half the processors: this must not slow down whatever else the computer is doing.
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        for text in pool.map(one, jobs):
            if text.strip():
                print(text.strip())


def stub_library(name, symbols, data=()):
    """An empty library with the right name and symbols: the linker only needs to know what the car's own one offers."""
    d = BUILD / "stubs"
    d.mkdir(parents=True, exist_ok=True)
    c = d / (name + ".c")
    c.write_text("".join("char %s[4];\n" % s if s in data else "void %s(void) {}\n" % s for s in symbols))
    run(ZIG + ["cc", "-c", c, "-o", d / (name + ".o"), "-fPIC", "-w"] + ARM)
    run(ZIG + ["ld.lld", "-m", "armelf_linux_eabi", "-shared", "--hash-style=sysv", "-soname", name, "-o", d / name, d / (name + ".o")])
    return d / name


def finish_elf(path):
    """QNX 6.5's loader expects the EABI version it was built with, and no softfp/hardfp marker."""
    data = bytearray(path.read_bytes())
    struct.pack_into("<I", data, 36, 0x05000002)
    path.write_bytes(data)


LINK = ["ld.lld", "-m", "armelf_linux_eabi", "--hash-style=sysv", "--no-rosegment", "-z", "norelro", "-z", "nognustack",
        "-z", "max-page-size=4096", "-z", "common-page-size=4096", "--gc-sections", "--no-undefined", "-s"]


def build_car(engine):
    o = BUILD / "arm"
    flags = ARM + LANGUAGE + ["-ffunction-sections", "-fdata-sections"]
    jobs = [(engine / (n + ".c"), o / (n + ".o"), flags + DEFINES + ["-w", "-isystem", str(engine)]) for n in ENGINE]
    jobs += [(SRC / "doom" / (n + ".c"), o / ("our_" + n + ".o"), flags + DEFINES + ["-Wall", "-Wextra", "-Wno-sign-compare",
              "-Wno-unused-parameter", "-isystem", str(engine)]) for n in OURS]
    pic = flags + ["-fPIC", "-fvisibility=hidden"]
    # The compiler must not turn memcpy's own helper into a call to itself.
    jobs += [(SRC / "qnx/rt.c", o / "rt.o", pic), (SRC / "qnx/rt.c", o / "rt_plugin.o", pic + ["-DPLUGIN"]),
             (SRC / "qnx/start.S", o / "start.o", ARM), (SRC / "qnx/note.S", o / "note.o", ARM),
             (SRC / "plugin/doom_plugin.cpp", o / "doom_plugin.o", pic + ["-Wall", "-fno-exceptions", "-std=c++03", "-nostdinc++",
              "-fno-threadsafe-statics", "-fno-use-cxa-atexit"])]
    compile_all(jobs)

    libc_names = [w for line in (SRC / "qnx/libc.txt").read_text().splitlines() if not line.startswith("#") for w in line.split()]
    libc = stub_library("libc.so.3", libc_names, {"_Stderr"})
    program = DIST / "Doom/nbt-doom"
    (program.parent / "menu").mkdir(parents=True, exist_ok=True)
    run(ZIG + LINK + ["-T", SRC / "qnx/program.ld", "--dynamic-linker=/usr/lib/ldqnx.so.2", "-o", program]
        + sorted(j[1] for j in jobs if j[1].name not in ("rt_plugin.o", "doom_plugin.o"))
        # The DSI library that most.c opens needs libsocket already in place.
        + [stub_library("libsocket.so.3", []),
           stub_library("libm.so.2", ["sin", "pow", "log10"]), libc])

    plugin = DIST / "Doom/menu/libDoom.so"
    frameworks = [w for w in plugin_imports(o / "doom_plugin.o", o / "rt_plugin.o") if w not in libc_names]
    app = [w for w in frameworks if "PluginApp" in w]
    std = [w for w in frameworks if w in ("_Znwj", "_ZdlPv", "_ZTVN10__cxxabiv120__si_class_type_infoE")]
    core = [w for w in frameworks if w not in app and w not in std]
    data = {w for w in frameworks if w.startswith(("_ZTI", "_ZTV"))}
    unknown = [w for w in core if not w.startswith(("_ZN3bmw", "_ZNK3bmw"))]
    if unknown:
        sys.exit("the menu page needs symbols nobody offers: %s" % unknown)
    run(ZIG + LINK + ["-T", SRC / "qnx/library.ld", "-shared", "-soname", "libDoom.so", "-o", plugin,
        o / "doom_plugin.o", o / "rt_plugin.o", o / "note.o", stub_library("libAppFramework.A.so", app, data),
        stub_library("libCoreFramework.A.so", core, data), stub_library("libstdc++.so.6", std, data), libc])
    for f in (program, plugin):
        finish_elf(f)
        print("%s: %d KB" % (f.relative_to(ROOT), f.stat().st_size // 1024))


def plugin_imports(*objects):
    from elftools.elf.elffile import ELFFile
    wanted, have = set(), set()
    for path in objects:
        with open(path, "rb") as f:
            for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
                (wanted if s["st_shndx"] == "SHN_UNDEF" else have).add(s.name)
    return sorted(w for w in wanted - have if w)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--test", action="store_true")
    p.add_argument("--wad", type=Path, help="WAD file for the tests")
    a = p.parse_args()
    engine, licence = fetch_engine()
    build_car(engine)
    for n in ("menu/Doom.xml", "menu/Doom.manifest", "doom.conf", "doom.sh"):
        shutil.copy(ROOT / "package" / Path(n).name, DIST / "Doom" / n)
    if a.test:
        sys.path.insert(0, str(ROOT / "tests"))
        import run_tests
        run_tests.main(sys.modules[__name__], engine, a.wad)


if __name__ == "__main__":
    main()
