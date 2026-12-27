# sistemi/windows: old 32-bit Windows games

*[Italiano](README.it.md)*

**Status:** reading and surveying executables is ready. `winfinto`, a stand-in for Windows ("finto" means fake), is still
growing with the port it was made for: with SDL2 and Glide on OpenGL it runs Ultim@te Race Pro (Kalisto, 1998) in a window,
from the opening movie to the 3D race, with mouse, keyboard, gamepad or joystick, sound and CD music. These tools have been
tested on that game only.

Names, options and log messages are in Italian; this page explains each one.

| Tool | What it does |
|---|---|
| `pe.py` | Reads 32-bit PE executables (EXE and DLL): sections with permissions, imported functions, strings with their address. Also a library. |
| `ricognizione_pe.py` ("PE survey"; needs objdump) | Surveys a program without running it: how much code there is, which Windows functions it uses, self-modifying code, libraries loaded on demand, DirectX methods. |
| `interfacce_directx.py` ("DirectX interfaces") | Method tables for DirectDraw, DirectSound, DirectInput and DirectPlay, to put a name on `call [reg+n]`, with the number of arguments of each method. Also a library. |
| `winfinto.py` (`costruisci` needs capstone and gcc) | Stand-in Windows for a program translated to C with `cpu/x86/x86_a_c.py`: generates the imported functions and builds the executable. Also a library. |
| `winfinto.h`, `winfinto.c`, `winfinto_base.c`, `winfinto_finestre.c`, `winfinto_directx.c`, `winfinto_cd.c` | The stand-in Windows itself, in C. |
| `winfinto_sdl.c` (needs SDL2, OpenGL) | Real screen, keyboard, mouse, gamepads, joysticks and sound: `costruisci --sdl`. |
| `winfinto_glide.c` (needs SDL2, OpenGL) | Glide 2 (3dfx Voodoo cards) on OpenGL: `costruisci --glide`. |
| `win32_argomenti.txt`, `glide2x_argomenti.txt` ("arguments") | How many bytes of arguments each function removes from the stack: 5,994 for Windows, 131 for Glide 2. |

`pe.py`, `interfacce_directx.py` and `winfinto.py` (except its `costruisci` command) use only Python 3's standard library.
`ricognizione_pe.py` needs `objdump` to disassemble (the **binutils** package: `sudo apt install binutils`), or a disassembly
made earlier (`--dis`). Game files are not part of the repository.

## What it's for

When a game's source code no longer exists, a few answers help to decide how to bring it to modern systems (a wrapper, the same
code with graphics and sound replaced, static recompilation, decompilation, a new engine). How much code is there? How many
Windows functions have to be replaced? Are there parts that an automatic translation can't handle? `ricognizione_pe.py`
answers in one pass, by reading the file.

## pe.py

```
python3 pe.py info GAME.EXE
python3 pe.py import GAME.EXE [--dll DDRAW]
python3 pe.py stringhe GAME.EXE [--cerca "glide|\.tga"] [--minimo 5]
```

- `info`: processor, build date, base, sections with their size in memory and in the file and their permissions (`L` readable, `S`
  writable, `E` executable), and the number of functions imported from each library. A writable code section is pointed out: it's
  the first hint of self-modifying code.
- `import`: every imported function with the address of its slot (the one that shows up in a disassembly as
  `call DWORD PTR ds:0x...`). Functions imported by number appear as `#12`.
- `stringhe` (strings): ASCII strings with their virtual address, the one the code uses to refer to them. `--cerca` (search) is a
  regular expression that ignores case; `--minimo` is the minimum length.

It reads only 32-bit PE files; with a DOS, 16-bit or 64-bit executable it stops with a message.

As a library:
```python
from pe import PE
p = PE.apri('GAME.EXE')
for s in p.sezioni: print(s.nome, hex(s.indirizzo), s.dimensione)   # sections: name, address, size
p.importate            # {0x8ef424: ('KERNEL32.dll', 'GetProcAddress'), ...}
p.posizione(0x533014)  # from virtual address to position in the file
p.stringa_a(0x533014)  # 'GLIDE2X.DLL'
```

## ricognizione_pe.py

```
python3 ricognizione_pe.py GAME.EXE [--salva-dis game.txt]
python3 ricognizione_pe.py GAME.EXE --dis game.txt --interfacce
python3 ricognizione_pe.py GAME.EXE --dis game.txt \
    --interfaccia "ds:0x590618=IDirectSound" --interfaccia "[esi+0x14]=IDirectDrawSurface" \
    --escludi 0x471000-0x475700 --json survey.json
```

Options:
- `--salva-dis FILE` keeps the disassembly (a large text file: tens of MB for 1 MB of code), and `--dis FILE` uses it again without
  redoing it. The equivalent command is `objdump -d -M intel --no-show-raw-insn GAME.EXE > game.txt`.
- `--interfacce` (interfaces) adds the list of calls to methods of objects.
- `--interfaccia SOURCE=NAME` (repeatable) declares the type of the object kept in a variable, so its methods get their names. To
  see the available names: `python3 interfacce_directx.py`.
- `--escludi START-END` (exclude; repeatable, hexadecimal) ignores an area of code in the list of interfaces.
- `--json FILE` writes the same results as JSON.

What it prints, in order:

1. **Header and sections**, like `pe.py info`.
2. **Code**: the number of instructions and functions (those reached by a direct `call`; functions called only through a pointer
   aren't counted), then how many instructions are x87 floating point, MMX, privileged or not decoded (data in the middle of the
   code), how many `pushad/popad` there are (typical of hand-written assembly), and how many indirect calls and jump tables.
3. **Windows functions used**: for each library, how many functions, and how many times the code refers to them.
4. **Self-modifying code**: the instructions that write to a fixed address inside the code. If the target falls *in the middle* of
   an instruction, the program is rewriting an operand; these are grouped by area. If it falls at the start, they are just
   variables kept in the code section.
5. **Loaded on demand**: libraries named in the code but missing from the imports (`LoadLibrary`), and the names passed to
   `GetProcAddress`. The list of names may contain a few strangers, because it takes every string that looks like a name and is
   pushed on the stack in functions that use `GetProcAddress`.
6. **Calls to methods of objects** (with `--interfacce`): for each variable, the offsets used and how many times.

### Naming DirectX methods

DirectX objects are used like this: `mov eax,[variable]` / `mov ecx,[eax]` / `call [ecx+0x64]`. The tool groups these calls by
variable but doesn't know the type of the object. You work it out from the offsets (for example, `+0x64` and `+0x80` together are
almost always `Lock` and `Unlock` on a DirectDraw surface) and from the area of code, then declare it with `--interfaccia`.

Limits:
- the source is the text of the operand (`ds:0x590618`, `[esi+0x14]`): two functions may use `[esi+0x14]` for different objects, so
  types given to registers have to be checked case by case;
- calls where you can't see where the object comes from (parameters, results of other functions) end up under `?`;
- the game's own C++ classes look the same and appear together with the DirectX objects;
- counts are on the low side: only calls in the form above are seen.

## winfinto: getting the translated code to start

Once a program's code is translated to C ([`cpu/x86/`](../../cpu/x86/)), it still needs a Windows. `winfinto` is a stand-in
Windows made to **see what the program asks for**. Every Windows function that the program calls is logged (name, arguments, result,
address the call comes from) and passed to a version we wrote, if there is one; otherwise it answers 0 and the log marks it `FINTA`
(fake). You start the program, read where it stops, write the missing function, and start again. It isn't an emulator: the program's
code is compiled C and runs at the speed of a normal program.

```
python3 winfinto.py costruisci GAME.EXE [mine1.c mine2.c] -o lavoro [--sdl | --glide] [--ingressi addresses.txt] [--libreria NAME]
lavoro/avvio --cartella GAME_FOLDER --registro log.txt GAME.EXE
```

