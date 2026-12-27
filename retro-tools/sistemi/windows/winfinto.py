#!/usr/bin/env python3
"""Windows finto per il primo avvio di un programma tradotto in C con cpu/x86/x86_a_c.py.

Prepara quello che serve per far partire, su Linux, il codice tradotto di un vecchio programma
Windows a 32 bit: ogni funzione di Windows che il programma importa diventa una funzione C che
registra la chiamata (nome, argomenti, risultato, da dove arriva) e la passa a una versione
scritta da noi, se c'è; altrimenti risponde 0 e nel registro compare come FINTA. Leggendo il
registro si vede fin dove arriva il programma e che cosa chiede per primo.

Uso:
    python3 winfinto.py elenco GIOCO.EXE [--sorgenti mio1.c mio2.c]
    python3 winfinto.py genera GIOCO.EXE -o importate.c
    python3 winfinto.py costruisci GIOCO.EXE -o CARTELLA [--ingressi indirizzi.txt] [mio1.c ...]
    python3 winfinto.py tabella CARTELLA_DEI_DEF [-o win32_argomenti.txt]
    python3 winfinto.py costruisci ... --codice-separato        (modo libreria: vedi README)
    python3 winfinto.py codice GIOCO.EXE libreria.json -o tradotto.so [--compilatore "zig cc"]

`costruisci` fa tutto: traduce il programma, genera le importate, compila e collega insieme a
winfinto.c, winfinto_base.c e ai file C del progetto, e lascia in CARTELLA l'eseguibile `avvio`:

    CARTELLA/avvio --cartella CARTELLA_DEL_GIOCO GIOCO.EXE

Dipendenze: per `elenco`, `genera` e `tabella` solo Python 3; per `costruisci` anche capstone
(pip install capstone) e gcc. L'eseguibile prodotto gira su Linux x86-64; con --windows su Windows
a 64 bit (mingw-w64), con --web nel browser (Emscripten: avvio.js e avvio.wasm, vedi il README).
"""
import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import time

QUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, QUI)
from pe import PE, ErrorePE  # noqa: E402
import interfacce_directx  # noqa: E402

TABELLA = os.path.join(QUI, 'win32_argomenti.txt')
SORGENTI_BASE = ('winfinto.c', 'winfinto_base.c', 'winfinto_finestre.c', 'winfinto_directx.c', 'winfinto_cd.c',
                 'winfinto_impostazioni.c', 'winfinto_importa.c')
OPZIONI_GCC = ['-fPIE', '-frounding-math', '-fno-strict-aliasing', '-w']


class ErroreWinfinto(Exception):
    pass


def leggi_tabella(percorso=None):
    """Restituisce (byte {(DLL, nome): byte o -1 per la convenzione C}, numeri {(DLL, n): nome}).
    Senza percorso legge tutti i file *_argomenti.txt accanto a questo script."""
    if percorso is None:
        byte, numeri = {}, {}
        for nome in sorted(os.listdir(QUI)):
            if nome.endswith('_argomenti.txt'):
                b, n = leggi_tabella(os.path.join(QUI, nome))
                byte.update(b)
                numeri.update(n)
        return byte, numeri
    byte, numeri = {}, {}
    with open(percorso) as f:
        for nriga, riga in enumerate(f, 1):
            p = [] if riga.lstrip().startswith('#') else riga.split()
            if not p:
                continue
            if len(p) == 3 and p[1].startswith('#'):
                numeri[(p[0].upper(), int(p[1][1:]))] = p[2]
            elif len(p) == 3:
                byte[(p[0].upper(), p[1])] = -1 if p[2] == 'c' else int(p[2])
            else:
                raise ErroreWinfinto('%s, riga %d: non capisco "%s"' % (percorso, nriga, riga.strip()))
    return byte, numeri


def _radice_dll(dll):
    return dll.rsplit('.', 1)[0].upper()


def _pulito(testo):
    return ''.join(c if c.isalnum() else '_' for c in testo)


def nome_c_importata(dll, nome):
    """Lo stesso nome che x86_a_c.py dà alla chiamata: imp_KERNEL32_GetVersion."""
    return 'imp_' + _pulito(_radice_dll(dll) + '_' + nome)


def importate(pe, tabella=None):
    """Elenco ordinato di dizionari: dll, nome (come nel PE), vero (nome della funzione),
    ordinale, byte (-1 C, -2 sconosciuto), c (nome della chiamata nel C tradotto), nostra
    (nome della funzione C che la realizza)."""
    byte, numeri = tabella or leggi_tabella()
    viste, elenco = set(), []
    for casella in sorted(pe.importate):
        dll, nome = pe.importate[casella]
        if (dll.upper(), nome) in viste:
            continue
        viste.add((dll.upper(), nome))
        radice = _radice_dll(dll)
        ordinale = int(nome[1:]) if nome.startswith('#') else 0
        vero = numeri.get((radice, ordinale), 'numero_%d' % ordinale) if ordinale else nome
        elenco.append({'dll': dll, 'nome': nome, 'vero': vero, 'ordinale': ordinale,
                       'byte': byte.get((radice, vero), -2),
                       'c': nome_c_importata(dll, nome),
                       'nostra': 'win_%s_%s' % (_pulito(radice), _pulito(vero))})
    return elenco


_WIN = re.compile(r'^\s*WIN(?:_BASE)?\(\s*(\w+)\s*,\s*(\w+)\s*\)', re.M)


def realizzate(sorgenti):
    """Le funzioni scritte con WIN(...) o WIN_BASE(...) nei file dati: {nome C: file}."""
    trovate = {}
    for s in sorgenti:
        with open(s, errors='replace') as f:
            for m in _WIN.finditer(f.read()):
                trovate.setdefault('win_%s_%s' % (m.group(1), m.group(2)), os.path.basename(s))
    return trovate


