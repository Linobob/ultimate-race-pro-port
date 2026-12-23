#!/usr/bin/env python3
"""Impacchetta un programma Linux (per esempio quello costruito da winfinto.py) in un'AppImage:
un solo file che si avvia con un doppio clic su quasi tutte le distribuzioni.

Uso:
    python3 appimage.py PROGRAMMA -o USCITA.AppImage --nome NOME --titolo "Titolo" --icona ICONA.png
                        [--commento "Una riga"] [--categoria Game] [--appimagetool PERCORSO]
                        [--aggiungi FILE]... [--accanto CARTELLA]... [--tar USCITA.tar.gz]

--aggiungi mette un file in cima alla cartella (licenze, LEGGIMI, recomplauncher.json: RecompLauncher
lo cerca proprio lì); --accanto mette una cartella accanto al programma, in usr/bin/ (la cartella
prepara/ del modo libreria di winfinto.py); --tar scrive anche un .tar.gz della stessa cartella, che si avvia con AppRun.
Alla fine dice la glibc più vecchia con cui il programma parte.

PROGRAMMA è l'eseguibile da mettere dentro (se ha simboli di debug, nella copia vengono tolti).
Le librerie non si aggiungono: il programma deve dipendere solo da quelle che ogni sistema ha
(libc, libm, libGL...). Con winfinto.py si ottiene collegando una SDL2 statica (--sdl-statica).
Gli argomenti dati all'AppImage passano al programma.

Serve appimagetool (https://github.com/AppImage/appimagetool): nel PATH, accanto a questo script,
o indicato con --appimagetool o con la variabile APPIMAGETOOL. Se il sistema non ha FUSE, si
avvia da solo in modo estratto.

Licenza MIT (retro-tools).
"""
import argparse
import os
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile

QUI = os.path.dirname(os.path.abspath(__file__))


class ErroreAppImage(Exception):
    pass


def trova_appimagetool(indicato=None):
    for c in (indicato, os.environ.get('APPIMAGETOOL'), shutil.which('appimagetool'),
              shutil.which('appimagetool-x86_64.AppImage'), os.path.join(QUI, 'appimagetool')):
        if c and os.path.isfile(c):
            return c
    raise ErroreAppImage('manca appimagetool: scaricalo da https://github.com/AppImage/appimagetool/releases, '
                         'rendilo eseguibile e indicalo con --appimagetool')


def scrivi(percorso, testo, eseguibile=False):
    with open(percorso, 'w') as f:
        f.write(testo)
    if eseguibile:
        os.chmod(percorso, os.stat(percorso).st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)


def glibc_richiesta(programma):
    """La versione di glibc più nuova chiesta dall'eseguibile, es. (2, 34); None se non si può sapere."""
    if not shutil.which('objdump'):
        return None
    r = subprocess.run(['objdump', '-T', programma], capture_output=True, text=True)
    v = [tuple(int(n) for n in x.split('.')) for x in re.findall(r'GLIBC_(\d+(?:\.\d+)+)', r.stdout)]
    return max(v)[:2] if v else None


def scrivi_tar(appdir, uscita):
    """La cartella dell'AppImage in un .tar.gz, con sopra una cartella col nome del pacchetto."""
    sopra = re.sub(r'\.(tar\.gz|tgz)$', '', os.path.basename(uscita))

    def pulisci(v):
        v.uid = v.gid = 0
        v.uname = v.gname = ''
        return v
    with tarfile.open(uscita, 'w:gz') as t:
        t.add(appdir, sopra, filter=pulisci)


