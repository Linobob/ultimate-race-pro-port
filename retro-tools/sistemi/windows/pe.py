#!/usr/bin/env python3
"""Lettore di eseguibili Windows PE a 32 bit (EXE e DLL): sezioni, funzioni importate, stringhe.

Uso:
    python3 pe.py info GIOCO.EXE
    python3 pe.py import GIOCO.EXE [--dll DDRAW]
    python3 pe.py stringhe GIOCO.EXE --cerca "glide|\\.tga"

Come libreria:
    from pe import PE
    p = PE.apri('GIOCO.EXE')
    p.sezioni            # elenco di Sezione (nome, indirizzo, dimensioni, permessi)
    p.importate          # {indirizzo della casella: (dll, nome della funzione)}
    p.stringhe(5)        # coppie (indirizzo, testo)
"""
import argparse
import collections
import re
import struct
import sys
import time

Sezione = collections.namedtuple('Sezione', 'nome indirizzo dimensione posizione su_file permessi')

SCRIVIBILE = 0x80000000
LEGGIBILE = 0x40000000
ESEGUIBILE = 0x20000000
CODICE = 0x00000020
MACCHINE = {0x14c: 'Intel 386 (32 bit)', 0x8664: 'x86-64', 0x1c0: 'ARM', 0xaa64: 'ARM64'}
SOTTOSISTEMI = {1: 'driver', 2: 'finestre (GUI)', 3: 'console'}


class ErrorePE(Exception):
    pass


class PE:
    """Un eseguibile PE caricato in memoria. Gli indirizzi sono quelli virtuali (base compresa)."""

    def __init__(self, dati):
        self.dati = d = bytes(dati)
        if len(d) < 0x40 or d[:2] != b'MZ':
            raise ErrorePE('non è un eseguibile DOS/Windows (manca la firma MZ)')
        pe = struct.unpack_from('<I', d, 0x3c)[0]
        if pe + 24 > len(d) or d[pe:pe + 4] != b'PE\0\0':
            raise ErrorePE('manca l\'intestazione PE: è un eseguibile DOS o Windows a 16 bit')
        self.macchina, nsez, self.data_ora = struct.unpack_from('<HHI', d, pe + 4)
        dim_opz = struct.unpack_from('<H', d, pe + 20)[0]
        opz = pe + 24
        magia = struct.unpack_from('<H', d, opz)[0]
        if magia != 0x10b:
            raise ErrorePE('solo PE a 32 bit (questo ha il campo magic 0x%x)' % magia)
        self.ingresso_rva = struct.unpack_from('<I', d, opz + 16)[0]
        self.base = struct.unpack_from('<I', d, opz + 28)[0]
        self.sottosistema = struct.unpack_from('<H', d, opz + 68)[0]
        ndir = struct.unpack_from('<I', d, opz + 92)[0]
        self.direttorio = [struct.unpack_from('<II', d, opz + 96 + 8 * i) for i in range(min(ndir, 16))]
        self.sezioni = []
        for i in range(nsez):
            o = opz + dim_opz + 40 * i
            nome = d[o:o + 8].rstrip(b'\0').decode('latin-1')
            dim, rva, su_file, pos = struct.unpack_from('<IIII', d, o + 8)
            permessi = struct.unpack_from('<I', d, o + 36)[0]
            self.sezioni.append(Sezione(nome, self.base + rva, dim, pos, su_file, permessi))
        self.importate = self._leggi_importate()

    @classmethod
    def apri(cls, percorso):
        with open(percorso, 'rb') as f:
            return cls(f.read())

    # --- indirizzi -------------------------------------------------------------------------
    def posizione(self, indirizzo):
        """Posizione nel file di un indirizzo virtuale, o None se non sta su file."""
        for s in self.sezioni:
            if s.indirizzo <= indirizzo < s.indirizzo + s.su_file:
                return s.posizione + indirizzo - s.indirizzo
        return None

    def indirizzo(self, posizione):
        """Indirizzo virtuale di una posizione nel file, o None se è fuori dalle sezioni."""
        for s in self.sezioni:
            if s.posizione <= posizione < s.posizione + s.su_file:
                return s.indirizzo + posizione - s.posizione
        return None

    def sezione_di(self, indirizzo):
        for s in self.sezioni:
            if s.indirizzo <= indirizzo < s.indirizzo + max(s.dimensione, s.su_file):
                return s
        return None

    def sezioni_di_codice(self):
        return [s for s in self.sezioni if s.permessi & (ESEGUIBILE | CODICE)]

    def _testo(self, posizione, massimo=256):
        if posizione is None or not 0 <= posizione < len(self.dati):
            return ''
        fine = self.dati.find(b'\0', posizione, posizione + massimo)
        if fine < 0:
            fine = min(len(self.dati), posizione + massimo)
        return self.dati[posizione:fine].decode('latin-1')

    # --- funzioni importate ----------------------------------------------------------------
    def _leggi_importate(self):
        tab = {}
        if len(self.direttorio) < 2 or not self.direttorio[1][0]:
            return tab
        o = self.posizione(self.base + self.direttorio[1][0])
        d = self.dati
        while o is not None and o + 20 <= len(d):
            nomi_rva, _, _, dll_rva, caselle_rva = struct.unpack_from('<IIIII', d, o)
            if not dll_rva and not caselle_rva:
                break
            dll = self._testo(self.posizione(self.base + dll_rva))
            t = self.posizione(self.base + (nomi_rva or caselle_rva))
            k = 0
            while t is not None and t + 4 * k + 4 <= len(d):
                v = struct.unpack_from('<I', d, t + 4 * k)[0]
                if not v:
                    break
                if v & 0x80000000:
                    nome = '#%d' % (v & 0xffff)          # importata per numero (ordinale)
                else:
                    nome = self._testo((self.posizione(self.base + v) or -3) + 2)
                tab[self.base + caselle_rva + 4 * k] = (dll, nome)
                k += 1
            o += 20
        return tab

    def importate_per_dll(self):
        per = collections.OrderedDict()
        for ind in sorted(self.importate):
            dll, nome = self.importate[ind]
            per.setdefault(dll, []).append((ind, nome))
        return per

    # --- stringhe --------------------------------------------------------------------------
    def stringhe(self, minimo=5):
        """Coppie (indirizzo, testo) delle stringhe ASCII dentro le sezioni."""
        for m in re.finditer(rb'[\x20-\x7e]{%d,}' % minimo, self.dati):
            ind = self.indirizzo(m.start())
            if ind is not None:
                yield ind, m.group().decode('ascii')

    def stringa_a(self, indirizzo, minimo=1, massimo=200):
        """Stringa ASCII terminata da zero che inizia a quell'indirizzo, o None."""
        pos = self.posizione(indirizzo)
        if pos is None:
            return None
        fine = self.dati.find(b'\0', pos, pos + massimo)
        if fine < 0 or fine - pos < minimo:
            return None
        s = self.dati[pos:fine]
        return s.decode('ascii') if all(32 <= c < 127 for c in s) else None