def genera_c(pe, nome_origine='', tabella=None, librerie=()):
    """Il file C delle importate: tabella win_importate e una funzione imp_... per ognuna.
    librerie: nomi (senza .DLL) di librerie che il programma carica a richiesta con LoadLibrary e
    GetProcAddress: tutte le loro funzioni note alla tabella diventano disponibili (e finte)."""
    tabella = tabella or leggi_tabella()
    elenco = importate(pe, tabella)
    out = ['/* Prodotto da winfinto.py (retro-tools)%s. Non modificare a mano. */' %
           (' da ' + nome_origine if nome_origine else ''),
           '#include "winfinto.h"', '']
    for f in elenco:
        out.append('uint32_t %s(uint32_t *a) __attribute__((weak));' % f['nostra'])
    out += ['', 'win_importata win_importate[] = {']
    for f in elenco:
        out.append('    { "%s", "%s", %d, %d, %s, 0 },' % (f['dll'], f['vero'], f['ordinale'], f['byte'], f['nostra']))
    out += ['};', 'int win_n_importate = %d;' % len(elenco), '']
    for n, f in enumerate(elenco):
        out.append('void %s(void) { win_chiama_importata(%d); }' % (f['c'], n))
    # Interfacce DirectX: per ogni metodo il numero di argomenti e la nostra versione, se c'è
    # (scritta con WIN(IDirectDraw, CreateSurface): a[0] è l'oggetto, a[1] il primo argomento).
    out += ['', '/* Interfacce di DirectX: oggetti finti creati con win_crea_oggetto(). */']
    nomi = sorted(interfacce_directx.INTERFACCE)
    for i in nomi:
        for m in interfacce_directx.INTERFACCE[i]:
            out.append('uint32_t win_%s_%s(uint32_t *a) __attribute__((weak));' % (i, m))
    for i in nomi:
        arg = interfacce_directx.ARGOMENTI.get(i)
        out.append('static const win_metodo metodi_%s[] = {' % i)
        for k, m in enumerate(interfacce_directx.INTERFACCE[i]):
            out.append('    { "%s", %d, win_%s_%s },' % (m, 4 * (arg[k] + 1) if arg else -2, i, m))
        out.append('};')
    out.append('const win_interfaccia win_interfacce[] = {')
    for i in nomi:
        out.append('    { "%s", metodi_%s, %d },' % (i, i, len(interfacce_directx.INTERFACCE[i])))
    out += ['};', 'const int win_n_interfacce = %d;' % len(nomi)]
    out += ['', '/* Librerie caricate a richiesta (LoadLibrary e GetProcAddress). */']
    richieste = []
    for lib in librerie:
        lib = _radice_dll(lib)
        sue = sorted((nome, b) for (dll, nome), b in tabella[0].items() if dll == lib)
        if not sue:
            raise ErroreWinfinto('nessuna funzione di %s nelle tabelle *_argomenti.txt' % lib)
        richieste += [(lib, nome, b) for nome, b in sue]
    for lib, nome, b in richieste:
        out.append('uint32_t win_%s_%s(uint32_t *a) __attribute__((weak));' % (_pulito(lib), _pulito(nome)))
    out.append('const win_importata win_a_richiesta[] = {')
    for lib, nome, b in richieste:
        out.append('    { "%s.DLL", "%s", 0, %d, win_%s_%s, 0 },' % (lib, nome, b, _pulito(lib), _pulito(nome)))
    out += ['    { 0, 0, 0, 0, 0, 0 }', '};', 'const int win_n_a_richiesta = %d;' % len(richieste)]
    return '\n'.join(out) + '\n'


def genera_tabella(cartella, librerie=None):
    """Ricava la tabella dai file .def di mingw-w64 (cartella mingw-w64-crt/lib32)."""
    librerie = librerie or ['kernel32', 'user32', 'gdi32', 'advapi32', 'winmm', 'ddraw', 'dsound', 'dinput',
                            'dplayx', 'ole32', 'wsock32', 'shell32', 'comdlg32', 'version', 'comctl32',
                            'msacm32', 'avifil32', 'imagehlp', 'winspool']
    out = ['# Funzioni delle librerie di Windows a 32 bit: quanti byte di argomenti tolgono dallo stack.',
           '# Formato: LIBRERIA NOME BYTE   (BYTE = c: convenzione C, gli argomenti li toglie chi chiama)',
           '# Le righe "LIBRERIA #N NOME" danno il nome delle funzioni importate per numero.',
           '# Ricavato dai file .def di mingw-w64 (mingw-w64-crt/lib32), dove il nome porta il suffisso @byte.',
           '# Si rigenera con: python3 winfinto.py tabella CARTELLA_DEI_DEF',
           'DPLAYX #1 DirectPlayCreate', 'DPLAYX #2 DirectPlayEnumerateA',
           'DSOUND #1 DirectSoundCreate', 'DSOUND #2 DirectSoundEnumerateA']
    quante = 0
    for lib in librerie:
        percorso = os.path.join(cartella, lib + '.def')
        if not os.path.exists(percorso):
            continue
        viste = set()
        with open(percorso, errors='replace') as f:
            for riga in f:
                riga = riga.split(';')[0].strip()
                if not riga or riga.startswith(('LIBRARY', 'EXPORTS', '#')) or ' DATA' in riga:
                    continue
                m = re.match(r'^([A-Za-z_][A-Za-z0-9_]*)(@(\d+))?$', riga.split()[0].split('==')[0])
                if not m or m.group(1) in viste:
                    continue
                viste.add(m.group(1))
                out.append('%s %s %s' % (lib.upper(), m.group(1), m.group(3) or 'c'))
                quante += 1
    if not quante:
        raise ErroreWinfinto('nessun file .def utile in %s (serve la cartella mingw-w64-crt/lib32 di mingw-w64)' % cartella)
    return '\n'.join(out) + '\n', quante


