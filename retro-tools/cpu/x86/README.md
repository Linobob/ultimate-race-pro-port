# cpu/x86: from 32-bit x86 to C (static recompilation)

*[Italiano](README.it.md)*

Tools for bringing old 32-bit x86 programs to modern systems when their source code no longer exists. The
machine code is translated to C one instruction at a time, and the translation is checked against the original
without ever starting the program.

**Status:** prototype. It was made for the port of Ultim@te Race Pro (Kalisto, 1998, Visual C++) and tested on
it; it hasn't been used on anything else yet. It reads Windows PE executables through
[`sistemi/windows/pe.py`](../../sistemi/windows/).

| Tool | What it does |
|---|---|
| `x86_a_c.py` ("x86 to C"; needs capstone) | Translates 32-bit x86 functions to C. Also counts how many functions of an executable it can translate, and why it can't do the others. |
| `confronta_x86.py` ("compare x86"; needs capstone, unicorn, gcc; Linux x86-64) | Checks the translation: runs each original function in an emulator and the compiled C with the same inputs, then compares registers, x87 and memory. |
| `x86rt.h` | The runtime that the generated C includes: registers, memory, stack, x87. |

Both Python tools also work as libraries. To install what they need on Ubuntu, Debian or Mint:
`pip install capstone unicorn` (in a virtual environment) and `sudo apt install gcc`.
Game files are not part of the repository. Commands, options and messages are in Italian; this page explains each one.

## What the generated C looks like

```c
void f_401010(void)
{
    unsigned zf = 0;
    /* 401010: xor eax, eax */
    { uint32_t a = EAX, b = EAX; uint32_t r = a ^ b; EAX = r; }
    /* 401012: mov ecx, dword ptr [esp + 4] */
    ECX = M32(ESP + 0x4u);
L_401016:
    /* 401016: add eax, ecx */
    { uint32_t a = EAX, b = ECX; uint32_t r = a + b; EAX = r; }
    /* 401018: dec ecx */
    { uint32_t a = ECX; uint32_t r = a - 1; zf = r == 0; ECX = r; }
    /* 401019: jne 0x401016 */
    if (!zf) goto L_401016;
    /* 40101b: ret 4 */
    { ESP += 8; return; }
}
```

- One C function without arguments for each original function, with the address in its name.
- **Registers** live in a global variable (`X`), under their usual names (`EAX`, `AX`, `AL`, `AH`...).
- **The original stack** stays in the program's memory and `ESP` moves it as in the original: arguments are passed
  with `PUSH32`, `call` pushes the same return address as the original, `ret n` removes the same bytes. The
  contents of the stack stay identical, byte for byte.
- **Memory at the original addresses**: `M32(a)` uses the address as it is. This works when compiling for 32 bits,
  or for 64 bits with the program's image mapped at its own address (below 4 GB). To put it somewhere else,
  redefine `X86_MEM` (see `x86rt.h`), or compile with `-DX86_MEM_SPOSTATA` ("moved"): then every address is
  `x86_mem_base` plus the original address, and the program picks the base at startup. The base is declared
  constant for the translated code, so the compiler doesn't reload it; the file that sets it defines
  `X86_MEM_BASE_SCRIVIBILE` ("writable").
- **Flags** are local variables, computed only where a later instruction reads them (live-flag analysis on the
  jump graph). In the example above, `add` computes none.
- **x87** uses a stack of eight registers of type `x86_fl` and the control word. `x86_fl` is `long double`: on x86
  processors that is the real x87, so precision and rounding are those of the original. In WebAssembly and on 32-bit ARM (or when
  `X86_FL_DOUBLE` is defined) it's `double`, because `long double` there is 128 bits in software: a 53-bit
  mantissa, rounding to integer done by hand following the control word, and 80-bit numbers in memory converted.
  With the real x87, rounding to integer, square root, `fscale` and `fprem` are the x87 instructions themselves
  (`asm volatile`), not the math library. Zig's library for Windows, for example, computes `rintl` in software
  without looking at the control word, and a game that rounds toward zero got its numbers wrong.