`costruisci` (build) does everything: it translates the program (entry point, directly called functions, functions probably reached
through pointers, plus those in `--ingressi`), generates the file of the imports, and compiles and links with the `winfinto*.c`
files and the project's own C files. `lavoro/` ("work") then holds `tradotto.c` (translated), `importate.c` (imports),
`non_tradotte.txt` (functions that are called but that the translator can't do) and the executable `avvio` ("start"). The
translation is redone only if the executable, the entry points or the translator change, so adding a Windows function takes a few
seconds.

| Command | What it does |
|---|---|
| `elenco GAME.EXE [--sorgenti mine.c ...]` (list) | the imported functions, with the number of arguments and the file that implements them (`-` if none) |
| `genera GAME.EXE -o importate.c [--libreria NAME]` (generate) | only the C file of the imports |
| `costruisci GAME.EXE -o FOLDER [file.c ...]` (build) | everything, up to the executable `avvio`. `--sdl` for real screen and sound, `--glide` for 3dfx on OpenGL, `--senza-puntatori` (without pointers), `--ottimizza=-O2` (optimize), `--controlla-registri` for diagnosis (see below). `--gl1` for OpenGL 1.x without shaders (see "OpenGL 1.x without shaders"). `--sdl-statica SDL2_CONFIG` links a static SDL2 inside; `--locali` (local registers; with `--effetti-x87 FILE`) translates with registers and x87 stack in local variables, 2 to 3 times faster: see "Local registers" in `cpu/x86` (not with `--controlla-registri` or `--codice-separato`); `--windows` builds `avvio.exe` for 64-bit Windows (with `--risorse FILE.rc` for the icon). See "Distributing the program" |
| `tabella DEF_FOLDER` (table) | rebuilds `win32_argomenti.txt` from the `.def` files of mingw-w64 (`mingw-w64-crt/lib32`) |

Options of `avvio`:

| Option | Meaning |
|---|---|
| `--cartella DIR` (folder) | the game's folder, which the program sees as `C:\GIOCO` (by default, the executable's folder) |
| `--scritture DIR` (writes) | where the files that the program creates or changes go, together with its registry (`registro_windows.txt`); it's also searched first when reading. The game's folder is never touched. Without this option the program can't write, and its settings are lost on exit |
| `--cd DIR[=NAME]` | connects `DIR` as CD drive `D:`, with that volume name |
| `--fotogrammi DIR` (frames) | saves in `DIR` the images that the program sends to the screen (`.ppm` files, only those that differ from the previous one, 300 at most) |
| `--registro FILE` (log) | writes the log of calls to a file instead of the screen |
| `--mostra N` (show) | each function appears in the log at most N times (20; 0 = always): without it, a `GetTickCount` called a million times would fill the log |
| `--limite N`, `--secondi S` (limit, seconds) | stops after N calls to Windows or after S seconds |
| `--finestra WxH` (window) | fixed window size (for example `640x480`), whatever the program's screen is: the picture adapts. `auto` goes back to the program's size. Also as the `finestra` setting |
| `--fps-finti N` (fake fps) | for testing: in 3D the program's clock moves forward by 1/N of a second at every frame (see "Frames per second") |
| `--mhz N` | processor speed that the program sees with `rdtsc` (300, a Pentium II of 1998). Some games measure it at startup to estimate performance or choose the level of detail |
| `--zitto` (quiet) | only the final summary |

A line of the log (`da` means "from"):

```
KERNEL32.dll!CreateFileA("\GIOCO\BIN\DATA.BIN", 0x80000000, 1, 0xe1ff4d0, 3, 0x80, 0) = 0x108   [da 0x4f5dbb]
IDirectDraw2::SetDisplayMode(0x14163230, 0x280, 0x1e0, 0x10, 0, 0) = 0x0   [da 0x4d02b8]   FINTA
```

Arguments that point to text are shown as text. A `^` in front of a line means that the indented lines above it happened inside
that call (messages to the window, callbacks into the program). At the end there is a summary of how many times each function was
called, fake ones first. When the program stops badly (invalid memory, untranslated function, time out) the message gives the last
call to Windows, the registers and **the stack of the program's functions**, with their original addresses: the translated functions
are C functions named `f_address`, so our process's stack is the program's stack.

**Dirty registers.** Compiled functions preserve EBX, ESI, EDI and EBP: their callers keep values there the whole time (addresses,
counters). If a hand-written function, or a badly translated one, leaves one changed, the program stops much later and somewhere
else (for example with "call to address 0x85e5, which isn't the program's code"). To find the culprit:

```
python3 winfinto.py costruisci GAME.EXE file.c ... -o lavoro --controlla-registri
```

After every call to one of the program's functions the four registers are compared with their earlier values, and each new case goes
into the log once ("function 0x401020, returning to 0x40100b, changed ESI"):

```
REGISTRI: la funzione 0x401020 (ritorno a 0x40100b) ha cambiato ESI: EBX 0->0 ESI 7->9 EDI 0->0 EBP 0->0
```

The program runs a bit slower, and the translation is redone (both when adding and when removing the option). Some cases are
intentional: C libraries of the time have pieces of functions whose caller puts things right (in Ultim@te Race Pro, `fmod` goes
through 0x4fa8f7, which changes EBX). A project can write its own `x86_registri_cambiati()` to skip them.

**The guard.** Other times the registers come back right and what gets ruined is a place in memory, for example where a function saved
ESI on the stack. Whoever takes it back finds a wrong value, and no `REGISTRI:` line says who did it. With the same option, one of the
project's functions can put that place under guard:

```c
x86_guardia = address; x86_guardia_valore = M32(address);   /* 0 in x86_guardia = no guard */
```

Before and after every call (calls to Windows too) the four bytes are compared, and the log names the innermost function in which they
changed, with the words around them ("0x402000 was 2040 and is now 9, inside function 0x401020"):

```
GUARDIA: 0x402000 valeva 2040 e ora vale 9, dentro la funzione 0x401020 (ritorno a 0x401005), ESP ...; intorno: ...
```

"prima di chiamare" (before calling) instead of "dentro" (inside) means that it changed in the body of the function that contains that
return address, between one call and the next. Without `--controlla-registri` the two variables exist but nobody looks at them. A
project can write its own `x86_guardia_cambiata()`.

### Writing a Windows function

In any of the project's C files, passed to `costruisci`:

```c
#include "winfinto.h"

WIN(ADVAPI32, RegOpenKeyExA)          /* a[0] is the first argument, the result goes in EAX */
{
    win_log("registry key: %s", S(a[1]));
    return 2;                         /* "not found" */
}
WIN(IDirectDraw2, WaitForVerticalBlank) { return 0; }    /* method of an object: a[0] is the object */
WIN(GLIDE2X, grBufferSwap)            { return 0; }      /* library loaded on demand */
void f_4d4780(void) { EAX = 1; ESP += 4; }               /* a function of the game, written by hand */

void f_4a0810_originale(void);                           /* a translated function, retouched: */
void f_4a0810(void)                                      /* it gets every call, even those */
{                                                        /* inside the translated code */
    M32(ESP + 4) = 343;                                  /* change the first argument on the stack */
    f_4a0810_originale();                                /* the translated version (it removes the return address) */
}
```

`costruisci` finds the `f_XXXXXX` functions in the project's files by itself. Those that the translator can handle become
`f_XXXXXX_originale`, and `f_XXXXXX` a weak alias of them that the project's version replaces (the translation is redone when the list
changes).

`winfinto` removes the arguments from the stack, following the `*_argomenti.txt` tables (for functions) and `interfacce_directx.py`
(for methods). `P(a)` and `S(a)` turn one of the program's addresses into a pointer, `M32(a)` reads and writes. The functions in
`winfinto*.c` are weak: writing one with `WIN` in the project replaces ours. Other things that are often useful, all in `winfinto.h`:
`win_chiama_guest()` calls one of the program's functions (callbacks), `win_alloca()` allocates memory the program can see,
`win_registra()` adds by hand a function that `GetProcAddress` can return, `win_crea_oggetto()` creates an object with the methods of a
DirectX interface, and `win_progetto_inizio()` is called before the program starts.

### What is already there

| File | Contents |
|---|---|
| `winfinto.c` | loading the PE at its original address, import slots with fake addresses, stack and thread block (`FS`), log, dynamic memory below 4 GB, file paths that ignore case, handles, fake objects, fake processor (`rdtsc`, `cpuid`: a 300 MHz Pentium II) |
| `winfinto_base.c` | what the Visual C++ runtime needs to reach `WinMain` (version, command line, environment, code pages, heap), time, files, file search, mapped files, drives and volumes, libraries on demand, a registry kept in a text file; WINMM joysticks (`joyGetPosEx`, `joyGetDevCapsA`, `joyGetPos`) |
| `winfinto_finestre.c` (windows) | windows without a screen: class, creation with the initial messages, message queue, timers (`SetTimer`); keyboard and mouse state (still, if nobody updates it); `MessageBoxA` writes the message to the log and answers OK |
| `winfinto_directx.c` | `DirectDrawCreate`, `DirectSoundCreate`, `DirectInputCreateA`; a fake video card (8 and 16-bit modes, 8 MB); surfaces in memory with `Lock`, `Blt`, `BltFast`, `Flip`, color key; DirectInput keyboard and joystick (`EnumDevices`, the program's own data format, axis range and dead zone); sound buffers with volume, pan and frequency, and the mixer that plays them. At the last `Release` a surface's pixels and a sound's data are freed (otherwise a game that reloads its menu pictures at every race fills the memory in a few races), while the object stays, empty: `Lock` answers that it's lost. No DirectPlay and no Direct3D |
| `winfinto_impostazioni.c` (settings) | settings in a text file (`--impostazioni`), menu items of the layer and of the project |
| `winfinto_menu.c` | optional (`--sdl`): the settings menu, pages and screens |
| `winfinto_cd.c` | CD music (`mciSendStringA` with `cdaudio`), played from WAV files or from a BIN/CUE image (`--cd-audio`) |
| `winfinto_sdl.c` | optional (`--sdl`): the real window, with OpenGL, which can be resized and keeps the right proportions. It shows the primary surface (16-bit), turns keyboard and mouse into messages and state, reads gamepads and joysticks, and plays the mixer at 44,100 Hz. Alt+Enter: full screen. Closing the window sends `WM_CLOSE`; the second time, the program exits anyway |

The program sees a Windows 98 with the game in `C:\GIOCO`, Italian language, and 64 MB of memory.

### Glide on OpenGL

With `costruisci --glide` (which includes `--sdl`; it also needs `libgl-dev`) the functions of `GLIDE2X.DLL` really draw, with OpenGL
2.1, in the same window as the menus. The GLIDE2X library is added by itself to those loaded on demand. How it works:

- **Vertices.** Glide gets screen coordinates and 1/w. They are passed to OpenGL multiplied by w, so textures and fog stay correct in
  perspective. A vertex is 60 bytes (Glide 2.x, two texture units); set `win_glide_tmu = 3` for programs built with an older SDK. The
  value 786432 that some games add to x and y to round them is removed.
- **Depth.** In w mode (`grDepthBufferMode(2)`) depth is 1 − 1/w, growing with distance; in z mode it's the 1/z value as it is. The
  comparison functions are the game's own.
- **Colors.** `grColorCombine` and `grAlphaCombine` are done by a shader with the card's formulas (function, factor, local, other,
  invert); `guColorCombineFunction` and `guAlphaSource` build on them, as in the real Glide. The alpha test, the color key and table fog
  (64 values as a function of w, with `guFogGenerateExp`) are in the same shader.
