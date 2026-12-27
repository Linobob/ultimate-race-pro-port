#!/usr/bin/env python3
"""Controlla i pacchetti di una release (quelli "compila", nota 68) prima di pubblicarli: dentro ci sono solo i
file attesi (nessun file del gioco e niente codice tradotto), recomplauncher.json è quello di pubblico/, i programmi che nomina esistono, e la glibc chiesta non è
più nuova di quella dichiarata.

Uso: port/controlla_release.py lavoro/release
"""
import io
import json
import os
import re
import subprocess
import sys
import tarfile
import tempfile
import zipfile

QUI = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NOSTRI = {'recomplauncher.json', 'README.txt', 'THIRD-PARTY.txt', 'BUILD.txt'}
LINUX = NOSTRI | {'AppRun', '.DirIcon', 'ultimate-race-pro.png', 'ultimate-race-pro.desktop', 'usr/bin/ultimate-race-pro'}
WINDOWS = NOSTRI | {'Ultimate Race Pro.exe'}


def contenuto(percorso):
    """{nome: byte} dei file di un pacchetto; nel tar si toglie la cartella in cima."""
    if percorso.endswith('.zip'):
        with zipfile.ZipFile(percorso) as z:
            return {n: z.read(n) for n in z.namelist() if not n.endswith('/')}
    if percorso.endswith('.tar.gz'):
        with tarfile.open(percorso) as t:
            return {m.name.split('/', 1)[1]: t.extractfile(m).read() for m in t if m.isfile()}
    with tempfile.TemporaryDirectory() as d:
        subprocess.run([os.path.abspath(percorso), '--appimage-extract'], cwd=d, check=True, stdout=subprocess.DEVNULL)
        base = os.path.join(d, 'squashfs-root')
        out = {}
        for radice, _, file in os.walk(base):
            for f in file:
                p = os.path.join(radice, f)
                with open(p, 'rb') as g:
                    out[os.path.relpath(p, base)] = g.read()
        return out


def controlla(percorso):
    errori = []
    c = contenuto(percorso)
    windows = percorso.endswith('.zip')
    attesi = WINDOWS if windows else LINUX
    # la cartella con il programma di preparazione, zig e le sue librerie: i nomi cambiano con le versioni
    cartella = 'prepara/' if windows else 'usr/bin/prepara/'
    prepara = {n for n in c if n.startswith(cartella)}
    if set(c) - prepara != attesi:
        errori.append('file in più %s, mancanti %s' % (sorted(set(c) - prepara - attesi), sorted(attesi - set(c))))
    for n in ('prepara.exe' if windows else 'prepara', 'libreria.json', 'x86/x86rt.h'):
        if cartella + n not in c:
            errori.append('manca ' + cartella + n)
    tradotti = [n for n in c if os.path.basename(n).startswith('tradotto')]
    if tradotti:
        errori.append('contiene il codice tradotto del gioco: %s' % tradotti)
    with open(os.path.join(QUI, 'pubblico', 'recomplauncher.json'), 'rb') as f:
        mio = f.read()
    if json.loads(c.get('recomplauncher.json') or b'null') != json.loads(mio):
        errori.append('recomplauncher.json diverso da quello di pubblico/')
    j = json.load(io.BytesIO(mio))
    for parte in ('prepare', 'start'):
        programmi = j[parte]['program']
        if not any(p in c or (p.endswith('.AppImage') and percorso.endswith('.AppImage')) for p in programmi):
            errori.append('%s: nessuno dei programmi %s è nel pacchetto' % (parte, programmi))
    prog = c.get('usr/bin/ultimate-race-pro')
    if prog:
        with tempfile.NamedTemporaryFile() as t:
            t.write(prog)
            t.flush()
            r = subprocess.run(['objdump', '-T', t.name], capture_output=True, text=True, check=True)
        v = max(tuple(int(n) for n in x.split('.')) for x in re.findall(r'GLIBC_(\d+(?:\.\d+)+)', r.stdout))[:2]
        detta = tuple(int(n) for n in j['system']['linux']['glibc'].split('.'))
        if v > detta:
            errori.append('chiede glibc %d.%d, ma recomplauncher.json dice %d.%d' % (v + detta))
    return errori


def main():
    if len(sys.argv) != 2 or sys.argv[1] in ('-h', '--help'):
        print(__doc__)
        return 0 if len(sys.argv) == 2 else 1
    male = 0
    for n in sorted(os.listdir(sys.argv[1])):
        p = os.path.join(sys.argv[1], n)
        e = controlla(p)
        male |= bool(e)
        print('%-50s %5.1f MB  %s' % (n, os.path.getsize(p) / 1e6, '; '.join(e) or 'a posto'))
    return int(bool(male))


if __name__ == '__main__':
    sys.exit(main())