- **Jumps** are `goto`; jump tables (Visual C++ `switch`, two-level ones too) are `switch`.
- **Calls**: direct ones are `f_xxxxxx()`, imported functions `imp_DLL_Name()`, computed destinations
  `x86_chiama(address)` ("call"), tail jumps `f_xxxxxx(); return;`.
- Every original instruction stays as a comment above its translation.

Whoever uses the generated C has to provide `x86_cpu X;`, `x86_non_tradotta()` ("not translated"),
`x86_eccezione()` ("exception"), the `imp_...` functions (the layer that replaces Windows) and the program's
memory. All of this already exists in [`sistemi/windows/`](../../sistemi/windows/): `winfinto.py costruisci`
translates, compiles and links in one go.
Recommended gcc options: `-frounding-math -fno-strict-aliasing`.

**Library mode** (`scrivi_libreria()`, `scrivi_ponte_programma()`, `elenchi_libreria()`): the translated code goes
into a separate shared library, which the program loads at startup. It can be compiled elsewhere, even with another
compiler (for example with zig on the player's computer, from their own copy of the game). The two sides talk through
two tables of addresses, and a fingerprint of the lists checks that they come from the same translation.
`winfinto.py costruisci --codice-separato` uses it (see [`sistemi/windows/`](../../sistemi/windows/README.md), "Code
compiled on the player's PC"). On Ultim@te Race Pro the C compiled with clang/zig was checked too
(`CC="zig cc" confronta_x86.py ...`): no different functions in a sample of 400.

## x86_a_c.py

```
python3 x86_a_c.py traduci GAME.EXE 0x401000 0x402340 [--chiusura] [-o translated.c]
python3 x86_a_c.py traduci GAME.EXE --tutte --puntatori --segnaposto [--ingressi more.txt] -o translated.c
python3 x86_a_c.py statistiche GAME.EXE [--json numbers.json]
python3 x86_a_c.py funzioni GAME.EXE
```

| Command | What it does |
|---|---|
| `traduci` (translate) | Translates the functions at the given addresses (hexadecimal). `--chiusura` (closure) also adds the functions they call, and so on. `-o` picks the C file; without it the C goes to the screen. |
| `statistiche` (statistics) | Tries to translate every directly called function, and says how many work and, for the others, the reason with an example address. |
| `funzioni` (functions) | Lists the destinations of the direct `call`s and how many times each is called. |

`--escludi FROM-TO` (exclude; repeatable, hexadecimal) marks an area of code not to translate.

To translate a whole program (`traduci`):

| Option | Meaning |
|---|---|
| `--tutte` (all) | starts from the program's entry point and every directly called function, and follows the calls |
| `--puntatori` (pointers) | adds the functions that are probably reached only through a pointer (function tables, callbacks, window procedures): code addresses that appear as immediates of `push` and `mov`, or as words in the data sections, where a function could begin. It's an overestimate: an extra address only produces a C function that is never called |
| `--ingressi FILE` (entry points) | more entry addresses, one per line in hexadecimal (`#` for comments): the ones the automatic search doesn't find |
| `--segnaposto` (placeholder) | every function that is called but not translated gets a weak definition that calls `x86_non_tradotta()`. The program still links, and the function can be written by hand with the same name (`void f_4d4780(void) { ... }`) |
| `--controlla-registri` (check registers) | after each call to one of the program's functions, checks that EBX, ESI, EDI and EBP came back as they were; if not, it calls `x86_registri_cambiati(return_address, function, ebx, esi, edi, ebp)` with the earlier values (you write it; the stand-in Windows has one that writes to the log). It's a diagnostic: it finds the function that leaves a register dirty when the program stops much later, somewhere unrelated. The same option adds the guard: put an address in `x86_guardia` and its contents in `x86_guardia_valore` (variables you define, like `x86_guardia_cambiata(return_address, function, after)`; the stand-in Windows has them), and before and after every call those four bytes are checked. That finds whoever writes where it shouldn't |
| (`scrivi_c(..., sostituibili=...)`) | the given functions are named `f_XXXXXX_originale` and `f_XXXXXX` becomes a weak alias of them, so a project can rewrite one and call the translated version inside it (`winfinto.py costruisci` does this for each `f_XXXXXX` written in the project's files) |

The next step, getting the generated C to start, is in [`sistemi/windows/`](../../sistemi/windows/) (`winfinto.py`).

A function isn't translated, and a message says where and why, when it contains:

- an instruction not supported yet (`int`, `pushfd`, `enter`, segment registers other than FS);
- two different readings of the same bytes (overlapping instructions): the given entry wasn't the start of a function;
- **self-modifying code** (recognized by writes to a fixed address inside the code section), except for the most
  common case. If other code only rewrites the displacement of a memory operand or an immediate value (the
  `0x12345678` in drawing loops, filled with the addresses of the tables), the C reads that number from memory when
  it runs, for example `M16(ESI + M32(0x46eab2u))`. Rewritten opcodes, jump and call destinations, shift counts,
  `push` and `ret` are still not translated;
- bytes that aren't instructions.

`fxam` and the x87 environment instructions (`fnstenv`, `fldenv`, `fnsave`, `frstor`) are supported in the 32-bit
format. The register tag word isn't tracked (it's written as "all valid" and ignored when read), which is enough for
the Visual C++ C runtime. Functions that save the environment count as `non verificabile` (can't be checked), because
the environment written isn't that of a real x87.

`rdtsc`, `cpuid`, `in` and `out` are translated to calls to `x86_rdtsc()`, `x86_cpuid()`, `x86_in()` and `x86_out()`,
which the user of the generated C has to provide: the answer depends on the machine the program should see (the
stand-in Windows in `sistemi/windows/` shows a 300 MHz Pentium II). Functions with these instructions can't be compared
with the emulator, so `confronta_x86.py` marks them `non verificabile`.

Known limits: flags don't pass from one function to another (after a `call` they are zero); the host has to be
little-endian; x87 exceptions always stay masked; function boundaries are worked out from the jumps, so a function
that ends by calling one that never returns may "continue" into the bytes that follow.

As a library:
```python
from x86_a_c import Traduttore, PE, scrivi_c
tr = Traduttore(PE.apri('GAME.EXE'))
f, c = tr.traduci(0x401000)        # f.istr, f.chiamate, f.importate, f.x87...; c = C text
done, failed = tr.traduci_tutte([0x401000], chiusura=True)
open('translated.c', 'w').write(scrivi_c(done))
```

### Local registers (`--locali`)

Normally the registers live in the global variable `X`: simple, but the compiler has to reload them after every
write to memory, because it can't know whether that write touched them, and the x87 stack is an array whose index is
computed at every access. On slow processors this costs a lot. With `--locali` (`Traduttore.locali = True` and
`scrivi_c(..., locali=True)`) the C changes like this:

- **Registers in variables of the function** (`x86_La`, `x86_Lc`...; the names `EAX`, `AL`... become those). They
  are exchanged with `X` only before and after each call and on exit, and only the registers that matter: the ones
  written since the last exchange go to `X`, the ones read later are taken back. Between functions the state is in
  `X` as always, so hand-written functions and the rest of the program don't change.
- **Static x87 stack.** In compiled code the depth of the x87 stack at each point is fixed: the values the function
  pushes become variables (`x86_F1` the first, `x86_F2` the second...). This needs to know how much each call moves
  the stack (0, +1 if it returns a floating-point number, negative for helpers like `_ftol`): it is computed from
  the called function. For calls to a computed destination it is deduced from what the code does next, and the C
  checks that it went that way: if not it calls `x86_x87_sbilanciato(address)`, to be provided like the others.
  Functions that don't lend themselves (they use values pushed by the caller, `fnsave`, `fptan`...) stay as without
  `--locali`.
- **Tiny functions inlined**: a few instructions that copy values and then `ret` (typically the conversions to
  integer `fistp` + `mov` + `ret`, called hundreds of times).
- **Indirect calls** through a hash table instead of a `switch`.

`--effetti-x87 FILE` (`Traduttore.effetti_noti`) gives the effect of the functions the translator can't work out by
itself, usually assembly pieces of the program's C library: one line per function, `0x4f3a0a -1   # _CIfmod`. If
one is missing the program stops at the check above and says which call to look at. `Traduttore.non_in_linea` is
the set of functions that must always be called (the ones a project rewrites).

Without `--locali` the generated C is identical, byte for byte, to what it was before.

On Ultim@te Race Pro (4,330 functions, 878 with x87 of which 826 with the static stack; 71 tiny functions inlined,
one of them at 795 places): the compiled code shrinks by 30% and a race without graphics runs 2 to 3 times faster
on x86-64; for 32-bit ARM see the project's notes.

## confronta_x86.py

```
python3 confronta_x86.py GAME.EXE 0x401000 0x402340 [--prove 100]
python3 confronta_x86.py GAME.EXE --tutte --isolate [--massimo 500] [--json results.json]
```

For each function it generates random inputs (registers, arguments on the stack, three numbers on the x87 stack, an
area of memory full of integers, floating-point numbers and pointers to itself), runs the original in Unicorn and the
compiled translation, and compares the eight registers, the direction flag, the x87 stack bit by bit, and every byte
of memory that changed (program data, test memory, stack). Inputs with which the original doesn't reach the end
(access to unmapped memory, more than 200,000 instructions) are thrown away and replaced.

| Option | Meaning |
|---|---|
| `--tutte` (all) | every directly called function; `--massimo N` (maximum) takes N of them, spread out |
| `--isolate` (isolated) | tests each function on its own (see below) |
| `--prove N` (tests) | test cases per function (100) |
| `--seme N` (seed) | seed of the random numbers (1): same seed, same cases |
| `--bss-a-zero` | leaves uninitialized data at zero (normally it's filled with test values, otherwise almost every function stops on a null pointer) |
| `--ottimizza=-O2` (optimize) | gcc optimization for the translation (`-O1`) |
| `--cartella C` (folder) | keeps the generated C, the test bench and the cases in `C` |
| `--json F` | results as JSON |

There are two modes:

- **normal**: the function runs together with all the functions it calls, translated too. This also checks how
  arguments are passed and that the stack stays balanced between functions. It can't be used if the chain contains an
  untranslated function, a call to Windows or a call with a computed destination.
- **`--isolate`**: the function runs alone. Every call that leaves it (other functions, Windows, function pointers) is
  replaced, both in the emulator and in the C, by the same fake answer (test values in the registers, arguments
  removed from the stack as the real function would, if it's known). It covers almost every function, but says nothing
  about the functions being called.

Results: `uguale` (same), `diversa` (different, with the first value that doesn't match), `nessun caso valido` (no valid
case: no random input takes the original all the way to the end, so the function stays unchecked) and
`non verificabile` (can't be checked, with the reason). The exit code is 1 if at least one is `diversa`.

To get an exact comparison, the bench compiles the translation with `-DX86_COME_QEMU` ("like QEMU"), which makes
`x86rt.h` imitate two approximations of the emulator (Unicorn comes from QEMU 5): transcendental functions computed in
`double`, and the x87 exception bits in the status word reduced to division by zero alone. Don't use that option in the
final program, which uses the real instructions.

### Checking the local registers

```
python3 confronta_x86.py GAME.EXE --tutte --locali [--effetti-x87 effects.txt] [--prove 30]
```

The normal translation is the reference, already checked against the emulator; `--locali` puts the one with local
registers next to it, both compiled, and tries them with the same inputs, one function at a time as with
`--isolate`. With no emulator a whole executable takes about a quarter of an hour.

- Calls to the outside get the same fake answer in both programs, which also moves the x87 stack as the real
  function would (otherwise the code after the call would make no sense).
- Only the occupied x87 registers count: above the top the normal translation leaves intermediate values, the one
  with locals doesn't.
- An input with which the reference stops doesn't count. If the reference stops on a bad address and the locals
  don't, it isn't an error: with local registers the compiler removes memory reads whose value isn't needed.
- Tiny functions stay called here (the fake answer replaces them): inlining is checked by running the whole
  program, see `WINFINTO_OROLOGIO=finto` in `sistemi/windows`.

## Results on Ultim@te Race Pro

Test of 2 December 2026 on `ULTIM@TE RACE PRO.EXE` (English rip version, about 357,500 instructions).

**Translation** (`statistiche`):

| | |
|---|---|
| Directly called functions | 3,435 |
| Fully translated | 3,415 (99.4%) |
| Distinct instructions translated | 258,701 (72% of the executable), 38,930 of them x87 |
| With calls to Windows / to computed destinations | 153 / 405 |
| With transcendental functions | 80 |

The 20 not translated: 6 from the software renderer (self-modifying code), 5 that save the x87 environment or use
`fxam` (C runtime), 4 with `cpuid` or `rdtsc`, and 5 with `enter`, `pushfd`, `pushaw`, `out` or `int`. The missing 28%
of the instructions is code never reached by a direct `call`: functions reached only through pointers (tables,
callbacks, the software renderer hooked through a table), plus padding and tables inside the code.

**Check** (`confronta_x86.py --tutte`, 25 cases per function, gcc `-O1`):

| | isolated | with the real calls |
|---|---|---|
| Same as the original | 2,917 | 1,084 |
| Different | 0 | 0 |
| No valid case | 494 | 157 |
| Can't be checked | 24 | 2,194 |
| Cases compared | 57,397 | 20,593 |
| Instructions in the matching functions | 209,059 | 120,537 (counted per chain) |

Checked in at least one of the two modes: 2,938 functions out of 3,435. The matching ones include 74 with
transcendental functions. A second run on 200 functions with `-O2` and another seed gave the same result.

Still not covered: the 494 with no valid cases (49,462 instructions: with random inputs these functions always end up
in unmapped memory or in very long loops, often because they call Windows with arguments that the fake answer doesn't
remove from the stack), and all the code reached only through pointers. In normal mode 1,844 functions can't be checked
because their chain contains a call to Windows (often just `malloc` and the like in the C runtime).

**Update for the executable on the CD** (10 March 1998): with `rdtsc`, `cpuid`, `in`/`out`, `pushaw`, `fxam` and the x87
environment, 3,433 functions out of 3,442 are translated (99.7%). `--tutte --puntatori` writes 4,319 of them (885 reached
only through pointers; 319,802 instructions, about 90% of the code) in 24 MB of C, which gcc `-O1` compiles in just over a
minute. The program translated this way really starts: see `sistemi/windows/`.

## What we learned

- The comparison with the emulator found the translator's only structural error by itself: functions with a piece of code
  at addresses lower than their entry started from the wrong piece.
- Transcendental functions (`fsin`, `fcos`, `fpatan`, `fyl2x`, `f2xm1`...) are where a port can drift from the original in
  the last bits: the emulator approximates them, and outside x86 the math library gives slightly different results from
  the x87. On x86, `x86rt.h` uses the original instructions.
- The Visual C++ runtime sets the x87 precision to 53 bits; Direct3D normally lowers it to 24. The generated C respects
  the control word that the program loads (`fldcw`), so the layer that replaces DirectX only has to do what the original did.
- `fnstsw ax` leaves the accumulated exception bits in `AL`. Code usually looks only at `AH`, but the value stays in the
  register. On x86 the translation reads them from the real x87.
- **`call [esp+n]`.** The destination of an indirect call has to be read before the return address is pushed: read
  afterwards, `call [esp+0x58]` gets the slot next to it (about twenty cases in the executable, one in the JPEG decoder).
  Comparing isolated functions didn't show it, because calls are fake there. The translated game found it by running.
- **Signaling NaNs.** When a real x87 loads a signaling NaN from memory (`fld dword`) it makes it quiet (`0x7f800001` becomes
  `0x7fc00001`); Unicorn, which comes from QEMU 5, leaves it as it is. Because of this a single function out of 3,442 was
  reported as `diversa` when the translation wasn't wrong (the NaN was born halfway through the function, from two
  overlapping writes in the test memory). The comparison now tolerates only this difference: one byte of memory that
  changes because of the quiet bit of a NaN, with the same exponent on both sides.
- Some C runtime functions use `fs:[0]` (Windows exception handling): `X.fs` has to point to a fake thread block.