- **Textures.** The card's memory is simulated (4 MB): `grTexDownloadMipMap` copies the bytes there, and `grTexSource` converts them to
  an OpenGL texture the first time and then reuses it. Formats: 332, 8332, 565, 1555, 4444, alpha, intensity, alpha-intensity.
- **Direct writes** (`grLfbLock`, for loading screens): a buffer filled with a marker value; at unlock, the pixels that were written are
  drawn over the image.
- **Triangles in batches.** Glide gets polygons one at a time, and drawing them one at a time cost one OpenGL call each (2,400 per frame
  in Ultim@te Race Pro, with 7 cars in view). Here they are collected and drawn together, in the same order, until something changes
  for OpenGL: about 20 draws per frame in that game. To get there, state set again to the same value doesn't count; the two blend modes
  that the game alternates at every polygon, opaque and "alpha, 1 − alpha", become one (for opaque polygons the shader sets alpha to 1);
  and up to 15 textures stay bound together, on units 1-15, with each vertex saying which one it uses. Mipmaps and anisotropic filtering
  remain those of each texture. Every 5 seconds the log says "in media N triangoli e M disegni per immagine" (on average N triangles and
  M draws per frame). For comparison, `WINFINTO_LOTTI=0` ("batches") in the environment goes back to one draw per polygon.
- **Diagnosing a frame (F11).** When a defect shows up only on a player's computer (some text or a model disappears), **F11** in 3D writes
  the next frame to the log: one "Glide F11" line for each group of polygons with the same state and texture, in the order the program
  sends them. It says how many there are (and how many are culled), where they are on the screen (x, y), how far (w), with what alpha, and
  the state (color and alpha combine, blending, alpha test, depth, fog, key, constant). That shows whether the program sent the missing
  piece, and how. While the 3D window is open, F11 doesn't reach the program.
- **Texture memory, in the log.** The program sees 4 MB, like the cards of the time. When it loads new textures the log says every 5
  seconds "N texture caricate in M immagini, fino a 0x..." (N textures loaded in M frames, up to 0x...). Many at every frame means that the
  memory isn't enough and it keeps reloading them. `WINFINTO_TEXTURE_MB=1` (2, 3) in the environment gives it less, for testing.

Not there yet: two texture units at once (the first one is used), palettes, the game's own mipmap levels (the largest is used; with
`--mipmap` OpenGL makes the others), reading back the screen. Glide functions that aren't written stay fake and appear in the log. With
`--fotogrammi` one 3D frame per second is saved.

### OpenGL 1.x without shaders (`--gl1`)

