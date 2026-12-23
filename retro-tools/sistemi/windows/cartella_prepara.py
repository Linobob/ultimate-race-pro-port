#!/usr/bin/env python3
"""Mette insieme la cartella `prepara/` da distribuire accanto a un programma costruito con
`winfinto.py costruisci --codice-separato` (modo libreria): il programma di preparazione già
impacchettato (prepara.py con PyInstaller), il compilatore zig ridotto al necessario per un sistema,
x86rt.h e il descrittore libreria.json. Con questa cartella accanto, il programma prepara da solo il
codice del gioco dalla copia di chi gioca (vedi prepara.py).

Uso:
    python3 cartella_prepara.py --sistema linux|windows --descrittore libreria.json \\
        --prepara DIST/prepara --zig CARTELLA_DI_ZIG -o USCITA/prepara
    python3 cartella_prepara.py --congela -o DIST     # impacchetta prepara.py con PyInstaller per questo sistema

--prepara è la cartella prodotta da PyInstaller (--congela; per Windows va fatta su Windows: vedi il
workflow .github/workflows/prepara-windows.yml). --zig è una distribuzione di zig per il sistema di
destinazione (con zig o zig.exe e lib/), per esempio quella del pacchetto ziglang di PyPI:
    pip download ziglang --platform win_amd64 --only-binary=:all: --no-deps
Dipendenze: per --congela PyInstaller e capstone. Licenza MIT (retro-tools).
"""
import argparse
import os
import shutil
import subprocess
import sys

QUI = os.path.dirname(os.path.abspath(__file__))
RADICE = os.path.normpath(os.path.join(QUI, '..', '..'))

# Le parti di zig che servono per compilare C in una libreria condivisa per ciascun sistema
ZIG_COMUNE = ['include', 'std', 'compiler_rt', 'compiler_rt.zig', 'c', 'c.zig', 'zig.h', 'ubsan_rt.zig']
ZIG_LIBC = {
    'linux': ['glibc', 'include/any-linux-any', 'include/generic-glibc', 'include/x86-linux-any', 'include/x86-linux-gnu'],
    'windows': ['mingw', 'include/any-windows-any'],
}
# moduli della libreria di Python che prepara.py non usa (pacchetto più piccolo)
# (non urllib, email, http, xml: li importano pathlib e importlib.metadata in alcune versioni di Python)
ESCLUSI = ['tkinter', 'unittest', 'pydoc', 'xmlrpc', 'ssl', '_ssl', 'sqlite3', 'asyncio', 'multiprocessing',
           'lib2to3', 'distutils', 'setuptools', 'pip', 'numpy', 'unicorn', 'curses']


# I file che decidono come prepara.exe traduce: la loro impronta va in prepara/versione.txt, e una
# cartella fatta da file diversi da quelli di qui non si usa (tradurrebbe in un altro modo).
SORGENTI = ['sistemi/windows/prepara.py', 'sistemi/windows/winfinto.py', 'sistemi/windows/pe.py',
            'sistemi/windows/interfacce_directx.py', 'cpu/x86/x86_a_c.py']


class Errore(Exception):
    pass


def versione_sorgenti():
    import hashlib
    h = hashlib.sha1()
    for f in SORGENTI:
        with open(os.path.join(RADICE, f), 'rb') as g:
            h.update(g.read().replace(b'\r\n', b'\n'))
    return h.hexdigest()[:16]


def copia(da, a):
    if os.path.isdir(da):
        shutil.copytree(da, a, dirs_exist_ok=True)
    else:
        os.makedirs(os.path.dirname(a), exist_ok=True)
        shutil.copy2(da, a)


def zig_ridotto(zig, sistema, uscita):
    """Copia da `zig` (cartella di una distribuzione) solo quello che serve per `sistema`."""
    eseguibile = next((n for n in ('zig.exe', 'zig') if os.path.isfile(os.path.join(zig, n))), None)
    if not eseguibile:
        raise Errore('in %s non c\'è zig né zig.exe' % zig)
    if (eseguibile == 'zig.exe') != (sistema == 'windows'):
        raise Errore('la distribuzione di zig in %s non è per %s' % (zig, sistema))
    os.makedirs(uscita, exist_ok=True)
    copia(os.path.join(zig, eseguibile), os.path.join(uscita, eseguibile))
    for f in ('LICENSE', 'README.md'):
        if os.path.isfile(os.path.join(zig, f)):
            copia(os.path.join(zig, f), os.path.join(uscita, 'LICENSE-zig.txt' if f == 'LICENSE' else 'README-zig.md'))
    for p in ZIG_COMUNE:
        copia(os.path.join(zig, 'lib', p), os.path.join(uscita, 'lib', p))
    for p in ZIG_LIBC[sistema]:
        copia(os.path.join(zig, 'lib', 'libc', p), os.path.join(uscita, 'lib', 'libc', p))