def _esegui(comando, cosa):
    r = subprocess.run(comando, capture_output=True, text=True)
    if r.returncode:
        raise ErroreWinfinto('%s non riuscita:\n%s' % (cosa, (r.stderr or r.stdout).strip()[-3000:]))


def _impronta(*pezzi):
    h = hashlib.sha1()
    for p in pezzi:
        h.update(p if isinstance(p, bytes) else str(p).encode())
    return h.hexdigest()


FONT_MENU = os.path.join(QUI, '..', '..', 'font', 'dejavu-sans-bold-11.txt')


def genera_carattere(percorso=FONT_MENU):
    """Il carattere del menu iniziale in C (codici 32-255), dal font bitmap di font/."""
    sys.path.insert(0, os.path.join(QUI, '..', '..', 'font'))
    from font import Font
    f = Font(percorso)
    out = ['/* Prodotto da winfinto.py dal font %s (%s). Non modificare a mano. */' % (os.path.basename(percorso), f.licenza),
           '#include <stdint.h>',
           'const int win_car_altezza = %d, win_car_base = %d;' % (f.altezza, f.linea_base),
           '/* per ogni codice da 32 a 255: avanzamento, spostamento a sinistra, righe (bit 0 = colonna di sinistra) */',
           'const struct { int8_t avanza, sinistra; uint32_t righe[%d]; } win_car_glifi[224] = {' % f.altezza]
    for cp in range(32, 256):
        g = f.glifi.get(cp) or f.glifi.get(ord('?'))
        righe = [sum(1 << x for x in range(min(len(r), 32)) if r[x] == '#') for r in g.righe]
        out.append('    { %d, %d, { %s } },   /* %s */' % (g.avanz, g.sinistra, ', '.join('0x%x' % r for r in righe),
                                                        'U+%04X' % cp))
    out.append('};')
    return '\n'.join(out) + '\n'


_RISCRITTA = re.compile(r'^\s*void\s+f_([0-9a-fA-F]{6})\s*\(\s*void\s*\)\s*\{', re.M)


def funzioni_riscritte(sorgenti):
    """Indirizzi delle funzioni del programma che i file C del progetto scrivono a mano (void f_XXXXXX(void) { ...)."""
    trovate = set()
    for nome in sorgenti:
        with open(nome, encoding='utf-8', errors='replace') as f:
            trovate |= {int(m, 16) for m in _RISCRITTA.findall(f.read())}
    return trovate


