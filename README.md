# Baroque — native PC port

An unofficial native Windows port of **Baroque** (PlayStation 2, Sting / Atlus, 2008), translated function by function from the original game code. It is not an emulator: the game runs as a normal Windows program.

**No game data is included.** You need your own copy of Baroque (USA). The game copies what it needs from your disc image the first time it starts.

This is an AI-assisted decompilation, made with Claude Opus 5.5.

![Title screen at 21:9](docs/media/title-21x9.jpg)

### Features

- Widescreen 16:9 and 21:9
- 60 / 120 / 144 / unlimited fps (game logic stays at 30)
- Free mouse camera, rebindable keys, mouse menus
- Button prompts switch between keyboard and controller
- PC Settings in the game, borderless fullscreen

| Mouse camera | Button prompts |
| --- | --- |
| ![Mouse camera](docs/media/mouse-camera.webp) | ![Button prompts](docs/media/keyboard-prompts.webp) |
| **PC Settings** | |
| ![PC Settings](docs/media/pc-settings.webp) | |

### In-game screenshots

| ![Combat](docs/media/attack.webp) | ![Walking](docs/media/walking.webp) |
| --- | --- |
| ![NPC](docs/media/npc-talk.jpg) | ![Hub](docs/media/hub-npc.jpg) |

<details>
<summary>Aspect ratios: 4:3 (original), 16:9, 21:9</summary>

![The same spot at 4:3, 16:9 and 21:9](docs/media/aspect-ratios.jpg)

</details>

## Playing

1. Download the latest zip from [Releases](../../releases) and unzip it into a normal folder (not *Program Files*).
2. Make an `.iso` of your **Baroque (USA)** disc (SLUS-21714) and put it next to `Baroque.exe`.
3. Start `Baroque.exe`. The first start copies the game data out of the image (about 2.5 GB, once). After that you can delete the `.iso`.

No decompiling, no extra tools: unzip, add your disc image, play.

### Voices

- The USA disc gives you the **English** voices.
- For the **Japanese** voices, also put your **Baroque (Japan)** `.iso` (SLPM-66747) next to `Baroque.exe` and start the game again. Then pick *PC Settings → Voices → Japanese*. The text stays English, and the cut-scenes use the Japanese timing so lines aren't cut off.
- Got an undubbed USA image? It works too: it starts with Japanese voices, and a Baroque (Europe) `.iso` adds the English ones.

## What the port adds

All optional, in **PC Settings** (title screen → Option, or in game: item screen → Game Config):

- **Widescreen**: 16:9 and 21:9 (or the original 4:3), with the HUD at the screen edges or in its original place.
- **Frame rate**: 60 / 120 / 144 / unlimited / VSync, with smooth in-between frames. The game itself still runs at its original 30 ticks per second.
- **Free camera**: turn it with the mouse or a controller's right stick (not reversed by default; speed and reverse under *PC Settings*). The original PS2 camera is still there: *PC Settings > Camera > PS2*.
- **Keyboard and mouse**: rebindable keys and mouse buttons, and optional aim assist for mouse attacks.
- **Button prompts follow your input.** Use the keyboard and every on-screen button shows your key. Touch the controller and the original PS2 buttons come back right away, or pick Xbox buttons under *Button Prompts*.
- **Film grain** can be switched off. It is on by default, as in the original.
- **Bloom** can be switched off as well. On by default.
- **CRT filter** (off by default): a simulated picture tube over the whole game. A home TV or a sharp studio monitor; RGB, S-Video or a real Composite signal (colour bleed, rainbow fringes and the moving dot crawl); 480i interlace, brightness-dependent scanlines, halation, convergence and optional curved glass.
- **Crisp HUD**: the HUD and menus are drawn pixel for pixel by default (*HUD Smoothing* brings back the softened look), without the thin seam lines between art pieces.
- **Sharp at any resolution**: the Outer World's distance blur and the film grain are drawn for your screen instead of the PS2's low-resolution buffers, with the same look and no glow bleeding around characters. Always on, nothing to set.
- **Mouse menus**: hover and click in the menus.
- **PC Settings** in four tabs (General, Effects, Camera, Controls): L1 / R1 (Q / E) or a click switches the tab.
- **Window**: windowed or borderless fullscreen (Alt+Enter), pause and mute while the game is in the background.
- **Saves** are files next to the game, not a memory card.

