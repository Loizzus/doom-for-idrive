# Third-party material

DOOM for iDrive is distributed under the GNU General Public License, version 2 (LICENSE), because it contains the Doom engine.

| What | Where | Licence |
|---|---|---|
| [doomgeneric](https://github.com/ozkl/doomgeneric), from id Software's Doom and Chocolate Doom | fetched by build.py, which also raises some fixed limits | GPL-2.0 |
| [Chocolate Doom](https://github.com/chocolate-doom/chocolate-doom) 2.1.0: the music player, with the AdLib synthesiser of [DOSBox](https://www.dosbox.com) | fetched by build.py | GPL-2.0 or later |
| [ID6 Apps](https://github.com/NBTApps/ID6_apps_prerelease) | src/plugin/bmw_list.h, copied; src/doom/most.c, src/doom/display.c and src/plugin/doom_plugin.cpp, parts derived | MIT, below |
| Aileron, the font beside the game, by Sora Sagano, as built into [Pillow](https://python-pillow.github.io) | src/doom/font.h, written by tools/make_font.py | CC0 |
| [Freedoom](https://freedoom.github.io) 0.13.0, the game data | downloaded by tools/nbtdoom.py; in the store's package, with its licence and credits beside it | BSD-3-Clause |

Facts, but no code, were learned from [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto),
[NBTApps](https://www.nbtapps.com), QNX's documentation and [AAIdrive](https://github.com/BimmerGestalt/AAIdrive).
Doom is a trademark of its owner. BMW and iDrive are trademarks of BMW AG. This project is connected with neither.

## ID6 Apps

MIT License

Copyright (c) 2026 ID6 Apps contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
