# DOOM for iDrive

![The game on the car's display, with the controls beside it](docs/game.png)

Doom on the display of a BMW with an NBT Evo head unit, played with the iDrive controller, the pedals and the steering wheel. **Only while parked.**

> It runs in the one BMW it was tried in (NBT Evo with iDrive 6 and a 1280 x 480 display). Other cars are untested. You install it at your own risk.

It comes with [Freedoom](https://freedoom.github.io), a free game for the Doom engine. Your own copy of Doom works too.

## Controls

| Doom | Car |
|---|---|
| Turn left / right | Turn the knob, or the steering wheel |
| Walk forward | Accelerator, about half |
| Run | Accelerator, all the way |
| Walk back | Brake |
| Strafe left / right | Tilt the knob left / right |
| Fire | Push the knob (or tilt it down) |
| Open, use | NAV |
| Strafe while turning | Hold MEDIA |
| Next weapon | Tilt the knob up |
| Map | MAP. While it is open, the knob zooms: right is closer |
| Doom's menu: settings, cheat codes, saving and loading | MENU, and again to close it (OPTION does the same) |
| Save and leave | BACK |

In menus, turn the knob and push it to choose. On a slider, push, turn to change it, and push again. The next start carries on where you left. After dying, push the knob to start the level again.

**Cheat codes.** Press MENU and choose CHEAT CODES while you are playing, turn to a code and push. The list stays open and shows what is
on; press MENU to go on playing. GO TO LEVEL and CHANGE MUSIC open a second list. As in the original, only GO TO LEVEL and SHOW WHOLE MAP work
on the hardest skill, Nightmare.

**The map without pedals.** The knob cannot turn you while it zooms: close the map with MAP to turn.

**Without pedals.** If the car does not report its pedals, or the game was started from the PC, the knob does everything: tilt up and
down to walk, push to fire and open, tilt right for the next weapon, tilt left or BACK to leave.
The game shows the controls that apply before it starts, and beside the picture while you play.

## Before you play

- **Ignition on, engine off.** With the engine running, the accelerator really revs it, and running in Doom means flooring it.
- Leave the car in P. The game only takes the pedals in P, or in N with the parking brake on. It pauses above 3 km/h and
  outside P and N. Reverse gear closes it, to free the display for the camera.
- The steering wheel is heavy without the engine. The knob turns you just as well.
- The game only reads the pedals and steering. It sends nothing to them.
- Watch the battery: the ignition draws a lot of power.

## Install from the NBTApps store

[NBTApps](https://www.nbtapps.com) installs apps on the head unit from an Android phone. Once its catalogue lists **DOOM for iDrive**, choose
it there; as a test version it only shows if you ask the app for pre-releases. iDrive restarts, and **DOOM** is under My Vehicle.
The settings below are then on its page in the NBTApps app, and that is also where you update or remove it.

If you installed Doom by hand before, first remove that copy with its `uninstall` command. The two cannot be on the car together.

To play your own `doom.wad`, `doom2.wad` or `doom1.wad`, put it in `/var/opt/nbtapp/data/com.github.loizzus.doom`.

## Install with your phone, by hand

You need the NBTApps agent on the car and its app on an Android phone, a USB stick (FAT32), and a PC to prepare the stick.

1. On the PC, build it and prepare the stick. `E:` stands for the stick's drive:

       pip install ziglang pyelftools
       python build.py
       python tools/nbtdoom.py usb E:

   This takes the free game Freedoom, or your own with `--wad path/to/doom.wad`.

2. In the NBTApps app, install the **SSH** package on the car. Then open **SSH** in the app's menu, switch on SSH access and open the terminal.

3. Put the stick in the car, ignition on, and type in the terminal:

       sh /fs/usb0/doom/doom.sh install

   If it finds no such file: `sh /mnt/umass*/doom/doom.sh install`

   At the end it tries each part of the program on the car. If one fails, there is a report on the stick, in `doom/report.txt`.

4. Try it. iDrive still knows nothing about it, and the knob does everything. Keep the app open: closing the terminal ends the game.

       sh /var/opt/nbt-doom/doom.sh play

5. If that works, add it to iDrive. **DOOM** then appears under My Vehicle, with the pedals:

       sh /var/opt/nbt-doom/doom.sh menu on
       sh /var/opt/nbt-doom/doom.sh restart

   If iDrive does not come up properly, open the terminal again, use `menu off` in place of `menu on`, and restart.

`sh /var/opt/nbt-doom/doom.sh help` lists the other commands: `check`, `stop`, `log`, `status`, `set` and `uninstall`.

## Install with a laptop

With an ENET cable, and SSH open as in NBT-AAD's
[install guide](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto/blob/main/install.md), which also gives the password:

    python build.py
    python tools/nbtdoom.py install
    python tools/nbtdoom.py play
    python tools/nbtdoom.py menu on
    python tools/nbtdoom.py restart

If the head unit has another address, or you use a proxy: `python tools/nbtdoom.py --host 127.0.0.1 --port 6969 install`.
Each command logs in once. After many logins in a short time the head unit blocks SSH for about ten minutes.

## Settings

Sound volumes, turning speed and picture size are in the game: press MENU, then choose OPTIONS ("mouse sensitivity" is the turning speed). They are
kept for next time. The rest is set in the NBTApps app or, if you installed by hand, with `sh /var/opt/nbt-doom/doom.sh set NAME=VALUE`, or `python tools/nbtdoom.py set NAME=VALUE`:

| Name | Meaning | At first |
|---|---|---|
| TURN_DEGREES | degrees per slow click of the knob, 1 to 45 | 5 |
| INVERT_TURN | 1 turns the other way | 0 |
| SCREEN | `original`, `wide` or `full` | original |
| SOUND | `all`, `effects` (no music) or `off` (the radio plays on) | all |
| SHOW_CONTROLS | 1 shows the controls before every game | 1 |
| ALWAYS_RUN | without pedals: 1 runs, 0 walks | 1 |
| WAD | which game to play, if there are several | the first found |

## Known limits

- One player only.
- While Doom has sound, the radio is silent. It comes back when you leave. If the game ever crashes and it does not, choose the source again.
- iDrive also reacts to NAV, MAP, MEDIA, MENU, OPTION and tilting left. The game takes the display back at once, but iDrive may change its page
  behind it, or for a moment catch a turn of the knob.
- Pedals and steering depend on what the car reports. They work, as does the sound, in the one car this was tried in.

## What is on the car

From the store: the game is in `/var/opt/nbtapp/apps/com.github.loizzus.doom`, and its settings and saved games are in
`/var/opt/nbtapp/data/com.github.loizzus.doom`. By hand: the game, its settings and saved games are in `/var/opt/nbt-doom`.
The menu entry is in `/var/opt/hmi/data/ID5/Plugins/Doom`. Nothing of BMW's is changed. Removing Doom in the NBTApps app, or `uninstall`, deletes them.

## Tests

    pip install unicorn
    python build.py --test --wad freedoom1.wad

This needs Linux or WSL, and takes about a minute.

## The store's package

    python build.py
    python tools/store_package.py
    python nbtpkg.py build dist/store -o dist --key YOUR.key

`nbtpkg.py` is [NBTApps' own tool](https://github.com/tom-pryor/nbtapps/blob/main/headunit/tools/nbtpkg.py). [package/store.json](package/store.json)
says what the package puts where, and [package/end-game.sh](package/end-game.sh) is the only script it runs. It ends a running game before an update or removal.

## Licence

GPL-2.0, see [LICENSE](LICENSE). Credits are in [THIRD-PARTY.md](THIRD-PARTY.md).
Doom is a trademark of its owner, and BMW and iDrive are trademarks of BMW AG. This project is connected with neither.