A controller plays like on the PS2 (all buttons as on a DualShock 2, attacks along the character's facing), with the free camera on the right stick. Prefer the original controller camera? Set *PC Settings > Camera* to *Mouse* (free camera with the mouse only) or *PS2*; the original *Camera Setting* under Game Config (up/down and left/right reverse) applies to that camera. The mouse cursor stays hidden while you play with a controller; move the mouse and it is back.

**Throwing items**: pick the item with L1 / R1 (Q / E or the mouse wheel; it shows in the item slot at the bottom right), then hold R2 (G) to aim (move to turn, the arc shows where it lands) and let go to throw. Circle (F) cancels.

## Building from source

Requirements: Windows 10/11, Visual Studio 2022 (C++), CMake 3.20 or newer, and a prebuilt **FFmpeg 7.x shared LGPL** build for Windows (used for the cut-scene movies). raylib 5.5 is downloaded automatically.

```bash
cmake -S native -B build/release -G "Visual Studio 17 2022" -A x64 -DBAROQUE_FFMPEG_ROOT=C:/path/to/ffmpeg-7.1-win64-lgpl-shared
```

```bash
cmake --build build/release --config Release --target Baroque-Native
```

The game is `build/release/Release/Baroque.exe`. Put your USA `.iso` next to it and start it, as above. `tools/package_release.ps1` builds the release zip.

Optional, made from your own extracted data: the window icon (`python tools/make_icon.py`).

### Linux

The port also builds and runs natively on Linux (X11 or XWayland, OpenGL 3.3). Use this instead of running `Baroque.exe` through Wine / Proton: there the window can stay black while the game runs in the background.

Requirements: a C++17 compiler, CMake 3.20 or newer, pkg-config, the system FFmpeg development files (libavcodec, libavutil, libswscale) and the usual raylib / GLFW X11 packages. On Arch-based distributions:

```bash
sudo pacman -S --needed base-devel cmake git pkgconf ffmpeg libx11 libxrandr libxinerama libxcursor libxi mesa
```

On Debian / Ubuntu: `build-essential cmake git pkg-config libavcodec-dev libavutil-dev libswscale-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev`.

```bash
cmake -S native -B build/linux -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux --target Baroque-Native -j"$(nproc)"
```

The game is `build/linux/Baroque-Native`. Copy it into your game folder (next to `assets/`, `disc/` and `widescreen/` of the Windows release) and start it from there. An existing data folder set up by the Windows build is used as it is.

Gamepads: the port takes the first joystick that has a gamepad mapping (on Linux many other devices also report as joysticks). The mappings Steam passes in `SDL_GAMECONTROLLERCONFIG` and an optional `gamecontrollerdb.txt` next to the game are loaded as well; every detected joystick is listed in `baroque.log` (`gamepad:` lines). A Steam Controller works without Steam (kernel driver `hid-steam`) or through Steam Input when the game is started from Steam.

## Repository layout

| Folder | Contents |
| --- | --- |
| `native/` | The port (C++20). `CONVENTIONS.md` and `DESIGN.md` explain how the original code is translated. |
| `native/alchemy/` | Intrinsic Alchemy (IGB) model loader, renderer and Enbaya animation |
| `native/game/` | Game logic: player, enemies, items, dungeon generation, events, menus, HUD |
| `native/audio/`, `native/video/` | Sound system (IOP / SPU model) and PSS movie playback |
| `native/platform/` | Windows host: window, input, first-start setup from your disc image |
| `tools/` | Python tools for the game's file formats, used during development |

## Legal

Baroque is © Sting / Atlus. This is an unofficial fan project, not affiliated with or endorsed by the rights holders. It contains no game assets, text, audio or video. Everything is read from your own disc image at run time. The code is a re-implementation written from analysis of the original program. Please buy and dump your own copy.

Third-party components: raylib (zlib license) and FFmpeg (LGPL, dynamically linked). See `tools/package/THIRD_PARTY_NOTICES.txt`.
