# Ultim@te Race Pro for modern PCs

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

An unofficial port of **Ultim@te Race Pro** (Kalisto Entertainment / MicroProse, 1998) to 64-bit Windows and Linux. The original Windows 98 program was translated to C by static recompilation, so it runs without an emulator or a virtual machine.

**You need your own copy of the game.** There are no game files here: the tracks, cars, sounds and music come from your CD.

## How to play

1. Download the file for your system from [Releases](../../releases).
   - **Windows 10 or 11 (64-bit):** unzip `...-Windows-x64.zip` and start `Ultimate Race Pro.exe`.
   - **Linux (x86-64):** make `...-Linux-x64.AppImage` executable and start it, or unpack the `.tar.gz` and start `AppRun`.
2. The first time, the game asks for your CD. Choose one of these:
   - a disc image: `.cue` with its `.bin` files, or `.iso`;
   - a `.zip` with the disc image or the CD files inside;
   - the CD itself, or a folder with its files.
3. Press Continue. Then the game code is built from your copy, on your PC: a few minutes, only the first time (and after an update). From then on the CD isn't needed.

**Why it builds on your PC:** the downloads don't contain any of the game's code, translated or not. The port translates the executable of your CD to C and compiles it with the [Zig](https://ziglang.org) C compiler that comes with it (in the `prepara` folder), into the game's folder of data.

**Which version:** the CD release whose `Ultim@te Race Pro.exe` is dated 10 March 1998 (SHA-1 `0066faa7d4dd1ec4b1d4b3cfb575b7e6565e5678`). The port checks it and tells you if yours is different.

**Music:** it's an audio track on the CD, so an `.iso` doesn't have it. Use the `.cue`, or the real CD on Linux. You can also add a folder of numbered WAV files (`02.wav`) later, from the import page.

With [RecompLauncher](https://recomplauncher.com) you only pick your copy of the game and press Play.

## Screenshots

![City](images/city.png)

| | | |
|---|---|---|
| ![Main menu](images/menu.png) | ![Canyon](images/canyon.png) | ![Night](images/night.png) |

## What's new compared to 1998

- Widescreen and ultrawide, full screen, high frame rates with the same car physics at any speed
- Antialiasing, anisotropic filtering, and draw distance up to the fog
- New menus for keyboard, mouse and gamepad (the original ones are still there, in Settings)
- Championship with four cups, track progress
- Graphics options and the best line on the road can be changed during a race too
- Opponents that no longer get stuck at road dividers and toll gates (the 1998 driving is still there, in Settings, Game)
- Separate volumes for music and effects
- Smoother steering with a gamepad stick: "Steering response" and "Steering speed" in Settings, Controls
- Keyboard, gamepad and steering wheel together, with every control remappable (wheels: calibrate them in Settings, Controls, Customize Controls, Wheel; no force feedback)

## Controls

| | Keyboard | Gamepad |
|---|---|---|
| Accelerate / brake | Up / Down | RT / LT |
| Steer | Left, Right | Left stick or D-pad |
| Handbrake | Ctrl | X |
| Gear up / down | Q / W | B / A |
| View | Enter | Y |
| Radar, headlights | R, L | RB, LB |
| Pause | P | Start |

On a gamepad, A or Start skips the films; when a race is over, A goes on, X restarts the race and Y saves the replay.

**Tab** opens the settings at any time, **Alt+Enter** switches to full screen. Change the controls in Settings, Controls, Customize Controls.

## Where things are

| | Windows | Linux |
|---|---|---|
| Game files, saves, settings, log | `%APPDATA%\ultimate-race-pro` | `~/.local/share/ultimate-race-pro` |

Start the program with `--dati FOLDER` to keep everything in another folder. RecompLauncher keeps it inside the game's own folder.

## What it needs

- A graphics card with OpenGL 3.0
- Windows 10 version 1903 or newer, or Linux with glibc 2.34 or newer (Ubuntu 22.04, Mint 21, Debian 12, Steam Deck)
- About 600 MB of disk space (the game files, the built game code and the compiler's cache)

## Building it yourself

All the port's code is here. The game's isn't: it's translated from your own copy when you build.

- `port/`: the port itself. The game functions rewritten by hand (physics, menus, championship, controls, drawing), the build scripts and the browser page.
- [`retro-tools/cpu/x86/`](retro-tools/cpu/x86/): the static recompiler, from x86 machine code to C, and the tool that checks each translated function against the original in an emulator.
- [`retro-tools/sistemi/windows/`](retro-tools/sistemi/windows/): the compatibility layer that stands in for Windows 98, DirectX and 3dfx Glide, on SDL 2 and OpenGL.
- `pubblico/`: the files that go into the downloads.

Each tool has a README in English. Names, comments and script messages in the code are still in Italian. Some mention `note/`, the working notes, which aren't in this repository.

**Run it on Linux** (Ubuntu, Debian or Mint):

1. Install the tools:
   ```sh
   sudo apt install git gcc python3-venv libsdl2-dev libgl-dev
   git clone https://github.com/Linobob/ultimate-race-pro-port
   cd ultimate-race-pro-port
   python3 -m venv .venv && . .venv/bin/activate && pip install capstone
   ```
2. Copy all the files of your CD into `gioco/cd/estratto/`, so that you have `gioco/cd/estratto/ULTIM@TE RACE PRO/Ultim@te Race Pro.exe`.
3. Build and play:
   ```sh
   sh port/costruisci.sh
   sh port/gioca.sh
   ```

**Make the downloads:** `port/appimage.sh --codice-separato` (Linux) and `port/windows.sh --codice-separato` (Windows, cross-compiled from Linux with mingw-w64), or `port/release.sh` for both. They also need `pip install pyinstaller ziglang`, ImageMagick with SVG support, curl and what `retro-tools/sistemi/windows/sdl2_statica.sh` lists. One part of the Windows download, `prepara.exe`, has to be made on Windows:

```sh
pip install pyinstaller capstone
python retro-tools/sistemi/windows/cartella_prepara.py --congela -o prepara-windows
```

Then copy `prepara-windows/prepara` to `lavoro/prepara-windows/prepara` on the Linux machine.

The code here is the code of the latest release; its number is in `pubblico/VERSIONE`.

## Not there yet

- Multiplayer
- Reading the music from a real CD on Windows (use a `.cue` image)

## Reporting a problem

Open an issue with your system, what you were doing, and `registro.txt` from the folder above (or `game.log` from the game's Logs folder in RecompLauncher). Please don't attach game files.

## Credits and rights

Port by Linobob. Its code is under the [MIT license](LICENSE), and so are the retro-tools it's built with (also by Linobob). It uses SDL 2, Zig and Capstone; all notices are in [THIRD-PARTY.txt](THIRD-PARTY.txt), which is inside each download too.

This is a fan project, not affiliated with or endorsed by the owners of the game. Ultim@te Race Pro, its code, art and names belong to their owners; the MIT license covers only the port.