def crea(sistema, descrittore, prepara, zig, uscita, dice=print):
    if sistema not in ZIG_LIBC:
        raise Errore('sistema sconosciuto: %s (linux o windows)' % sistema)
    nome = 'prepara.exe' if sistema == 'windows' else 'prepara'
    if not os.path.isfile(os.path.join(prepara, nome)):
        raise Errore('in %s non c\'è %s (la cartella fatta da PyInstaller per %s)' % (prepara, nome, sistema))
    v = os.path.join(prepara, 'versione.txt')
    if not os.path.isfile(v) or open(v).read().strip() != versione_sorgenti():
        raise Errore('%s è stata fatta da un traduttore diverso da quello di qui (versione.txt): rifalla '
                     '(--congela, o il workflow prepara-windows per Windows) dalla stessa versione di retro-tools' % prepara)
    if os.path.exists(uscita):
        shutil.rmtree(uscita)
    copia(prepara, uscita)
    zig_ridotto(zig, sistema, os.path.join(uscita, 'zig'))
    copia(os.path.join(RADICE, 'cpu', 'x86', 'x86rt.h'), os.path.join(uscita, 'x86', 'x86rt.h'))
    copia(descrittore, os.path.join(uscita, 'libreria.json'))
    totale = sum(os.path.getsize(os.path.join(c, f)) for c, _, fs in os.walk(uscita) for f in fs)
    dice('Pronta: %s (%.0f MB)' % (uscita, totale / 1e6))


def congela(uscita, dice=print):
    """prepara.py impacchettato con PyInstaller per il sistema su cui gira: uscita/prepara/."""
    lavoro = os.path.join(uscita, '_lavoro')
    comando = [sys.executable, '-m', 'PyInstaller', '--noconfirm', '--onedir', '--name', 'prepara',
               '--paths', QUI, '--paths', os.path.join(RADICE, 'cpu', 'x86'), '--hidden-import', 'x86_a_c',
               '--collect-binaries', 'capstone', '--distpath', uscita, '--workpath', lavoro, '--specpath', lavoro]
    for m in ESCLUSI:
        comando += ['--exclude-module', m]
    if os.name != 'nt':
        comando.append('--strip')
    r = subprocess.run(comando + [os.path.join(QUI, 'prepara.py')], capture_output=True, text=True)
    if r.returncode:
        raise Errore('PyInstaller non è riuscito:\n' + (r.stderr or r.stdout)[-3000:])
    shutil.rmtree(lavoro, ignore_errors=True)
    with open(os.path.join(uscita, 'prepara', 'versione.txt'), 'w') as f:
        f.write(versione_sorgenti() + '\n')
    dice('Pronto: %s' % os.path.join(uscita, 'prepara'))


def main():
    ap = argparse.ArgumentParser(description='Mette insieme la cartella prepara/ (programma di preparazione, zig, '
                                             'x86rt.h, libreria.json) per un programma in modo libreria.')
    ap.add_argument('-o', '--uscita', required=True, help='la cartella da scrivere (con --congela: dove mettere prepara/)')
    ap.add_argument('--congela', action='store_true', help='impacchetta prepara.py con PyInstaller per questo sistema')
    ap.add_argument('--sistema', choices=sorted(ZIG_LIBC), help='sistema di destinazione')
    ap.add_argument('--descrittore', help='libreria.json scritto da winfinto.py costruisci --codice-separato')
    ap.add_argument('--prepara', help='la cartella prepara/ fatta da PyInstaller per quel sistema')
    ap.add_argument('--zig', help='la cartella di una distribuzione di zig per quel sistema')
    a = ap.parse_args()
    try:
        if a.congela:
            congela(a.uscita)
            return 0
        if not (a.sistema and a.descrittore and a.prepara and a.zig):
            ap.error('servono --sistema, --descrittore, --prepara e --zig (oppure --congela)')
        crea(a.sistema, a.descrittore, a.prepara, a.zig, a.uscita)
        return 0
    except (Errore, OSError) as e:
        print('Errore: %s' % e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