def crea(programma, uscita, nome, titolo, icona, commento='', categoria='Game', appimagetool=None, dice=print,
         aggiungi=(), tar=None, accanto=()):
    if not os.path.isfile(programma):
        raise ErroreAppImage('non trovo il programma %s' % programma)
    if not icona.lower().endswith('.png') or not os.path.isfile(icona):
        raise ErroreAppImage("l'icona dev'essere un file PNG esistente: %s" % icona)
    if not nome or any(c in nome for c in ' /'):
        raise ErroreAppImage('il nome non deve contenere spazi o barre: %r' % nome)
    strumento = trova_appimagetool(appimagetool)
    with tempfile.TemporaryDirectory(prefix='appdir-') as base:
        appdir = os.path.join(base, nome + '.AppDir')
        os.makedirs(os.path.join(appdir, 'usr', 'bin'))
        dentro = os.path.join(appdir, 'usr', 'bin', nome)
        shutil.copy2(programma, dentro)
        if shutil.which('strip'):
            subprocess.run(['strip', '--strip-debug', dentro], check=False)
        scrivi(os.path.join(appdir, 'AppRun'),
               '#!/bin/sh\n# Avvia il programma; gli argomenti passano tali e quali.\n'
               'QUI="$(dirname "$(readlink -f "$0")")"\n'
               'exec "$QUI/usr/bin/%s" "$@"\n' % nome, eseguibile=True)
        scrivi(os.path.join(appdir, nome + '.desktop'),
               '[Desktop Entry]\nType=Application\nName=%s\nComment=%s\nExec=%s\nIcon=%s\nCategories=%s;\nTerminal=false\n'
               % (titolo, commento or titolo, nome, nome, categoria))
        shutil.copy2(icona, os.path.join(appdir, nome + '.png'))
        shutil.copy2(icona, os.path.join(appdir, '.DirIcon'))
        for f in aggiungi:
            if not os.path.isfile(f):
                raise ErroreAppImage('non trovo il file da aggiungere: %s' % f)
            shutil.copy2(f, os.path.join(appdir, os.path.basename(f)))
        for c in accanto:                   # cartelle accanto al programma (usr/bin/), es. prepara/
            if not os.path.isdir(c):
                raise ErroreAppImage('non trovo la cartella da mettere accanto al programma: %s' % c)
            shutil.copytree(c, os.path.join(appdir, 'usr', 'bin', os.path.basename(os.path.normpath(c))), symlinks=True)
        ambiente = dict(os.environ, ARCH='x86_64', APPIMAGE_EXTRACT_AND_RUN='1')
        os.makedirs(os.path.dirname(os.path.abspath(uscita)), exist_ok=True)
        r = subprocess.run([strumento, '--no-appstream', appdir, uscita], env=ambiente,
                           capture_output=True, text=True)
        if r.returncode or not os.path.isfile(uscita):
            raise ErroreAppImage('appimagetool non è riuscito:\n' + (r.stderr or r.stdout)[-2000:])
        if tar:
            scrivi_tar(appdir, tar)
    dice('Pronta: %s (%.1f MB)' % (uscita, os.path.getsize(uscita) / 1e6))
    if tar:
        dice('Pronto: %s (%.1f MB)' % (tar, os.path.getsize(tar) / 1e6))
    glibc = glibc_richiesta(programma)
    if glibc:
        dice('Parte con glibc %d.%d o più nuova.' % glibc)
    return uscita


def main():
    ap = argparse.ArgumentParser(description="Impacchetta un programma Linux in un'AppImage (un file che si avvia "
                                             'con un doppio clic). Serve appimagetool.')
    ap.add_argument('programma', help="l'eseguibile da impacchettare")
    ap.add_argument('-o', '--uscita', required=True, help="l'AppImage da scrivere")
    ap.add_argument('--nome', required=True, help='nome del comando e dei file, senza spazi (es. ultimate-race-pro)')
    ap.add_argument('--titolo', required=True, help='nome che si vede nei menu')
    ap.add_argument('--icona', required=True, help='icona PNG (meglio 256x256)')
    ap.add_argument('--commento', default='', help='una riga di descrizione')
    ap.add_argument('--categoria', default='Game', help='categoria del menu (Game, Utility...; predefinita Game)')
    ap.add_argument('--appimagetool', help='percorso di appimagetool')
    ap.add_argument('--aggiungi', action='append', default=[], metavar='FILE',
                    help="file da mettere in cima alla cartella dell'AppImage, es. recomplauncher.json (ripetibile)")
    ap.add_argument('--accanto', action='append', default=[], metavar='CARTELLA',
                    help='cartella da mettere accanto al programma, in usr/bin/ (es. prepara/ del modo libreria; ripetibile)')
    ap.add_argument('--tar', metavar='USCITA.tar.gz', help='scrive anche la stessa cartella in un .tar.gz')
    a = ap.parse_args()
    try:
        crea(a.programma, a.uscita, a.nome, a.titolo, a.icona, a.commento, a.categoria, a.appimagetool,
             aggiungi=a.aggiungi, tar=a.tar, accanto=a.accanto)
        return 0
    except (OSError, ErroreAppImage) as e:
        print('Errore: %s' % e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