def lettere_permessi(p):
    return ('L' if p & LEGGIBILE else '-') + ('S' if p & SCRIVIBILE else '-') + ('E' if p & ESEGUIBILE else '-')


def stampa_info(p, out=sys.stdout):
    w = out.write
    w('Processore:    %s\n' % MACCHINE.get(p.macchina, 'sconosciuto (0x%x)' % p.macchina))
    w('Compilato il:  %s (UTC)\n' % time.strftime('%Y-%m-%d %H:%M', time.gmtime(p.data_ora)))
    w('Tipo:          %s\n' % SOTTOSISTEMI.get(p.sottosistema, str(p.sottosistema)))
    w('Base:          0x%08x   ingresso: 0x%08x\n' % (p.base, p.base + p.ingresso_rva))
    w('\nSezioni (L = leggibile, S = scrivibile, E = eseguibile):\n')
    w('  %-8s %-10s %10s %10s  %s\n' % ('nome', 'indirizzo', 'in memoria', 'su file', 'permessi'))
    for s in p.sezioni:
        nota = ''
        if s.permessi & SCRIVIBILE and s.permessi & (ESEGUIBILE | CODICE):
            nota = '   <- codice scrivibile: possibile codice che si modifica da solo'
        w('  %-8s 0x%08x %10d %10d  %s%s\n' % (s.nome or '(senza)', s.indirizzo, s.dimensione, s.su_file,
                                              lettere_permessi(s.permessi), nota))
    per = p.importate_per_dll()
    w('\nLibrerie importate: %d, funzioni: %d\n' % (len(per), len(p.importate)))
    for dll, f in per.items():
        w('  %-16s %d\n' % (dll, len(f)))


def main():
    ap = argparse.ArgumentParser(
        description='Lettore di eseguibili Windows PE a 32 bit: sezioni, funzioni importate, stringhe.')
    sub = ap.add_subparsers(dest='comando')
    a = sub.add_parser('info', help='intestazione, sezioni con permessi, librerie importate')
    a.add_argument('file')
    a = sub.add_parser('import', help='elenco delle funzioni importate con l\'indirizzo della loro casella')
    a.add_argument('file')
    a.add_argument('--dll', help='solo le librerie il cui nome contiene questo testo')
    a = sub.add_parser('stringhe', help='stringhe ASCII con il loro indirizzo virtuale')
    a.add_argument('file')
    a.add_argument('--cerca', help='espressione regolare (maiuscole e minuscole indifferenti)')
    a.add_argument('--minimo', type=int, default=5, help='lunghezza minima (predefinita 5)')
    args = ap.parse_args()
    if not args.comando:
        ap.print_help()
        return 1
    try:
        p = PE.apri(args.file)
    except OSError as e:
        sys.exit('Non riesco ad aprire %s: %s' % (args.file, e.strerror))
    except ErrorePE as e:
        sys.exit('%s: %s' % (args.file, e))
    if args.comando == 'info':
        stampa_info(p)
    elif args.comando == 'import':
        for dll, funzioni in p.importate_per_dll().items():
            if args.dll and args.dll.lower() not in dll.lower():
                continue
            print('%s (%d)' % (dll, len(funzioni)))
            for ind, nome in funzioni:
                print('  0x%08x  %s' % (ind, nome))
    else:
        try:
            filtro = re.compile(args.cerca, re.I) if args.cerca else None
        except re.error as e:
            sys.exit('Espressione --cerca non valida: %s' % e)
        for ind, s in p.stringhe(args.minimo):
            if not filtro or filtro.search(s):
                print('0x%08x  %s' % (ind, s))
    return 0


if __name__ == '__main__':
    sys.exit(main())