def _senza_commenti(testo):
    """Toglie i commenti dal C (lasciando le stringhe come sono) e mette uno spazio al loro posto."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|/\*.*?\*/|//[^\n]*',
                  lambda m: m.group(0) if m.group(0).startswith('"') else ' ' + '\n' * m.group(0).count('\n'),
                  testo, flags=re.S)


def scrivi_deboli(file_c, uscita):
    """Per Windows: deboli.h dice, per ogni funzione predefinita (WIN_DEBOLE, WIN_BASE e le macro
    fatte con WIN_BASE, come GLIDE(...)), se un altro file la sostituisce (allora resta debole) o no
    (funzione normale: il linker di mingw non trova una debole da un altro file)."""
    # senza i commenti: un nome citato in un commento prima di una funzione sembrerebbe una sua definizione
    testi = {f: _senza_commenti(open(f, encoding='utf-8', errors='replace').read()) for f in file_c}
    dove = {}                                       # nome -> file che ha la predefinita
    for f, t in testi.items():
        nomi = set(re.findall(r'WIN_DEBOLE\((\w+)\)', t))
        nomi |= {'win_%s_%s' % m for m in re.findall(r'\bWIN_BASE\(\s*(\w+)\s*,\s*(\w+)\s*\)', t)}
        for macro, dll in re.findall(r'#define\s+(\w+)\(\s*nome\s*\)\s+WIN_BASE\(\s*(\w+)\s*,\s*nome\s*\)', t):
            nomi |= {'win_%s_%s' % (dll, n) for n in re.findall(r'^\s*%s\(\s*(\w+)\s*\)' % macro, t, re.M)}
        nomi -= {'nome', 'win_dll_nome'}
        for n in nomi:
            dove.setdefault(n, f)
    sostituite = set()
    for f, t in testi.items():
        definite = {'win_%s_%s' % m for m in re.findall(r'\bWIN\(\s*(\w+)\s*,\s*(\w+)\s*\)\s*\{', t)}
        for n, origine in dove.items():
            if origine == f:
                continue
            if n in definite or re.search(r'^[^\n;#]*\b%s\s*\([^;{]*\)\s*\{' % re.escape(n), t, re.M):
                sostituite.add(n)
    with open(uscita, 'w') as f:
        f.write('/* Prodotto da winfinto.py: funzioni predefinite sostituite (deboli) e no. Non modificare a mano. */\n')
        for n in sorted(dove):
            f.write('#define WIN_DEBOLE_%s%s\n' % (n, ' __attribute__((weak))' if n in sostituite else ''))
    return sostituite


# Nel browser (--web): la memoria del programma tradotto sta sotto questo indirizzo (WEB_FINE_ZONE
# in winfinto_os.h), il nostro codice C sopra.
WEB_FINE_ZONE = 0x24000000
OPZIONI_WEB = ['-sJSPI', '-sALLOW_MEMORY_GROWTH=1', '-sINITIAL_MEMORY=640MB', '-sMAXIMUM_MEMORY=2GB',
               '-sGLOBAL_BASE=%d' % WEB_FINE_ZONE, '-sSTACK_SIZE=8MB', '-sMIN_WEBGL_VERSION=2', '-sMAX_WEBGL_VERSION=2',
               '-sFORCE_FILESYSTEM=1', '-sINVOKE_RUN=0', '-sEXIT_RUNTIME=1', '-sENVIRONMENT=web',
               '-sEXPORTED_RUNTIME_METHODS=FS,callMain,ccall,HEAPU8', '-lidbfs.js']


def costruisci(exe, cartella, sorgenti=(), ingressi=None, puntatori=True, ottimizza='-O1', escludi=(), dice=print,
               librerie=(), sdl=False, glide=False, sdl_statica=None, windows=False, risorse=None, web=False, opzioni_web=None,
               registri=False, memoria_spostata=False, libreria=False, locali=False, effetti=None, gl1=False):
    """Traduce, genera, compila e collega. Restituisce il percorso dell'eseguibile `avvio`
    (`avvio.exe` con windows=True: compilato con mingw-w64 per Windows a 64 bit; `avvio.js` con
    web=True: compilato con Emscripten per il browser, con accanto avvio.wasm).
    Con libreria=True il codice tradotto non entra in `avvio`: va in una libreria a parte
    (tradotto.so o tradotto.dll, fatta anche qui con costruisci_libreria) e accanto c'è
    libreria.json, con quello che serve per rifarla altrove dalla stessa copia del programma."""
    sys.path.insert(0, os.path.join(QUI, '..', '..', 'cpu', 'x86'))
    import x86_a_c
    os.makedirs(cartella, exist_ok=True)
    pe = PE.apri(exe)
    x86 = os.path.join(QUI, '..', '..', 'cpu', 'x86')
    if web:
        compilatore = os.environ.get('EMCC', 'emcc')
        if not shutil.which(compilatore):
            raise ErroreWinfinto('manca %s (Emscripten): vedi il README, "Versione per il browser"' % compilatore)
        if ottimizza == '-O1':
            ottimizza = '-O2'
        comuni = [compilatore, ottimizza] + [o for o in OPZIONI_GCC if o not in ('-fPIE', '-frounding-math')] + [
            '-sUSE_SDL=2', '-I', x86, '-I', QUI]
    elif windows:
        compilatore = os.environ.get('MINGW_GCC', 'x86_64-w64-mingw32-gcc')
        if not shutil.which(compilatore):
            raise ErroreWinfinto('manca %s (mingw-w64). Su Debian, Ubuntu e Mint: sudo apt install mingw-w64' % compilatore)
        comuni = [compilatore, ottimizza] + [o for o in OPZIONI_GCC if o != '-fPIE'] + [
            '-D_FILE_OFFSET_BITS=64', '-I', x86, '-I', QUI]
    else:
        comuni = ['gcc', ottimizza] + OPZIONI_GCC + ['-I', x86, '-I', QUI]
    if memoria_spostata:
        comuni.append('-DX86_MEM_SPOSTATA')
    if gl1:
        if web or windows:
            raise ErroreWinfinto('--gl1 non va con --web né con --windows')
        comuni.append('-DWINFINTO_GL1')
    if locali and (libreria or registri):
        raise ErroreWinfinto('--locali non va con --codice-separato né con --controlla-registri')
    if libreria:
        if web or registri:
            raise ErroreWinfinto('il modo libreria non va con --web né con --controlla-registri')
        comuni.append('-DX86_CPU_ESTERNA')
        oggetti_tradotti, c_ponte = [], os.path.join(cartella, 'ponte_programma.c')
        riscritte = funzioni_riscritte(sorgenti)
        altri = x86_a_c.leggi_ingressi(ingressi) if ingressi else []
        dice('Traduco (modo libreria)...')
        fatte, fallite = x86_a_c.traduci_programma(pe, escludi, altri, puntatori)
        d = {'formato': 1, 'sistema': 'windows' if windows else 'linux', 'spostata': bool(memoria_spostata),
             'eseguibile': os.path.basename(exe), 'eseguibile_sha1': sha1_file(exe), 'puntatori': bool(puntatori),
             'escludi': [list(e) for e in escludi], 'ingressi': altri, 'riscritte': sorted(riscritte), 'ottimizza': ottimizza}
        d['impronta'] = x86_a_c.elenchi_libreria(fatte, d['riscritte'], _opzioni_libreria(d))[4]
        with open(os.path.join(cartella, 'libreria.json'), 'w') as f:
            json.dump(d, f, indent=1)
        with open(c_ponte, 'w') as f:
            f.write(x86_a_c.scrivi_ponte_programma(fatte, sostituibili=d['riscritte'], opzioni=_opzioni_libreria(d)))
        dice('Tradotte %d funzioni; impronta della libreria %s.' % (len(fatte), d['impronta']))
        uscita_lib = os.path.join(cartella, NOME_LIBRERIA[d['sistema']])
        costruisci_libreria(exe, d, uscita_lib, cartella=os.path.join(cartella, 'libreria-c'), dice=dice, fatte=fatte)

    # 1. traduzione (rifatta solo se cambiano l'eseguibile, gli ingressi, il traduttore o le
    #    funzioni del gioco che il progetto riscrive)
    altri = x86_a_c.leggi_ingressi(ingressi) if ingressi else []
    riscritte = funzioni_riscritte(sorgenti)
    with open(exe, 'rb') as f, open(x86_a_c.__file__, 'rb') as g, open(os.path.join(x86, 'x86rt.h'), 'rb') as h:
        impronta = _impronta(f.read(), g.read(), h.read(), altri, puntatori, ottimizza, escludi, sorted(riscritte),
                             'web' if web else 'windows' if windows else 'linux', 'registri' if registri else '',
                             'spostata' if memoria_spostata else '', *(['locali', open(effetti).read() if effetti else ''] if locali else []))
    c_tradotto, o_tradotto = os.path.join(cartella, 'tradotto.c'), os.path.join(cartella, 'tradotto.o')
    segno = os.path.join(cartella, 'tradotto.impronta')
    fatta = os.path.exists(o_tradotto) and os.path.exists(segno) and open(segno).read() == impronta
    if libreria:
        pass
    elif not fatta:
        tr = x86_a_c.Traduttore(pe, escludi)
        tr.locali = locali
        tr.non_in_linea = set(riscritte)
        if effetti:
            tr.effetti_noti = x86_a_c.leggi_effetti(effetti)
        partenze = [pe.base + pe.ingresso_rva] + sorted(tr.bersagli_di_chiamata()) + altri
        if puntatori:
            partenze += tr.puntatori_al_codice()
        fatte, fallite = tr.traduci_tutte(partenze, chiusura=True)
        with open(c_tradotto, 'w') as f:
            f.write(x86_a_c.scrivi_c(fatte, os.path.basename(exe), segnaposto=True, sostituibili=riscritte,
                                     registri=registri, locali=locali))
        mancanti = set()
        for fz, _ in fatte.values():
            mancanti |= fz.chiamate
        mancanti = sorted(a for a in mancanti if a in fallite)
        with open(os.path.join(cartella, 'non_tradotte.txt'), 'w') as f:
            for a in mancanti:
                f.write('0x%06x  %s\n' % (a, fallite[a]))
        dice('Tradotte %d funzioni; %d chiamate ma non tradotte (elenco in non_tradotte.txt).' % (len(fatte), len(mancanti)))
        dice('Compilo il C tradotto (qualche minuto)...')
        _esegui(comuni + ['-c', c_tradotto, '-o', o_tradotto], 'La compilazione del C tradotto')
        if riscritte & set(fatte):
            dice('Funzioni del programma riscritte dal progetto: %s.' % ', '.join('f_%06x' % a for a in sorted(riscritte & set(fatte))))
        with open(segno, 'w') as f:
            f.write(impronta)
    else:
        dice('Traduzione già fatta e invariata: riuso tradotto.o.')
    if not libreria:
        oggetti_tradotti, c_ponte = [o_tradotto], None

    # 2. importate e collegamento
    if glide:                                       # Glide su OpenGL: serve anche la finestra vera
        sdl = True
        if not any(_radice_dll(lib) == 'GLIDE2X' for lib in librerie) and not any(
                _radice_dll(f['dll']) == 'GLIDE2X' for f in importate(pe)):
            librerie = list(librerie) + ['GLIDE2X']
    c_importate = os.path.join(cartella, 'importate.c')
    with open(c_importate, 'w') as f:
        f.write(genera_c(pe, os.path.basename(exe), librerie=librerie))
    avvio = os.path.join(cartella, 'avvio.js' if web else 'avvio.exe' if windows else 'avvio')
    tutti = [os.path.join(QUI, s) for s in SORGENTI_BASE] + [c_importate] + list(sorgenti) + ([c_ponte] if c_ponte else [])
    if windows:
        tutti.append(os.path.join(QUI, 'winfinto_win32.c'))
    if web:
        tutti.append(os.path.join(QUI, 'winfinto_web.c'))
    opzioni_sdl = []
    if sdl and web:                                 # SDL2 di Emscripten, OpenGL ES 3 (WebGL 2)
        tutti += [os.path.join(QUI, 'winfinto_sdl.c'), os.path.join(QUI, 'winfinto_menu.c'), os.path.join(QUI, 'winfinto_gles.c')]
        c_carattere = os.path.join(cartella, 'carattere.c')
        with open(c_carattere, 'w') as f:
            f.write(genera_carattere())
        tutti.append(c_carattere)
        if glide:
            tutti.append(os.path.join(QUI, 'winfinto_glide.c'))
    elif sdl:                                       # schermo, tastiera e suono veri
        try:
            r = subprocess.run([sdl_statica or 'sdl2-config', '--cflags', '--static-libs' if sdl_statica else '--libs'],
                               capture_output=True, text=True)
        except OSError:
            r = None
        if r is None or r.returncode:
            if sdl_statica:
                raise ErroreWinfinto('non riesco a usare %s (deve essere lo sdl2-config di una SDL2 compilata statica)' % sdl_statica)
            raise ErroreWinfinto('SDL2 non trovata (manca sdl2-config). Su Debian, Ubuntu e Mint: sudo apt install libsdl2-dev')
        opzioni_sdl = r.stdout.split()
        if windows:                                 # il main è nostro (winfinto_win32.c ha WinMain)
            opzioni_sdl = [o for o in opzioni_sdl if o != '-lSDL2main'] + ['-lopengl32']
        else:
            opzioni_sdl += ['-lGL']
        tutti.append(os.path.join(QUI, 'winfinto_sdl.c'))
        tutti.append(os.path.join(QUI, 'winfinto_menu.c'))
        c_carattere = os.path.join(cartella, 'carattere.c')
        with open(c_carattere, 'w') as f:
            f.write(genera_carattere())
        tutti.append(c_carattere)
        if glide:
            tutti.append(os.path.join(QUI, 'winfinto_glide.c'))
    if web:
        _esegui(comuni + oggetti_tradotti + tutti + ['-o', avvio] + OPZIONI_WEB + list(opzioni_web or []), 'La compilazione')
    elif windows:
        deboli = os.path.join(cartella, 'deboli.h')
        scrivi_deboli(tutti, deboli)
        oggetti = []
        if risorse:                                 # icona e dati dell'eseguibile (.rc)
            o_risorse = os.path.join(cartella, 'risorse.o')
            windres = os.environ.get('MINGW_WINDRES', 'x86_64-w64-mingw32-windres')
            _esegui([windres, risorse, '-O', 'coff', '-o', o_risorse], 'La compilazione delle risorse')
            oggetti.append(o_risorse)
        _esegui(comuni + ['-include', deboli, '-g'] + oggetti_tradotti + tutti + oggetti + ['-o', avvio, '-static'] + opzioni_sdl
                + ['-lm', '-lpthread'], 'La compilazione')
    else:
        if sdl_statica and platform.machine() == 'x86_64':      # da distribuire: anche su glibc più vecchie
            o_glibc = os.path.join(cartella, 'glibc.o')
            _esegui(['gcc', '-O2', '-fPIE', '-fno-builtin', '-c', os.path.join(QUI, 'winfinto_glibc.c'), '-o', o_glibc],
                    'La compilazione di winfinto_glibc.c')
            tutti.append(o_glibc)
        _esegui(comuni + ['-g', '-pie', '-rdynamic'] + oggetti_tradotti + tutti + ['-o', avvio, '-lm'] + opzioni_sdl
                + (['-ldl'] if libreria else []), 'La compilazione')
    nostre = realizzate([os.path.join(QUI, s) for s in SORGENTI_BASE] + list(sorgenti))
    elenco = importate(pe)
    dice('Funzioni di Windows importate: %d, di cui %d con una nostra versione.' % (
        len(elenco), sum(1 for f in elenco if f['nostra'] in nostre)))
    dice('Pronto: %s' % avvio)
    return avvio


# --- Modo libreria (vedi x86_a_c.py, "Modo libreria") -----------------------------------------
# costruisci(..., libreria=True) fa il programma SENZA il codice tradotto, più il descrittore
# libreria.json; costruisci_libreria() fa la libreria con il codice tradotto (anche sul computer
# di chi gioca, con un altro compilatore, per esempio zig: vedi prepara.py).

NOME_LIBRERIA = {'linux': 'tradotto.so', 'windows': 'tradotto.dll'}
BERSAGLIO_ZIG = {'linux': 'x86_64-linux-gnu.2.34', 'windows': 'x86_64-windows-gnu'}


def _opzioni_libreria(d):
    return ('spostata ' if d.get('spostata') else '') + d['sistema']


def sha1_file(percorso):
    h = hashlib.sha1()
    with open(percorso, 'rb') as f:
        for pezzo in iter(lambda: f.read(1 << 20), b''):
            h.update(pezzo)
    return h.hexdigest()


def compila_parti(compilatore, opzioni, sorgenti, oggetti, lavori=None, avanzamento=None):
    """Compila i file C in parallelo (al massimo `lavori` alla volta); avanzamento(fatti, totale)."""
    lavori = max(1, lavori or os.cpu_count() or 1)
    attesa, in_corso, fatti = list(zip(sorgenti, oggetti)), [], 0
    try:
        while attesa or in_corso:
            while attesa and len(in_corso) < lavori:
                s, o = attesa.pop(0)
                p = subprocess.Popen(compilatore + opzioni + ['-c', s, '-o', o], stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT, text=True)
                in_corso.append((p, s))
            for p, s in list(in_corso):
                if p.poll() is None:
                    continue
                uscita = p.stdout.read()
                in_corso.remove((p, s))
                if p.returncode:
                    raise ErroreWinfinto('la compilazione di %s non è riuscita:\n%s' % (os.path.basename(s), uscita.strip()[-3000:]))
                fatti += 1
                if avanzamento:
                    avanzamento(fatti, len(sorgenti))
            if in_corso:
                time.sleep(0.05)
    finally:
        for p, _ in in_corso:
            p.kill()


def costruisci_libreria(exe, descrittore, uscita, compilatore=None, cartella=None, parti=None, lavori=None,
                        dice=print, avanzamento=None, intestazioni=None, fatte=None):
    """Traduce `exe` come dice il descrittore (dict o percorso di libreria.json, scritto da
    costruisci(..., libreria=True)) e compila la libreria `uscita` (.so o .dll). compilatore: lista,
    per esempio ['zig', 'cc'] (con zig si aggiunge da solo il bersaglio giusto); se manca, gcc (o
    mingw-w64 per Windows). avanzamento(frazione, testo) da 0 a 1. Solleva ErroreCopia se l'eseguibile
    non è quello giusto."""
    if isinstance(descrittore, str):
        with open(descrittore) as f:
            descrittore = json.load(f)
    d = descrittore
    sistema = d['sistema']
    if compilatore is None:
        compilatore = [os.environ.get('MINGW_GCC', 'x86_64-w64-mingw32-gcc')] if sistema == 'windows' else ['gcc']
    a = avanzamento or (lambda f, t: None)
    a(0.0, 'Checking the game executable')
    if sha1_file(exe) != d['eseguibile_sha1']:
        raise ErroreCopia('the game executable is not the expected version')
    sys.path.insert(0, os.path.join(QUI, '..', '..', 'cpu', 'x86'))
    import x86_a_c
    pe = PE.apri(exe)
    a(0.02, 'Translating the game code')
    if fatte is None:
        fatte, _ = x86_a_c.traduci_programma(pe, [tuple(e) for e in d.get('escludi', [])], d.get('ingressi', []),
                                             d.get('puntatori', True))
    parti = parti or min(16, max(1, 2 * (lavori or os.cpu_count() or 1)))
    file, impronta = x86_a_c.scrivi_libreria(fatte, os.path.basename(exe), sostituibili=d.get('riscritte', []),
                                             parti=parti, opzioni=_opzioni_libreria(d))
    if impronta != d['impronta']:
        raise ErroreWinfinto('la traduzione non è uguale a quella del programma (impronta %s invece di %s): '
                             'traduttore o eseguibile diversi' % (impronta, d['impronta']))
    a(0.25, 'Compiling the game code')
    import tempfile
    tmp = cartella or tempfile.mkdtemp(prefix='libreria_')
    os.makedirs(tmp, exist_ok=True)
    intestazioni = intestazioni or os.path.join(QUI, '..', '..', 'cpu', 'x86')
    sorgenti, oggetti = [], []
    for nome, testo in sorted(file.items()):
        s = os.path.join(tmp, nome)
        with open(s, 'w') as f:
            f.write(testo)
        sorgenti.append(s)
        oggetti.append(s[:-2] + '.o')
    zig = any(os.path.basename(c).startswith('zig') for c in compilatore[:2])
    bersaglio = ['-target', BERSAGLIO_ZIG[sistema]] if zig else []
    opzioni = bersaglio + [d.get('ottimizza', '-O1'), '-fvisibility=hidden', '-frounding-math', '-fno-strict-aliasing',
                           '-fno-stack-protector', '-w', '-I', intestazioni]
    if sistema != 'windows':
        opzioni.append('-fPIC')
    if d.get('spostata'):
        opzioni.append('-DX86_MEM_SPOSTATA')
    # le parti grandi prima: finiscono insieme alle altre
    ordine = sorted(range(len(sorgenti)), key=lambda i: -os.path.getsize(sorgenti[i]))
    compila_parti(compilatore, opzioni, [sorgenti[i] for i in ordine], [oggetti[i] for i in ordine], lavori,
                  lambda n, t: a(0.25 + 0.7 * n / t, 'Compiling the game code (%d/%d)' % (n, t)))
    a(0.96, 'Linking')
    temporaneo = uscita + '.nuova'
    _esegui(compilatore + bersaglio + ['-shared', '-s', '-o', temporaneo] + oggetti + (['-lm'] if sistema != 'windows' else []),
            'Il collegamento della libreria')
    os.replace(temporaneo, uscita)
    if not cartella:
        shutil.rmtree(tmp, ignore_errors=True)
    a(1.0, 'Done')
    dice('Libreria pronta: %s (%d funzioni, impronta %s)' % (uscita, len(fatte), impronta))
    return uscita


class ErroreCopia(Exception):
    """La copia del gioco data non è quella attesa (per un launcher: wrong-input)."""


def main():
    ap = argparse.ArgumentParser(
        description='Windows finto per il primo avvio di un programma tradotto in C con x86_a_c.py: '
                    'genera le funzioni importate che registrano le chiamate e costruisce l\'eseguibile di prova.')
    sub = ap.add_subparsers(dest='comando')
    a = sub.add_parser('elenco', help='le funzioni di Windows importate, con gli argomenti e chi le realizza')
    a.add_argument('file')
    a.add_argument('--sorgenti', nargs='*', default=[], metavar='FILE.c', help='file C del progetto con le sue WIN(...)')
    b = sub.add_parser('genera', help='scrive il file C delle funzioni importate')
    b.add_argument('file')
    b.add_argument('-o', '--uscita', help='file C da scrivere (altrimenti sullo schermo)')
    b.add_argument('--libreria', action='append', default=[], metavar='NOME',
                   help='libreria che il programma carica a richiesta, per esempio GLIDE2X (ripetibile)')
    c = sub.add_parser('costruisci', help='traduce, genera, compila e collega: lascia l\'eseguibile avvio')
    c.add_argument('file')
    c.add_argument('sorgenti', nargs='*', metavar='FILE.c', help='file C del progetto (le sue WIN(...), le funzioni scritte a mano)')
    c.add_argument('-o', '--uscita', required=True, metavar='CARTELLA', help='cartella di lavoro')
    c.add_argument('--ingressi', metavar='FILE', help='altri indirizzi d\'ingresso da tradurre, uno per riga')
    c.add_argument('--libreria', action='append', default=[], metavar='NOME',
                   help='libreria che il programma carica a richiesta, per esempio GLIDE2X (ripetibile)')
    c.add_argument('--sdl', action='store_true',
                   help='schermo, tastiera, mouse e suono veri con SDL2 (serve libsdl2-dev)')
    c.add_argument('--sdl-statica', metavar='SDL2_CONFIG',
                   help='collega dentro l\'eseguibile una SDL2 statica: il suo sdl2-config (per distribuire il programma '
                        'senza chiedere SDL2 a chi lo usa; vedi README)')
    c.add_argument('--windows', action='store_true',
                   help='compila per Windows a 64 bit con mingw-w64 (avvio.exe); con SDL serve --sdl-statica con lo '
                        'sdl2-config della SDL2 per mingw (pacchetto SDL2-devel-...-mingw)')
    c.add_argument('--web', action='store_true',
                   help='compila per il browser con Emscripten (avvio.js e avvio.wasm, WebGL 2, JSPI); vedi il README')
    c.add_argument('--opzione-web', action='append', default=[], metavar='OPZIONE',
                   help='con --web: altra opzione per il collegamento con emcc, per esempio --opzione-web=--preload-file=... (ripetibile)')
    c.add_argument('--risorse', metavar='FILE.rc', help='con --windows: risorse da mettere nell\'eseguibile (icona...)')
    c.add_argument('--glide', action='store_true',
                   help='Glide 2 (schede 3dfx) su OpenGL; comprende --sdl (serve anche libgl-dev)')
    c.add_argument('--gl1', action='store_true',
                   help='strati grafici per OpenGL 1.x senza shader (driver a funzioni fisse, come Pinedra GPU sul MiSTer): '
                        'vedi "OpenGL 1.x senza shader" nel README')
    c.add_argument('--senza-puntatori', action='store_true', help='non cercare le funzioni raggiunte solo tramite puntatore')
    c.add_argument('--locali', action='store_true',
                   help='registri e stack x87 in variabili locali delle funzioni tradotte: codice più veloce, '
                        'soprattutto su ARM e nel browser (vedi cpu/x86, "Registri locali")')
    c.add_argument('--effetti-x87', metavar='FILE',
                   help='con --locali: di quanto spostano lo stack x87 le funzioni che il traduttore non capisce da solo '
                        '(righe "0x4f3a0a -1"); se una manca, il programma si ferma e dice quale chiamata guardare')
    c.add_argument('--controlla-registri', action='store_true',
                   help='per la diagnosi: scrive nel registro le funzioni del programma che tornano con EBX, ESI, '
                        'EDI o EBP cambiati (righe "REGISTRI:"); il programma va un po\' più lento')
    c.add_argument('--memoria-spostata', action='store_true',
                   help='la memoria del programma non agli indirizzi originali ma in un posto libero scelto all\'avvio '
                        '(base più indirizzo): per quando lì c\'è già altro, per esempio sotto Proton; un po\' più lento')
    c.add_argument('--ottimizza', default='-O1', help='opzione di gcc, da scrivere con l\'uguale: --ottimizza=-O2 (predefinita -O1)')
    c.add_argument('--codice-separato', action='store_true',
                   help='modo libreria: il codice tradotto va in una libreria a parte (tradotto.so/.dll) che il programma carica '
                        'all\'avvio; accanto, libreria.json per rifarla altrove con il comando codice (vedi README)')
    lb = sub.add_parser('codice', help='fa la libreria del codice tradotto (modo libreria) da una copia del programma')
    lb.add_argument('file', help='l\'eseguibile Windows del programma (lo stesso usato per costruire)')
    lb.add_argument('descrittore', help='libreria.json scritto da costruisci --codice-separato')
    lb.add_argument('-o', '--uscita', required=True, help='la libreria da scrivere (tradotto.so o tradotto.dll)')
    lb.add_argument('--compilatore', default=None,
                    help='il compilatore C, per esempio "zig cc" (predefinito: gcc, o mingw-w64 per Windows)')
    lb.add_argument('--lavori', type=int, help='compilazioni in parallelo (predefinito: quanti processori)')
    lb.add_argument('--cartella', help='dove lasciare il C e gli oggetti (se manca: una cartella temporanea, poi cancellata)')
    d = sub.add_parser('tabella', help='rifà win32_argomenti.txt dai file .def di mingw-w64')
    d.add_argument('cartella', help='la cartella mingw-w64-crt/lib32 dei sorgenti di mingw-w64')
    d.add_argument('-o', '--uscita', default=TABELLA, help='file da scrivere (predefinito: quello accanto a questo script)')
    # I file C si possono scrivere anche dopo le opzioni: prima di Python 3.12 argparse non li
    # accetta da solo, quando sono separati dal nome dell'eseguibile.
    args, resto = ap.parse_known_args()
    if resto and (args.comando != 'costruisci' or any(r.startswith('-') for r in resto)):
        ap.error('argomenti non riconosciuti: ' + ' '.join(resto))
    if resto:
        args.sorgenti = list(args.sorgenti) + resto
    if not args.comando:
        ap.print_help()
        return 1
    try:
        if args.comando == 'tabella':
            testo, quante = genera_tabella(args.cartella)
            with open(args.uscita, 'w') as f:
                f.write(testo)
            print('%d funzioni scritte in %s' % (quante, args.uscita))
            return 0
        if args.comando == 'codice':
            import shlex
            costruisci_libreria(args.file, args.descrittore, args.uscita,
                                shlex.split(args.compilatore) if args.compilatore else None, args.cartella,
                                lavori=args.lavori, avanzamento=lambda f, t: print('%3d%%  %s' % (100 * f, t), file=sys.stderr))
            return 0
        pe = PE.apri(args.file)
        if args.comando == 'elenco':
            nostre = realizzate([os.path.join(QUI, s) for s in SORGENTI_BASE] + args.sorgenti)
            elenco = importate(pe)
            for f in elenco:
                arg = {-1: 'C', -2: '?'}.get(f['byte'], str(f['byte'] // 4))
                print('%-14s %-28s arg. %-2s  %s' % (f['dll'], f['vero'] + (' (%s)' % f['nome'] if f['ordinale'] else ''),
                                                     arg, nostre.get(f['nostra'], '-')))
            ignoti = [f for f in elenco if f['byte'] == -2]
            print('\n%d funzioni importate, %d con una nostra versione, %d senza numero di argomenti.' % (
                len(elenco), sum(1 for f in elenco if f['nostra'] in nostre), len(ignoti)))
            if ignoti:
                print('Da aggiungere a win32_argomenti.txt: ' + ', '.join('%s %s' % (_radice_dll(f['dll']), f['vero']) for f in ignoti))
            return 0
        if args.comando == 'genera':
            testo = genera_c(pe, os.path.basename(args.file), librerie=args.libreria)
            if args.uscita:
                with open(args.uscita, 'w') as f:
                    f.write(testo)
                print('%d funzioni scritte in %s' % (testo.count('{ win_chiama_importata('), args.uscita), file=sys.stderr)
            else:
                sys.stdout.write(testo)
            return 0
        costruisci(args.file, args.uscita, args.sorgenti, args.ingressi, not args.senza_puntatori, args.ottimizza,
                   librerie=args.libreria, sdl=args.sdl or bool(args.sdl_statica), glide=args.glide,
                   sdl_statica=args.sdl_statica, windows=args.windows, risorse=args.risorse, web=args.web,
                   opzioni_web=args.opzione_web, registri=args.controlla_registri,
                   memoria_spostata=args.memoria_spostata, libreria=args.codice_separato, locali=args.locali, effetti=args.effetti_x87,
                   gl1=args.gl1)
        return 0
    except ErroreCopia as e:
        print('Errore: %s' % e, file=sys.stderr)
        return 3
    except (OSError, ErrorePE, ErroreWinfinto, ValueError) as e:
        print('Errore: %s' % e, file=sys.stderr)
        return 1
    except ImportError as e:
        print('Errore: manca una dipendenza (%s). Serve capstone: pip install capstone' % e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