With `costruisci --glide --gl1` the graphics layers use fixed-function OpenGL 1.x only: no shaders, no offscreen
images. It is for drivers that have nothing else, like the one of [Pinedra GPU](https://github.com/catallo/pinedra-gpu)
on the MiSTer (a 3D card in the FPGA, with the program on the board's ARM). It compiles with `-DWINFINTO_GL1`; the part
of Glide that changes is in `winfinto_glide_gl1.h`. Not with `--web` or `--windows`.

What changes from the shader version:

- **Colour combine.** The Voodoo's formulas become a texture environment (`GL_MODULATE`, `GL_REPLACE` or
  `GL_COMBINE`); the terms without a texture are computed per vertex. "Local", "constant" and "factor x other" are
  covered, that is texture x colour and the like. The rest is approximated by texture x colour, and the log says so
  ("non previsto senza shader"). No chroma key, no inverted `grTexCombine`.
- **Table fog.** It goes as a per-vertex fog coordinate (OpenGL 1.4), interpolated on the table.
- **Gamma (`--gamma`).** There is no final pass: it is applied to textures when they are loaded and to the colours of
  vertices, fog and background. For texture x colour the result is the same, in blending it is approximate.
- **One texture at a time, so polygons are reordered.** Every texture change is a draw, and games of the time sent
  polygons one by one in scene order: thousands of draws a frame. Here triangles are kept aside: opaque ones with
  depth in a "bucket" per texture (their order doesn't matter), the others in a row. At the end of the frame the
  buckets go out first, then the row. On Ultim@te Race Pro draws go from 1,000 to 200 a frame. Polygons without a
  depth test (sky, dashboard) are a border. `WINFINTO_GL1_ORDINE=0` keeps the program's order, for comparison.
- **No** antialiasing of ours (if any, it is the driver's), no "sharp" filter for 2D, no mipmaps.

With the extension `GL_PND_window_vertices` (Pinedra) vertices go as Glide gives them: x and y in pixels, depth and
1/w, no matrices. There fog is computed from the distance, which is Glide's w: if the program's table is an
exponential (`guFogGenerateExp`), `GL_EXP` with that density is used and draws stay on the driver's fast path. The
log says which of the two. `WINFINTO_GL1_FINESTRA=0` does without the extension.

**Knowing what a program uses.** With `WINFINTO_GLIDE_STATI=1` (also without `--gl1`) the log lists every state
combination the program draws with, one line the first time ("Glide stato N: colore fn 3 fat 1..."). So you see at
once whether a game stays within the covered cases.

Tested on a PC with Mesa (same picture as the shader version) and, without a MiSTer, with the sources of Pinedra's
driver and its emulated device: zero unsupported calls, and the captured frames (movie, menu, loading, race) drawn
by Pinedra's model are right. The Ultim@te Race Pro project has the script to do it again.

### Real screen and sound

With `costruisci --sdl` (needs SDL2 and OpenGL: `sudo apt install libsdl2-dev libgl-dev`) the program runs in a window. The layers meet
at a few weak hooks, which a project can also rewrite (for another library, for example): `win_strato_inizio()` before the program
starts, `win_schermo_mostra()` whenever there is an image to show, `win_eventi()`, called often to collect keyboard and mouse, and
`win_mescola_suono()`, to call from the audio thread. To test without a screen or a sound card:
`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`. To record the sound to a file: `SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=sound.raw`.

### Settings and the start menu

`--impostazioni FILE` reads the settings from a text file, one `key = value` per line. Keys that are also options (`formato`,
`schermo-intero`, `sincronia`, `fps-max`, `mostra-fps`, `cd-volume`, `suono-volume`, `cd-audio`, `niente-pad`, `pad-zona-morta`, `pad-acceleratore`,
`mhz`) work like the option. The others belong to the project, which reads them with `win_impostazione("key")`. The command line wins,
then the file, then the default value.

With `--menu` (and `--sdl`) a menu opens in the same window before the program starts: one row per item, its value to scroll through, an
explanation, and the Play and Quit buttons. It works with the keyboard (arrows, Enter, Esc), the mouse (a click on the right half of the
value = next value; on the left half, from the "<" to midway towards the ">", or a right click = previous value; in the browser the
same with a tap on the value) and a gamepad (D-pad, A, B, Start). Every change applies at once (shape, full screen...); Play writes the
settings to the file. The text uses the bitmap font in `font/` (DejaVu Sans Bold 11), which `costruisci` turns into C.

The project adds its own items and changes the defaults in `win_progetto_impostazioni()`:

```c
void win_progetto_impostazioni(void)
{
    win_menu_titolo = "My game";
    win_voce_predefinita("formato", "auto");             /* default value of an item */
    win_aggiungi_voce("detail", "Detail", "full|original", "always full|as in 1998", "full",
                      "Explanation shown under the items.");   /* key, label, values, their names, default, help */
}
```

**Grouped menu, with a theme.** With `win_menu_tema` (colors of the background, bars, panel and text: see `win_tema` in `winfinto.h`) the
menu, at the start and during the game, shows a bar for each group on the left and the items of the chosen group on the right. The
layer's items already have their group (Display, Graphics, Sound, Controls); the project's go in "Game", or where
`win_voce_gruppo(key, group)` says. Without a theme the menu stays a plain list. The theme can also carry a picture **background** and a
picture **font** (`sfondo`, `carattere`: RGBA in memory, for example read from the program's data once it's there; until then the menu uses
its own gradient and font) and a title of its own (`scritta_titolo`). The picture font is enlarged a whole number of times, and the text
colors multiply it (white = as it is). Up and down move through groups, items and buttons; right, Enter or A on a group go into its items;
Esc or B go back from the items to the groups, and from the groups they leave the menu. The focus starts on the first group. In the
browser, groups, colors and background go to the page (`menu.js`), which moves between groups and items in the same way (groups on the
left, items on the right; one above the other on a narrow screen). The picture font doesn't: the page uses its own text.

**Actions.** `win_aggiungi_azione(group, label, help, function)` puts a row at the end of a group that isn't a value but opens something of
the project's (a screen of its own, such as the game's controls). It shows only in the in-game menu, because earlier the program isn't
there yet. When the row is chosen (Enter, right, A, a click or a tap) the menu closes and returns 100 + the number of the action,
`win_menu_gioco` runs `function` and reopens the menu on the same row. That way there are no menus inside menus, and in the browser no call
that suspends halfway. Inside `function`, `win_schermata_mostra` works even if the menu was opened during a race (the game is already
stopped, and isn't stopped again). If the menu was opened in the middle of one of the program's calls to Windows, `function` has to leave
the registers as they were.

**From the program's menus.** `win_menu_impostazioni()` opens the same menu (with the actions) from one of the program's own screens,
outside the game proper. It has a single button, **Back** (or Esc), which returns there, with no "Resume" and "Quit game".
`win_togli_valore(key, value)` removes from an item a choice that the project doesn't need (for example "as the game" from "Screen
shape"). The settings file is read later, so the project changes a value that was removed but is still saved in `win_progetto_inizio`,
with `win_imposta`.

The line at the bottom of the Tab menu ("Paused: ... Some changes apply from the next race.") is `win_menu_pausa`. A project where
everything applies at once changes it in `win_progetto_impostazioni()`.

During a match, the "Quit game" button of the Tab menu can leave just the match: `win_menu_partita()` gives its name ("Quit Race"), or
NULL outside a match, and `win_menu_esci_partita()` ends it once the menu is closed (the same in the browser).

**Mouse and cropping.** With `win_gl_ritaglio` only a part of the 3D image fills the window, and the mouse follows it as it appears on the
screen. If the program already draws its cursor and buttons squeezed into that part (the panoramic mode of Ultim@te Race Pro), use
`win_gl_ritaglio_mouse_intero(1)`: for the mouse, the cropped part of the window then counts as the program's whole image, and the drawn
cursor follows the real one up to the edges.

**The project's own screens.** `win_schermata_mostra()` shows a screen described by the project (`win_schermata` in `winfinto.h`), in the
same style and with the program stopped. It can have bars to choose from (a menu), choices with their values in a panel (‹ value ›, with a
function called at every change), a picture on the right, and buttons at the bottom.

- `righe_tabella` (table rows) reserves space for at least that many rows, so a screen whose table changes length keeps its size.
- The picture's frame always has the same size (4:3), so the screen doesn't move when the picture changes; the picture fits inside, whole,
  in the middle, on black. In very wide windows the frame shrinks to stay above the buttons. Small pictures (up to 128 wide) are enlarged
  with sharp pixels and larger ones smoothly, both in the SDL menu and in the browser's page (where the frame is 240 pixels wide).
- A choice can be text to type instead (`testo`, `testo_max`: letters from the keyboard, Backspace deletes, Enter goes to the next row; you
  can't type with a gamepad).
- A choice can have a padlock (`lucchetto`: 1 open, 2 closed). When it's closed, left and right don't change the value; Enter, A or a click
  on the padlock call the screen's `conferma` (confirm), which decides. It can also have a bar under the value (`barra`: filled to
  chosen/(n-1)), and then the value stops at the ends instead of wrapping around.
- With `tasto` (key) the screen waits for a key and returns its Windows code, for choosing a game's keys. With `pad` it waits for a gamepad
  element (see "Gamepad elements" below). Only an element seen released and then pressed counts, so the A button that chose the row doesn't
  until it's let go; Esc or the Guide button cancel. The browser does the same with the Gamepad API ("standard" layout).
- Under the choices there can be a table to read (`tabella`: rows with columns separated by tabs; the first one is the header).

Screens work with keyboard, mouse and gamepad, like the menu. They are for remaking a game's menus: the project shows its screens, then
writes the choices into the program's memory and makes it run its own actions. The program's sound isn't paused, so its menu music goes
on. The function returns the bar or button chosen, or -1 if the screen can't be shown (no theme, no SDL, or in the browser without
`Module.webSchermata`). In the browser the screen is HTML (see "Screens in HTML" below).

**No menu at startup.** With `win_menu_iniziale = 0` in `win_progetto_impostazioni()` and `--dati`, the menu no longer opens by itself
before the program (the import page still does, if the data is missing). It opens with Tab, with `win_apri_menu()` or with `--menu` (which
also leads to "Import data").

**During the game** the menu opens with **Tab** (or the gamepad's Guide button), with the "Resume" and "Quit game" buttons. Tab or Start go
back to the game from anywhere; Esc (or B) does from the groups or the buttons (from a group's items it goes back to the groups first).
The program is stopped: the clock it sees (`GetTickCount`, `QueryPerformanceCounter`, `rdtsc`, the CD music) doesn't move (`win_pausa_us`,
`win_orologio_us()`), the sound is paused, and OpenGL's state is saved and put back (even in the middle of a 3D frame). After the menu only
the keys that were already held and still are stay pressed; the others are released. The gamepad works the same way: the program doesn't
see the buttons and D-pad pressed in the menu (A for "Resume", for example) until they are let go.
Alt+Enter, in the game or in the menu, also changes the "Full screen" item (and the settings file), so the window stays as it is when the
menu closes. Items apply at once, as in the start menu; then `win_progetto_impostazioni_cambiate()` (optional) is called so that the
project can apply its own again. A project whose game uses Tab can turn this off with `win_menu_in_gioco = 0`. A project can also open the
menu itself with `win_apri_menu()`, for example from an item in the game's menus: it opens at the next round of events, as with Tab. In
the browser the menu exists if the page can show it in HTML (`Module.webMenu`, see `web/menu.js`); otherwise Tab reaches the program.

**A page of the project's.** `win_pagina(title, subtitle, rows, n_rows, buttons, n_buttons)` shows a full-window page with the program
stopped, like the Tab menu (sound paused, time stopped, OpenGL and keys put back as they were): standings, a choice, a notice. Columns in a
row are separated by `\t` and get aligned; a row that starts with `*` is highlighted, one with `#` is a header. It works with keyboard
(arrows, Enter, Esc), mouse and gamepad. It returns the number of the button chosen (Esc and B choose the last one), or -1 if the page
can't be shown (no SDL window, or in the browser without `Module.webPagina`). An example is the championship of Ultim@te Race Pro
(`port/campionato.c` in its project), which calls it from inside a replaced function of the game.

### Screen shape

`--formato F` (shape) gives the window a different shape from the program's image: `auto` (the screen's own), `16:9`, `21:9`, `16:10`,
`1.6`... The window stays as tall as the image and gets wider; 2D images sit in the middle, with black bars at the sides. For the 3D scene a
project can say, with `win_gl_ritaglio(x, y, w, h)`, which rectangle of the program's image should fill the window (for example the strip of
a "cinemascope" mode in the game). Images made only of direct writes to the screen (loading screens) stay whole.
`win_formato_effettivo()` gives the shape in use, with `auto` already worked out.

### Image quality

| Option | Effect |
|---|---|
| `--antialias N` | antialiasing of the 3D scene with N samples per pixel (2, 4, 8). The scene is drawn to an off-screen image and reduced to the window at every swap, so it doesn't depend on what the window offers |
| `--gamma G` | gamma of the finished 3D image, from 0.5 to 3 (1 = none): `output = input^(1/G)`, so black and white stay where they are and dark tones get lighter. 3dfx cards did this on output with 1.3 unless the program asked for something else (1.7 on the first Voodoos), so without this option a Glide game that never calls `grGammaCorrectionValue` looks darker than in 1998. It applies only to 3D images, after antialiasing. In the menu it's "Gamma (3D)", and the project can change its starting value with `win_voce_predefinita("gamma", "1.3")` |
| `--anisotropico N` | anisotropic filtering of Glide textures (2-16), if the card has it |
| `--mipmap` | mipmaps made by OpenGL for filtered Glide textures (not for those with a color key, which would get halos) |
| `--filtro-2d pixel\|nitido\|morbido` | how 2D images and direct-write screens are enlarged: sharp pixels, "nitido" (crisp: whole pixels, blending only the border between two), or "morbido" (smooth) |

The same items are in the start menu. The menu is in English; keys and values in the file are those of the options.

### Frames per second

The program runs as fast as it can: the layer doesn't wait for the screen's vertical sync. To see and change the speed (for 3D images):

| Option | Effect |
|---|---|
| `--mostra-fps` (show fps) | frame counter at the top left |
| `--fps-max N` | at most N frames per second (a precise wait, without keeping the processor busy) |
| `--sincronia` (sync) | waits for vertical sync (it tries the "adaptive" kind first, which doesn't halve the frame rate) |

Every 10 seconds of 3D the log says how many frames per second there were.

**Testing a program at frame rates the machine can't reach.** With `--fps-finti N`, as long as 3D images keep coming, the program's clock
(`GetTickCount`, `QueryPerformanceCounter`, `timeGetTime`, `rdtsc`) no longer follows the system's: it moves by 1/N of a second at every
frame. The program believes it's running at exactly N frames per second, whether the real rate is 30 or 300, and two identical tests give
the same result. It shows what changes in a game with the frame rate (physics, animations, waits counted in frames) on a slow machine,
without a graphics card or under Xvfb:

```
lavoro/avvio --glide --fps-finti 400 --scritture lavoro/scritture GAME.EXE
```

The game on the screen runs slower or faster than real time (at 400 fake fps on a machine that does 50, eight times slower), so read the
result from memory or from the game's own timer, not by eye. After half a second without 3D images (menus, loading) the clock goes back to
the system's, so menus stay usable. A project that shows its images by itself calls `win_immagine_3d()` at every finished frame.

**Two identical runs, bit for bit.** With `WINFINTO_OROLOGIO=finto` in the environment the system clock no longer gets in anywhere: the
program's clock starts from a fixed value and moves forward 20 microseconds at every read (plus 1/N of a second per frame with
`--fps-finti N`), the date is fixed, sound opens no device and follows that clock, and the internal waits (events, 2D frames) are counted
on it. Two runs with the same inputs then do exactly the same things: a fingerprint of memory can be compared between two translations of
the same program (for example with and without `--locali`) or between two processors. `win_orologio_avanza`, if the project sets it, is
called at every step. It is useless on screen: it is for tests without a window.

### Gamepads and joysticks

With `--sdl`, the gamepads and joysticks that are connected (up to 4) become Windows joysticks, both for the WINMM functions (`joyGetPosEx`)
and for DirectInput. A gamepad that SDL recognizes (Xbox, PlayStation, Switch Pro, 8BitDo and the others in its database) becomes a
classic joystick, as Windows shows it:

| Windows joystick | Gamepad |
|---|---|
| X | left stick; when it's centered, the D-pad too |
| Y | right trigger = up, left trigger = down; or the stick (`--pad-acceleratore`) |
| Z | triggers: right towards the minimum, left towards the maximum |
| R (Rx), U (Ry) | right stick |
| POV | D-pad |
| buttons 1-10 | A, B, X, Y, LB, RB, Back, Start, left stick pressed, right stick pressed |

The triggers are on Y for the driving games of 1998, which read "up" as the accelerator and "down" as the brake: you accelerate with the
right trigger and steer with the stick, and moving the stick (or the D-pad) up and down does nothing. `--pad-acceleratore levetta` ("stick";
the menu item is "Accelerate and brake") does the opposite: Y belongs to the stick, and the triggers stay only on Z. `insieme` ("together")
adds them up. A joystick that SDL doesn't know as a gamepad (wheels, flight sticks) passes through as it is: axes, buttons, hat; a wheel
also has no dead zone.
Sticks have a round dead zone of 15% (`--pad-zona-morta N`). `--niente-pad` hides them all. Connect the gamepad before starting: many games
look for joysticks only once, at the beginning (if you connect it later, the log says so).

**Gamepad elements.** For games where every command can be assigned freely (like a key), each button, trigger and half of a stick can also
be read by itself, from 0 to 1: `win_pad_elemento(e)` (the highest among the connected gamepads), `win_pad_elemento_nome(e)` (its name: "A",
"LT", "Left Stick Left"...), `win_pad_elemento_analogico(e)` (whether it's analog).

| Elements | |
|---|---|
| 0-9 | A, B, X, Y, LB, RB, Back, Start, left stick pressed, right stick pressed |
| 10-13 | D-pad: up, down, left, right (here only as a D-pad, not as a stick) |
| 14, 15 | LT, RT (from 0 to 1) |
| 16-19 | left stick: left, right, up, down (with the dead zone) |
| 20-23 | right stick, in the same order |

A joystick that isn't a gamepad gives its first 10 buttons, its hat, and its first four axes as the two sticks. Buttons hidden after the
in-game menu count as 0 here too until they are let go.

**Wheels, pedals, levers (`win_manopola`).** A pedal that isn't pressed sits at one end of its axis, not in the center like a stick, so for
these devices the program uses `win_manopola` ("control"). One of them is an axis between two values (rest and full), a button (up to 128) or
a direction of the hat, on a device recognized by its USB vendor and product (or SDL's GUID), not by its port: a separate wheel and pedal set
are fine.

| Function | |
|---|---|
| `win_manopola_valore(m)` | its value from 0 to 1, each axis on its own, without dead zones. An axis that has never moved counts as 0: some pedals give a false value until they are touched |
| `win_manopola_cerca_inizio()`, `win_manopola_cerca(what, travel, now, &m)` | calibration ("search"): a button counts as soon as it's pressed; an axis counts when it has gone at least `travel` away and come back, which tells its full and rest positions |
| `win_manopola_scrivi`, `win_manopola_leggi`, `win_manopola_nome` | a line to save and read back; its name: "Axis 3", "Button 5", "Hat Left" |
| `win_pad_a_parte[]` ("apart") | the ids of the devices used this way: they no longer count among the gamepad elements |
| `win_menu_ingressi[]` ("inputs") | the buttons for the menus (up, down, left, right, confirm, back, menu). Without them, a joystick that isn't a gamepad uses the hat, button 1 and button 2 |

A screen with `ingresso` (and `ingresso_cosa`, `ingresso_corsa`: what to look for, and the travel) waits for one of these controls;
`ogni_giro` is called before every redraw, to show live values. In the browser they can't be calibrated yet. There is no force feedback.

**Fake wheel for testing**: `--volante-finto SCRIPT`, like the fake gamepad below. It has four axes (steering, clutch, accelerator, brake;
released pedals are at 1, fully pressed at -1), 40 buttons and a hat. Commands: `sterzo=` (steering, from -1 to 1), `gas frizione freno`
(accelerator, clutch, brake: alone means fully pressed, or `gas=0.5`), `p1`...`p40`, `su giu sinistra destra` (up, down, left, right). With
`--volante-finto @FILE` the current commands, without seconds, are read from the file again and again, so you can move it from another
terminal (`echo gas,sterzo=-0.3 > FILE`).

**Fake gamepad for testing** (needs SDL 2.24 or later): `--pad-finto SCRIPT` creates a virtual gamepad moved by a script, to test without a
real one and without a screen:

```
avvio --pad-finto "70:rt;88:rt,lx=-1;95:ly=1;100:" ... PROGRAM.EXE
```

The script is a series of `SECONDS:COMMANDS` steps separated by `;`, with the seconds counted from the start. Each step holds until the next
one, and an empty one releases everything. Commands, separated by commas: `lx= ly= rx= ry=` (sticks, from -1 to 1), `lt rt` (triggers: alone
means fully pressed, or `rt=0.5`), `a b x y lb rb back start guida ls rs` (buttons; `guida` is the Guide button, which opens the in-game
menu), `su giu sinistra destra` (D-pad: up, down, left, right). The script keeps going while the menu is open.

### CD music

Many games of the time had their music as audio tracks on the CD and played it with MCI's text commands
(`mciSendStringA("play cdaudio from ... to ...")`). With `--cd-audio` there is an audio CD, and its music goes into the mixer with the other
sounds:

```
avvio --cd-audio ~/games/game/audio ... PROGRAM.EXE      # folder with one WAV per track
avvio --cd-audio ~/games/game/disc.cue ... PROGRAM.EXE   # BIN/CUE image
```

- **Folder:** one WAV file per track. The track number is the last number in the name (`02.wav`, `track02.cdda.wav` as `cdparanoia -B` writes
  them, `Game (Track 02).wav`). PCM WAV at 8 or 16 bits, mono or stereo, any rate. Missing tracks (usually number 1, the data track) count as
  2-second data tracks. If the folder has a `.cue`, that is used.
- **BIN/CUE image:** the `.cue` with its `BINARY` files (raw 2352-byte sectors, one file or one per track) or `WAVE` files; positions are
  those of the disc.
- Convert other formats (FLAC, OGG, MP3) first: `ffmpeg -i 02.flac 02.wav`.
- `--cd-volume N`: volume in percent (100).
- `--suono-volume N`: volume of the program's other sounds (DirectSound), in percent (100). If the program also plays
  music through DirectSound, the project marks that buffer with `win_suono_musica(object, 1)`: it follows `--cd-volume`.

Commands: `open` (also `open x type cdaudio alias y`), `close`, `set` (`time format milliseconds`, `tmsf`, `msf`; `audio all off/on`),
`status` (`number of tracks`, `length`, `position`, `mode`, `media present`, `ready`, `current track`, `type track`, `time format`,
`start position`), `play` (`from`, `to`), `seek`, `stop`, `pause`, `resume`; with `notify` the window gets `MM_MCINOTIFY`. Without
`--cd-audio` there is no audio CD (`open` answers with error 263).

### Distributing the program: imported data, AppImage, Windows

The translated program can be given out already compiled, without the game's data: players import it from their own disc. The project
describes the data in `win_progetto_impostazioni()`:

```c
win_importa = (win_importazione){
    .nome_dati = "my-game",                   /* data name: ~/.local/share/my-game, %APPDATA%\my-game */
    .cartella = "MY GAME",                    /* the program's folder on the CD ("" = root) */
    .eseguibile = "GAME.EXE",
    .sha1 = "...",                            /* hash of the executable that the translation is for */
    .versione = "the CD release of 1998",     /* for the messages */
    .copia = { "DATA", "SOUNDS", "CONFIG.INI" },         /* files and folders to copy */
    .richiesti = { "DATA/LARGE.BIN", "CONFIG.INI" },     /* required: it doesn't start without these */
};
```

If `avvio` is then started without the name of the program, everything comes from the data folder (`--dati DIR` for another one): the
program, the CD (`D:`), the writes, the music, the settings and the log. If the data is missing, the **Import game data** page opens (with
SDL). It lists the discs it finds by itself and has a browser for folders and images and a path to type; you can also drag a folder or an
image onto the window. The start menu has an **Import data** button to do it again.

| Source | What is imported |
|---|---|
| a folder (a mounted CD, a copy of it, the installed game) | the files; on Linux also the audio tracks, if it's the real CD (`/dev/sr0`) |
| `.iso`, raw `.bin`/`.img` (2352 bytes, MODE1 or MODE2 form 1), `.cue` | the files (with long Joliet names if there are any); from a `.cue` also the audio tracks |
| a `.zip` with the game's folder, an `.iso`, or a `.cue` with its `.bin` files (even inside folders that are only wrappers) | it's unpacked in `DATA/zip-temporaneo` (deflate or stored, zip64 too; no encrypted zips), imported from there as above, and the folder is deleted; every file is checked against its CRC |
| a folder of numbered WAVs, a `.cue` with only audio | only the music |

Before opening the window (import page, menu) `avvio` **reserves** the program's areas: executable, stack, dynamic memory, mapped files
(`win_prenota`). When the video driver creates the OpenGL context it may take low memory, and without the reservation that memory was
already taken when the game was loaded. A reserved area costs no real memory.

Layout: `DATA/cd/FOLDER/...`, `DATA/musica/NN.wav` (music), `DATA/scritture/` (writes), `DATA/impostazioni.txt` (settings),
`DATA/registro.txt` (log). From the command line: `avvio --importa SOURCE`.

Packages (the tools are in this folder):

- **AppImage for Linux.** `sdl2_statica.sh FOLDER` compiles a static SDL2 (X11, Wayland and audio are still loaded on demand),
  `costruisci --sdl-statica FOLDER/bin/sdl2-config` links it inside (the program asks the system only for libc, libm and libGL), and
  `appimage.py` makes the AppImage (it needs appimagetool):

  ```
  python3 appimage.py lavoro/avvio -o Game-x86_64.AppImage --nome my-game --titolo "My game" --icona icon.png
  ```

  `--nome`, `--titolo` and `--icona` are the name, title and icon. `--aggiungi FILE` (add) puts other files at the top (licenses,
  `recomplauncher.json`), and `--tar OUTPUT.tar.gz` also writes the same folder to an archive (it starts with `AppRun`). At the end it says
  which glibc is needed. Normally that is the one of the system you compile on, but with `--sdl-statica` on x86-64 `winfinto_glibc.c`
  replaces the few new functions (C23's sscanf and strtol, fmod, strlcpy...) and the executable starts from **glibc 2.34** (Ubuntu 22.04, Mint
  21, Debian 12, Steam Deck).
- **64-bit Windows.** `costruisci --windows --sdl-statica .../x86_64-w64-mingw32/bin/sdl2-config`, with mingw-w64 and SDL2 for mingw
  (`SDL2-devel-...-mingw.tar.gz`). The translated program sits at its original addresses as on Linux, because in a 64-bit Windows process
  the executable and the DLLs are above 4 GB. The Linux parts (mmap, signals, `fnmatch`) have their own version in `winfinto_win32.c`, and
  OpenGL functions beyond 1.1 are requested from the driver (`winfinto_gl.h`). The mingw linker doesn't find a weak function in another file,
  so `costruisci` writes `deboli.h` ("weak"), and only the default functions that someone really replaces stay weak (macros
  `WIN_DEBOLE(name)` and `WIN_BASE`). To test it with Wine, a clean environment was needed here
  (`env -i PATH=/usr/bin:/bin HOME=... wine ...`).

  **Moved memory (`--memoria-spostata`).** Normally the program lives at its original addresses (0x400000 and up). Under Proton, before the
  program even starts, there is already system memory and files there (`.nls` tables), which can't be removed. With `--memoria-spostata` the C
  is compiled with `-DX86_MEM_SPOSTATA`, and at startup `win_prenota()` chooses. If the main areas (executable, stack, dynamic memory) are
  free, the base stays 0 and everything is as before; otherwise all of the program's memory (4 GB of addresses, with no real memory behind
  them) goes to a free place higher up, aligned to 4 GB. The log says which. `WINFINTO_MEMORIA=alta` (high) or `bassa` (low) chooses by hand,
  for testing. It works on Linux too, for example under valgrind, which loads our executable at exactly those addresses. The cost measured on
  Ultim@te Race Pro: translated code 6% larger, and no measurable difference in a race (frames per second and computing time per frame) or in
  the movie. In the code, `P()`, `S()`, `G()` and `OS_H()` go through the base; the rest of the layer never uses one of the program's
  addresses as a pointer without them.

  **Errors on Windows.** The program has no console. Every line of the log is written at once, and the error that stops the program also
  appears in a window, with the path of the log (not with `--secondi` or the `WINFINTO_SENZA_AVVISI` variable, for automatic tests). Startup
  errors (the program's addresses already taken, unreadable executable) go to the log too.

  **OpenGL:** 3.0 is needed. With an older driver (for example Windows's own OpenGL 1.1 in a virtual machine without 3D acceleration) the
  program stops at once with a message that says so. In that case you can put Mesa's `opengl32.dll` next to the executable (llvmpipe, from the
  mesa-dist-win project), which draws with the processor; recent versions need **two** files, `opengl32.dll` and `libgallium_wgl.dll` (from
  the `x64` folder). With Wine you can test this with `MESA_GL_VERSION_OVERRIDE=1.1`.

  **Memory already taken.** If one of the program's areas can't be reserved, the message says who has it (on Windows: type of memory, library
  or file; on Linux: the lines of `/proc/self/maps`). When the executable isn't known yet (data still to be imported), only the free pieces of
  0x400000-0x0e000000 are reserved: under Proton something is already there, and it may not be where the executable goes.

**RecompLauncher (and other launchers).** The program gets ready and starts without questions:

- `--dati=DIR --prepara --importa=SOURCE` ("prepare") imports without a window and prints lines like `progress 0.40 Copying game files`. If the
  copy isn't right it prints `wrong-input game REASON` and exits with code 2; if the problem isn't the copy (a full disk...) it prints the
  message and exits with code 1. Without `--importa` it only checks that the data is already there (after an update): code 0.
- Every option can also be written as `--name=value`.
- With the `RECOMPLAUNCHER` variable the log goes to `DATA/logs/game.log` (plus the two before it), and with
  `RECOMPLAUNCHER_MODE=bigpicture` the program starts in full screen; `RECOMPLAUNCHER_DATA` is the data folder if `--dati` is missing.

A complete `recomplauncher.json` has `prepare` and `start` pointing to the same program. The launcher can change the settings
(`impostazioni.txt`) as an `ini` file without sections.

### Code compiled on the player's PC (library mode)

The translated program contains the game's code translated to C, so distributing it means distributing, in another form, code that belongs
to its owners. In **library mode** the package doesn't contain it: the code is translated and compiled on the player's computer, from their own
copy of the game, once (as other recompilations do, for example those that use RecompLauncher).

```
python3 winfinto.py costruisci GAME.EXE mine1.c ... -o lavoro --ingressi entries.txt --glide --codice-separato
```

(`--codice-separato` means "separate code".) It leaves in `lavoro/`:

- `avvio`: the program, **without** the translated code (the stand-in Windows, the project's functions, the bridge);
- `libreria.json`: what is needed to make the library elsewhere (SHA-1 of the executable, entry points, functions rewritten by the project,
  moved memory, system, fingerprint of the translation);
- `tradotto.so` (`tradotto.dll` with `--windows`): the library made here with gcc (or mingw-w64), for testing.

`avvio` loads the library at startup, before the program: from `--codice FILE`, from the `WINFINTO_CODICE` variable, or from `DATA/codice/`
(with imported data). Exit codes: 10 the library is missing, 11 the library belongs to another translation or can't be opened, 12 the wrong copy
of the game during preparation.

**How the program and the library talk.** Only through two tables of addresses (see "Library mode" in [`cpu/x86/`](../../cpu/x86/README.md)): the
*external* one (imported functions, `x86_eccezione` and the others in x86rt.h, the game functions that the project rewrites) and the *internal*
one (`x86_chiama`, every translated function, the `_originale` of the rewritten ones). The CPU (`X`) lives in the library, which is compiled with
`-fvisibility=hidden` (direct access, no tables); the program uses it through a pointer (`-DX86_CPU_ESTERNA`: `X` becomes `(*x86_X)`). The order
of the tables comes from the translation, so the **fingerprint** (sha1 of the lists plus the options) has to be the same on both sides, and so
does the size of `x86_cpu`; otherwise the library isn't linked and the program says that it has to be prepared again. The library needs nothing
else: libc and libm on Linux (only GLIBC_2.2.5 symbols with zig), the UCRT on Windows. System libraries (SDL, OpenGL) stay in the program.

**The library on the player's PC: `prepara.py`.** It translates the imported executable and compiles `DATA/codice/tradotto.so|dll` with zig, in
parts compiled in parallel, printing lines like `progress 0.42 Compiling the game code (3/8)`. `DATA/codice/impronta.txt` ("fingerprint") is
written only at the end (and removed before starting); if it's already there with the same fingerprint, nothing is redone. You don't run it by
hand: `avvio` does, from the `prepara/` folder next to itself (or from `WINFINTO_PREPARA`):

- with `--prepara` (RecompLauncher): first the import of the data (`progress` lines from 0 to 0.2), then the preparation of the code (from 0.2 to
  1); `wrong-input game ...` if the copy isn't right; its log is `DATA/logs/preparazione.txt`;
- at a normal start, if the data is there but the code is missing or belongs to another translation: the **Preparing the game** page with a
  progress bar (`win_pagina_attesa`), then the game starts.

`cartella_prepara.py` puts the `prepara/` folder together:

```
python3 cartella_prepara.py --congela -o dist                       # prepara.py with PyInstaller (for this system)
python3 cartella_prepara.py --sistema linux --descrittore lavoro/libreria.json \
    --prepara dist/prepara --zig $(python3 -c "import ziglang, os; print(os.path.dirname(ziglang.__file__))") \
    -o lavoro/prepara
```

(`--congela` = freeze, `--sistema` = system, `--descrittore` = descriptor.) Inside there are the program packed with PyInstaller (Python, capstone,
the translator: about 30 MB), zig cut down to the parts that system needs (glibc or mingw, headers, `std` and `compiler_rt`: about 230 MB, 70
compressed), `x86/x86rt.h` and `libreria.json`. `prepara/versione.txt` is the fingerprint of the sources that decide the translation
(`prepara.py`, `winfinto.py`, `pe.py`, `interfacce_directx.py`, `x86_a_c.py`): a folder made from different sources than those of whoever builds
the package is refused. PyInstaller can't pack for Windows from Linux, so the first command has to run on Windows. For zig on Windows, take the
`ziglang` package from PyPI for `win_amd64` (`pip download ziglang --platform win_amd64 --only-binary=:all: --no-deps`, then unpack the `.whl`).
In the AppImage the folder goes next to the program, in `usr/bin/` (`appimage.py --accanto lavoro/prepara`, "alongside"); in the Windows zip, next
to the `.exe`.

Tests on Ultim@te Race Pro, on a computer with 2 processors: translating and compiling with zig takes about 80 seconds on Linux, and 2 minutes the
first time on Windows (zig compiles its C library too). Menus and races are the same as in the version with the code inside, with Wine too. At
first the Windows library made with zig got things wrong (DirectDraw refused the surfaces): `rintl` in zig's C library for Windows doesn't look at
the x87 control word, and the game rounds toward zero. Now x86rt.h uses the x87 instructions (`frndint`, `fsqrt`, `fscale`, `fprem`) instead of the
math library.

Gamepads are read only through the system (evdev on Linux). SDL's HIDAPI is off, because with it some gamepads (Xbox ones over USB, for example)
appeared twice, and the system's one was silent. If you want it: environment variable `SDL_JOYSTICK_HIDAPI=1`.

### In the browser (WebAssembly)

`costruisci --web` compiles everything for the browser with Emscripten: `avvio.js` and `avvio.wasm`, to load in a page with a
`<canvas id="canvas">` (Ultim@te Race Pro's page is an example, `port/web/index.html` in its project). `--opzione-web=...` passes other options to the
link step (for example `--opzione-web=--profiling-funcs`, to see function names in the browser's profiler).

```
python3 winfinto.py costruisci GAME.EXE mine.c -o lavoro/web --glide --web
```

It needs Emscripten (tested with 4.0.0; with emsdk: `./emsdk install 4.0.0 && ./emsdk activate 4.0.0 && source ./emsdk_env.sh`). SDL2 is
Emscripten's (`-sUSE_SDL=2`), which downloads it from GitHub the first time. The translated C is compiled with `-O2` (a couple of minutes), and its
translation is kept apart from the one for Linux.

How it works:

- **Memory.** In WebAssembly a pointer is a 32-bit address in linear memory, so the translated program uses its addresses as they are. The low part
  of the memory, up to `WEB_FINE_ZONE` (576 MB, in `winfinto_os.h`), is the program's: executable, dynamic memory (512 MB), stack, mapped files. Our C
  code, its stack and its memory are above (`-sGLOBAL_BASE`). The browser really uses only the pages that are touched.
- **x87 as double.** In WebAssembly `long double` is 128 bits computed in software, which is very slow. `x86rt.h` uses `double` (type `x86_fl`): 53 bits
  of mantissa instead of 64, like an x87 at the 53-bit precision that Windows sets at startup. Rounding to integer follows the control word by hand
  (WebAssembly can't change its rounding mode).
- **The program's loop.** The browser draws and reads keys only when the program gives control back. With JSPI (JavaScript Promise Integration,
  `-sJSPI`) WebAssembly's stack can be suspended: at every finished image, until the browser's next frame (`os_web_fotogramma`), and, if the program
  works for more than 8 ms without showing anything, every 32 calls to Windows (`os_web_respira`: programs that wait for a key or for the end of a
  sound do it by calling Windows in a loop). `Sleep` really waits and lets the browser work.
- **3D image apart.** The browser shows the canvas whenever it gets control back, even halfway through an image. So the 3D image is always made in a
  separate framebuffer (with antialiasing, if asked for) and copied to the canvas only when it's finished.
- **Old OpenGL on WebGL 2.** `winfinto_gles.c` provides what WebGL 2 (OpenGL ES 3.0) lacks: `glBegin`/`glEnd` (with quads), matrices and `glOrtho`,
  `glPushAttrib`, fixed state (`GL_TEXTURE_2D`...). It also rewrites GLSL 1.20 shaders as GLSL ES 1.00 (`gl_Vertex`, `gl_Color` and
  `gl_MultiTexCoord0/1` become attributes). The SDL layers don't change.
- **Files.** The program sees Emscripten's file system: the page puts the game's files there (`Module.FS`) before calling
  `Module.callMain(arguments)` (the program doesn't start by itself: `-sINVOKE_RUN=0`).
- **Files on demand.** Before looking for a file in a connected folder, the program calls `Module.webFile(root, rest)`, if the page has defined it. `root`
  is the real folder (`/cd/GAME`) and `rest` the path in Windows style (`\\BNK\\TRACK1.BD`). If the page returns a Promise, the program waits, so the page
  can write the file to `Module.FS` only when it's needed instead of loading all the data at startup. It doesn't apply to folder listings.
- **The page.** [`web/`](web/README.md) has the pieces for a self-contained page: reading files from the player's CD (ISO, BIN/CUE, zip), storage in the
  browser, on-screen buttons, menus and pages in HTML.
- **Menus and pages in HTML.** If the page defines `Module.webMenu` and `Module.webPagina` (`web/menu.js` does), the start menu (`--menu`), the in-game menu
  (Tab, the gamepad's Guide button, or `Module._web_apri_menu()` from a button on the page) and the project's pages (`win_pagina`) aren't drawn with WebGL.
  Items and rows go to the page as JSON, and the program stays stopped (JSPI) until a button is chosen, with time and sound stopped as on the PC. Every
  changed value comes back with `Module._web_imposta(key, value)`, which applies it and saves it to the settings file. The browser has no "Full screen" and
  "Vertical sync" items (the page decides those).
- **Screens in HTML.** If the page also defines `Module.webSchermata` (`web/menu.js` does), `win_schermata_mostra` passes the screen to the page as JSON
  (bars, choices, buttons, table; picture and background as addresses in memory, RGBA) and the program stays stopped; the music goes on, as on the PC.
  While the screen is open the page calls `_web_schermata_valore(r, n)`, `_web_schermata_testo(r, text)` and `_web_schermata_conferma(r)`, which call the
  project's `cambiata` (changed) and `conferma` (confirm), then reads everything again with `_web_schermata_stato()` (JSON) and redraws the screen; on
  leaving, `_web_schermata_fine(focus, key)`. Those functions run while the main stack is suspended. Meanwhile `os_web_senza_cedere` ("without yielding")
  keeps the program from suspending again (`os_web_respira`, `os_web_fotogramma` and `Sleep` return at once), because a call that isn't "promising" can't
  suspend.

For the page: `Module.web3d` says whether the last image was 3D, and `Module.onWeb3d(yes)` is called when that changes (for example, to show the on-screen
controls only during a race). For testing: `Module.webFotogrammi` (images shown), `Module.webLavoroMs` (milliseconds spent in the program, without waits),
`Module._web_stato(0/1/2)` (the mouse as the program sees it: x, y, buttons).

Browsers: JSPI is needed, so Chrome and Edge from 137 (on Android too), Samsung Internet 30, Firefox from 153; Safari and iOS don't have it yet.

### Limits

- 32-bit ARM (Linux): tried under emulation with zig and a static SDL2. Link the program at a fixed high address
  (`-no-pie -Wl,--image-base=0x70000000`), because the memory of the original program sits below 0x40000000. `costruisci` does not do this by itself.
- Linux x86-64, 64-bit Windows and the browser (WebAssembly with JSPI). On Linux the program has to be compiled as position-independent (`-fPIE -pie`;
  `costruisci` does it), because the game's image takes its original addresses.
- In the browser: no function stack in error messages, no import page (the page provides the files), no real CD; the x87 works in double.
- On Windows: no function stack in error messages; paths with non-ASCII characters need Windows 10 1903 or later and a manifest that asks for UTF-8
  (Ultim@te Race Pro's is `port/manifesto.xml`); music can't be read from the real CD (only BIN/CUE or WAV); `--importa` prints nothing in a console
  (the program has no text window).
- One thread only: there is no `CreateThread`, and critical sections do nothing.
- Without `--sdl` nothing is seen or heard: images are saved to files, and sound doesn't start.
- The window shows only 16-bit screens; palettes (8-bit screens) aren't there yet.
- The mouse is read with messages and `GetCursorPos`; there is no DirectInput mouse.
- There is no Direct3D; there is Glide (`--glide`), with the limits given above.
- Without `--sdl` no joystick is connected (a project can fill `win_pad[]` itself).
- No vibration or force effects (`CreateEffect` stays fake).
- Functions with a variable number of arguments (`wsprintfA`) have to be written by hand.
- CD music: only `mciSendStringA` (not `mciSendCommandA`) and only the `cdaudio` device; the program can't control the volume (`auxSetVolume`).

## interfacce_directx.py

```
python3 interfacce_directx.py                       (list of the interfaces)
python3 interfacce_directx.py IDirectDrawSurface    (methods with their offset)
```

It contains `IDirectDraw` (and 2), `IDirectDrawSurface` (and 2 and 3), `IDirectDrawPalette`, `IDirectDrawClipper`, `IDirectSound`,
`IDirectSoundBuffer`, `IDirectInput`, `IDirectInputDevice` (and 2), `IDirectPlay` (2 and 3) and `IDirect3D`. Later versions of an interface add methods at
the end, so a single table works for all of them. Direct3D's drawing interfaces (device, viewport, execute buffer) are missing.

`ARGOMENTI` gives the number of arguments of each method (not counting the object) for the same interfaces except DirectPlay; `winfinto.py` uses it.
`IDirectDraw2` has its own entry because `SetDisplayMode` goes from three to five arguments.

## What we learned

**Self-modifying code in software renderers.** In Ultim@te Race Pro the `.text` section is writable and 233 operands get rewritten, all in an area of about
9,000 instructions. They are the inner loops that draw polygons, where the constants are "stamped" over the placeholder `0x12345678` before each polygon.
Searching the disassembly for that value is a quick way to find similar areas.

**Renderers loaded on demand.** The same game doesn't import Glide: it loads `GLIDE2X.DLL` (3dfx) and `SGL.DLL` (PowerVR) with `LoadLibrary` and looks up
their functions by name. The list of names says exactly which functions have to be rewritten to replace that library.

**There are few creation calls.** `DirectDrawCreate`, `DirectSoundCreate` and `DirectInputCreateA` appear only once: objects are born in one place and kept in
global variables or in a structure, which makes replacing them practical.

**A 1998 game translated to C really starts.** Ultim@te Race Pro, translated with `x86_a_c.py` and linked to `winfinto`, gets through the runtime's startup,
creates its window, opens its data archive, recognizes the fake 3dfx card, shows the opening movie and the menus, answers to mouse and keyboard, saves its
settings, and exits cleanly from the credits: 74 million calls to Windows in half a minute, with 140 functions that we wrote.

**Running the program finds errors that comparing isolated functions doesn't.** The first JPEG image made the game jump to a meaningless address:
`call [esp+0x58]` read its destination after pushing the return address, so from the slot next to it. In the comparison with the emulator calls are fake, and
the error didn't show; the function stack and a debugger on the translated program found it in minutes.

**Glide translates to OpenGL almost word for word.** Ultim@te Race Pro uses 45 Glide functions. With the layer on OpenGL the race can be played, with fog,
transparency, dashboard and map, at more than 80 frames per second even on a software-only OpenGL (llvmpipe). The earlier fake answers ("done", doing nothing)
were already enough to run the whole race in the dark: the game hardly ever checks what Glide returns.

**A fake joystick blocks the race.** With `joyGetDevCapsA` and `joyGetPosEx` answering "done", the game believed that a joystick was connected. Now there is a
joystick only if there is a gamepad; otherwise they answer "no driver" and "unplugged".

**Above 100 frames per second, the physics of Ultim@te Race Pro depends on the frame rate.** The race timer doesn't: the game measures the time between one
image and the next. But physics moves in steps of 10 ms at most, and shorter steps give different results. Above 100 fps every frame is a single, shorter
step, and the car accelerates less (15% less at 165 fps, half at 400). With `--fps-max 20` and 30 nothing showed; `--fps-finti` revealed it. The port fixes it
with constant 10 ms steps (`port/fisica.c`).

**The music of Ultim@te Race Pro is a single track.** The game opens `cdaudio`, asks for the position and length of track 2 and plays it from there to the end.
To repeat it, it sets a timer (`SetTimer`) as long as the track, which starts it again, up to 10,000 times. It doesn't use `notify` and never checks how far
along it is: position and length only have to be consistent.

**The same game reads the joystick in two ways.** Ultim@te Race Pro asks WINMM whether there is a joystick (`joyGetPosEx`), but in the race it reads it with
DirectInput: `EnumDevices` to find it, the `c_dfDIJoystick` format, axes from -1000 to 1000. With WINMM alone the joystick appeared connected but did nothing in
the race. Reading the data format that the program passes to `SetDataFormat`, instead of assuming `DIJOYSTATE`, makes custom formats work too.

**A click can be shorter than one round of the program.** The game reads the mouse with `GetCursorPos` and `GetAsyncKeyState`. If press and release arrive
together, nobody sees the "pressed now" state. The low bit of `GetAsyncKeyState`, "pressed since last time", is needed too.

**`QueryInterface` decides how many arguments a method has.** The game creates `IDirectDraw`, asks for `IDirectDraw2` and then calls `SetDisplayMode` with five
arguments. If the fake object stays the first kind, the stack goes off by eight bytes and the damage shows up much later, as a saved register that comes back
wrong.

**The error code of `LoadLibrary` matters.** To look for a PowerVR card the game loads `SGL.DLL` and considers only error 1157 normal (`ERROR_DLL_NOT_FOUND`, the
one from Windows 9x). With any other code (126 on the Windows NT family) it shows the message "3D Accelerator Mismatch".

**Menus go through DirectDraw even with a 3dfx card.** Screens and movies are drawn on DirectDraw surfaces, converting pixels by hand between 24 and 16-bit
surfaces with `Lock`.

## After the survey

For static recompilation (translating the code to C and checking it function by function) see [`cpu/x86/`](../../cpu/x86/), which uses `pe.py` to read the
executable.
