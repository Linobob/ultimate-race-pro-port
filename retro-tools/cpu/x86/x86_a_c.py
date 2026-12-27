#!/usr/bin/env python3
"""Traduttore statico da x86 a 32 bit a C (prototipo per la ricompilazione statica di vecchi giochi).

Legge un eseguibile Windows PE, segue il codice di una o più funzioni e scrive per ognuna una
funzione C che fa le stesse cose istruzione per istruzione: registri in una variabile globale,
stack originale nella memoria emulata, memoria agli indirizzi originali (vedi x86rt.h).

Uso:
    python3 x86_a_c.py traduci GIOCO.EXE 0x401000 0x402340 --chiusura -o tradotto.c
    python3 x86_a_c.py statistiche GIOCO.EXE [--escludi 0x46a578-0x471499] [--json st.json]
    python3 x86_a_c.py funzioni GIOCO.EXE

Dipendenze: capstone (pip install capstone).
"""
import argparse
import collections
import hashlib
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'sistemi', 'windows'))
from pe import PE, ErrorePE, SCRIVIBILE  # noqa: E402,F401

try:
    import capstone
    from capstone import x86 as cx
except ImportError:                                   # pragma: no cover
    capstone = None

TUTTI = frozenset('cpazso')
CONDIZIONI = {
    'o': ('of', 'o'), 'no': ('!of', 'o'), 'b': ('cf', 'c'), 'ae': ('!cf', 'c'),
    'e': ('zf', 'z'), 'ne': ('!zf', 'z'), 'be': ('(cf || zf)', 'cz'), 'a': ('!(cf || zf)', 'cz'),
    's': ('sf', 's'), 'ns': ('!sf', 's'), 'p': ('pf', 'p'), 'np': ('!pf', 'p'),
    'l': ('(sf != of)', 'so'), 'ge': ('(sf == of)', 'so'),
    'le': ('(zf || sf != of)', 'zso'), 'g': ('(!zf && sf == of)', 'zso'),
}
ARITMETICHE = ('add', 'sub', 'cmp', 'and', 'or', 'xor', 'test', 'adc', 'sbb')
SCORRIMENTI = ('shl', 'sal', 'shr', 'sar', 'rol', 'ror', 'rcl', 'rcr')
STRINGHE = {'movsb': ('movs', 1), 'movsw': ('movs', 2), 'movsd': ('movs', 4),
            'stosb': ('stos', 1), 'stosw': ('stos', 2), 'stosd': ('stos', 4),
            'lodsb': ('lods', 1), 'lodsw': ('lods', 2), 'lodsd': ('lods', 4),
            'scasb': ('scas', 1), 'scasw': ('scas', 2), 'scasd': ('scas', 4),
            'cmpsb': ('cmps', 1), 'cmpsw': ('cmps', 2), 'cmpsd': ('cmps', 4)}
TRASCENDENTI = {0xf0: 'f2xm1', 0xf1: 'fyl2x', 0xf2: 'fptan', 0xf3: 'fpatan', 0xfb: 'fsincos',
                0xfe: 'fsin', 0xff: 'fcos'}
SCRIVONO = frozenset(('mov', 'add', 'sub', 'and', 'or', 'xor', 'inc', 'dec', 'not', 'neg', 'shl', 'shr', 'sar',
                      'xchg', 'adc', 'sbb', 'pop', 'fstp', 'fst', 'fistp', 'fist', 'stosd', 'movsd'))


_SCRITTURA = re.compile(r'(byte|word|dword|qword) ptr \[0x([0-9a-f]+)\]')
_DIM_PTR = {'byte': 1, 'word': 2, 'dword': 4, 'qword': 8}
_IMMEDIATO = re.compile(r'(^|, )0x[0-9a-f]+$')


class NonTradotta(Exception):
    """La funzione contiene qualcosa che il traduttore non sa rendere; il testo dice cosa."""


def _maschera(byte):
    return (1 << (8 * byte)) - 1


def _cond_di(mnemonico, prefisso):
    c = mnemonico[len(prefisso):]
    c = {'z': 'e', 'nz': 'ne', 'c': 'b', 'nc': 'ae', 'nae': 'b', 'nb': 'ae', 'na': 'be', 'nbe': 'a',
         'pe': 'p', 'po': 'np', 'nge': 'l', 'nl': 'ge', 'ng': 'le', 'nle': 'g'}.get(c, c)
    return c if c in CONDIZIONI else None


# istruzioni dove un operando riscritto non si sa rendere (destinazioni, conteggi, cornici)
_MAI_VARIABILI = {'call', 'ret', 'retn', 'retf', 'enter', 'leave', 'int', 'in', 'out', 'loop', 'loope', 'loopne',
                  'jecxz', 'jcxz', 'shl', 'shr', 'sar', 'sal', 'rol', 'ror', 'rcl', 'rcr', 'shld', 'shrd',
                  'push', 'bt', 'bts', 'btr', 'btc'}


class Istr:
    """Un'istruzione decodificata (copia leggera di quella di capstone)."""
    __slots__ = ('ind', 'dim', 'mn', 'pref', 'testo', 'op', 'bytes', 'opcode', 'modrm', 'succ', 'tabella',
                 'coda', 'vivi', 'campo_disp', 'campo_imm', 'letti', 'scritti')

    def __init__(self, i):
        self.ind, self.dim, self.bytes = i.address, i.size, bytes(i.bytes)
        parole = i.mnemonic.split()
        self.mn = parole[-1]
        self.pref = parole[:-1]
        self.testo = (i.mnemonic + ' ' + i.op_str).strip()
        self.op = [Op(i, o) for o in i.operands]
        self.opcode, self.modrm = i.opcode[0], i.modrm
        self.succ, self.tabella, self.coda, self.vivi = [], None, None, frozenset()
        # dove stanno, nei byte dell'istruzione, lo spostamento e il valore immediato: (indirizzo, byte)
        self.campo_disp = (i.address + i.disp_offset, i.disp_size) if i.disp_size else None
        self.campo_imm = (i.address + i.imm_offset, i.imm_size) if i.imm_size else None
        try:                           # registri letti e scritti, anche impliciti (per i registri locali)
            letti, scritti = i.regs_access()
            self.letti = frozenset(i.reg_name(r) for r in letti)
            self.scritti = frozenset(i.reg_name(r) for r in scritti)
        except Exception:              # capstone non lo sa dire: decide il testo prodotto
            self.letti = self.scritti = frozenset()


class Op:
    __slots__ = ('tipo', 'dim', 'reg', 'imm', 'base', 'indice', 'scala', 'disp', 'seg', 'variabile')

    def __init__(self, i, o):
        self.dim = o.size
        self.variabile = None          # (indirizzo, byte): spostamento o immediato riscritto da altro codice
        self.reg = self.imm = self.base = self.indice = self.seg = None
        self.scala, self.disp = 1, 0
        if o.type == cx.X86_OP_REG:
            self.tipo, self.reg = 'reg', i.reg_name(o.reg)
        elif o.type == cx.X86_OP_IMM:
            self.tipo, self.imm = 'imm', o.imm
        else:
            self.tipo = 'mem'
            m = o.mem
            self.base = i.reg_name(m.base) if m.base else None
            self.indice = i.reg_name(m.index) if m.index else None
            self.scala, self.disp = m.scale, m.disp
            self.seg = i.reg_name(m.segment) if m.segment else None


class Funzione:
    def __init__(self, ingresso):
        self.ingresso = ingresso
        self.istr = {}
        self.etichette = set()
        self.chiamate = set()          # funzioni chiamate direttamente (anche in coda)
        self.importate = set()         # (dll, nome)
        self.indirette = 0             # chiamate e salti a destinazione calcolata
        self.x87 = 0
        self.x87_statico = False       # con i registri locali: stack x87 in variabili della funzione
        self.x87_massimo = 0           # quanti valori al più mette sullo stack x87
        self.trascendenti = set()
        self.riscritto = None          # indirizzo di un operando che altro codice riscrive
        self.macchina = set()          # istruzioni non confrontabili con un emulatore (rdtsc, cpuid, in, out, fnsave)

    @property
    def nome(self):
        return 'f_%06x' % self.ingresso


REGISTRI_C = {}
for _n, _l in (('a', 'A'), ('c', 'C'), ('d', 'D'), ('b', 'B')):
    REGISTRI_C.update({'e%sx' % _n: 'E%sX' % _l, '%sx' % _n: '%sX' % _l, '%sl' % _n: '%sL' % _l,
                       '%sh' % _n: '%sH' % _l})
for _n in ('sp', 'bp', 'si', 'di'):
    REGISTRI_C.update({'e' + _n: 'E' + _n.upper(), _n: _n.upper()})


# --- registri locali (Traduttore.locali) --------------------------------------------------------
# Di norma i registri stanno nella variabile globale X: il compilatore deve rileggerli dopo ogni
# scrittura in memoria, perché non sa se quella scrittura li ha toccati. Con locali=True ogni funzione
# tiene i registri che usa in variabili sue (x86_La, x86_Lc...) e li scambia con X solo dove serve:
# prima e dopo ogni chiamata e all'uscita. Quali registri scambiare lo decidono due analisi:
#   sporchi: scritti dalla funzione dopo l'ultimo scambio (vanno copiati in X prima di una chiamata)
#   vivi:    letti più avanti prima di essere riscritti (vanno ripresi da X dopo una chiamata)
BASI = {}
for _n in 'acdb':
    BASI.update({'e%sx' % _n: _n, '%sx' % _n: _n, '%sl' % _n: _n, '%sh' % _n: _n})
for _n in ('sp', 'bp', 'si', 'di'):
    BASI.update({'e' + _n: _n, _n: _n})
ORDINE_BASI = ('a', 'c', 'd', 'b', 'sp', 'bp', 'si', 'di')
INTERI = frozenset('e%sx' % _n for _n in 'acdb') | frozenset(('esp', 'ebp', 'esi', 'edi'))
_RE_REGISTRO = re.compile(r'\b(E?[A-D]X|[A-D][LH]|E?(?:SP|BP|SI|DI))\b')
_RE_ASSEGNA = re.compile(r'\s*(=(?!=)|\+=|-=|\*=|/=|%=|\|=|&=|\^=|<<=|>>=|\+\+|--)')
_RE_PRIMA = re.compile(r'(--|\+\+|POP(?:16|32)\()\s*$')
_RE_PILA = re.compile(r'\b(PUSH|POP)(16|32)\(')
LOCALI_C = '''
/* Registri locali (x86_a_c.py, locali=True): dentro le funzioni tradotte i nomi dei registri sono
 * variabili della funzione; con X si scambiano solo attorno alle chiamate e all'uscita. */
#define X86_LOCALI x86_reg x86_La, x86_Lc, x86_Ld, x86_Lb, x86_Lsp, x86_Lbp, x86_Lsi, x86_Ldi
''' + ''.join('#undef %s\n#define %s x86_L%s.%s\n' % (m, m, b, c) for m, b, c in (
    [('E%sX' % n.upper(), n, 'd') for n in 'acdb'] + [('%sX' % n.upper(), n, 'w') for n in 'acdb']
    + [('%sL' % n.upper(), n, 'b.l') for n in 'acdb'] + [('%sH' % n.upper(), n, 'b.h') for n in 'acdb']
    + [('E' + n.upper(), n, 'd') for n in ('sp', 'bp', 'si', 'di')] + [(n.upper(), n, 'w') for n in ('sp', 'bp', 'si', 'di')]))


class Traduttore:
    """Segue e traduce le funzioni di un eseguibile PE a 32 bit."""

    def __init__(self, pe, escludi=()):
        if capstone is None:
            raise NonTradotta('manca la libreria capstone (pip install capstone)')
        self.pe = pe
        self.escludi = list(escludi)
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = True
        self.lite = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self._bersagli = None
        self.chiamata = 'f_%06x'       # nome C usato nelle chiamate dirette (il banco di prova lo cambia)
        self.locali = False            # registri in variabili locali delle funzioni (vedi sopra)
        self.banco = False             # per confronta_x86.py --locali: prima di ogni chiamata, l'effetto x87 atteso
        self._effetti = {}             # effetto sullo stack x87 delle funzioni già guardate
        self.effetti_noti = {}         # {indirizzo: effetto} per le funzioni di cui il traduttore non lo capisce da solo
        self.non_in_linea = set()      # funzioni da chiamare sempre (quelle che un progetto riscrive)
        self._linea = {}
        self._in_corso = set()
        self._pulizia = {}
        self._tradotte = {}
        self.riscritti = set()         # byte di codice che qualche istruzione riscrive
        self._immediati = set()        # valori immediati del codice che cadono nel codice

    # --- lettura dell'immagine ---------------------------------------------------------------
    def leggi(self, ind, n):
        pos = self.pe.posizione(ind)
        if pos is None:
            return None
        return self.pe.dati[pos:pos + n]

    def u32(self, ind):
        b = self.leggi(ind, 4)
        return struct.unpack('<I', b)[0] if b and len(b) == 4 else None

    def nel_codice(self, ind):
        s = self.pe.sezione_di(ind)
        return bool(s and s in self.pe.sezioni_di_codice() and self.pe.posizione(ind) is not None)

    def esclusa(self, ind):
        return any(a <= ind <= b for a, b in self.escludi)

    def bersagli_di_chiamata(self):
        """Destinazioni delle `call` dirette, trovate scorrendo tutto il codice di fila."""
        if self._bersagli is None:
            trovati = collections.Counter()
            for s in self.pe.sezioni_di_codice():
                dati = self.pe.dati[s.posizione:s.posizione + min(s.su_file, s.dimensione)]
                pos = 0
                while pos < len(dati):
                    ultimo = pos
                    for ind, dim, mn, ops in self.lite.disasm_lite(dati[pos:], s.indirizzo + pos):
                        ultimo = ind - s.indirizzo + dim
                        if mn == 'call' and ops.startswith('0x'):
                            d = int(ops, 16)
                            if self.nel_codice(d):
                                trovati[d] += 1
                        if mn in ('push', 'mov') and '0x' in ops:
                            v = int(ops.rsplit('0x', 1)[1].rstrip(']'), 16) if _IMMEDIATO.search(ops) else None
                            if v is not None and self.nel_codice(v):
                                self._immediati.add(v)
                        if mn in SCRIVONO:
                            m = _SCRITTURA.match(ops)
                            if m and self.nel_codice(int(m.group(2), 16)):
                                d = int(m.group(2), 16)
                                self.riscritti.update(range(d, d + _DIM_PTR[m.group(1)]))
                    pos = ultimo + 1 if ultimo == pos else ultimo
            self._bersagli = trovati
        return self._bersagli

    def _sembra_un_inizio(self, ind):
        """Vero se a `ind` può cominciare una funzione: allineato a 16, oppure subito dopo un
        `ret`, un `ret n`, un salto senza condizione o del riempimento."""
        if not self.nel_codice(ind):
            return False
        if ind % 16 == 0:
            return True
        prima = self.leggi(ind - 5, 5)
        if not prima or len(prima) < 5:
            return False
        return prima[4] in (0xc3, 0x90, 0xcc) or prima[2] == 0xc2 or prima[0] == 0xe9 or prima[3] == 0xeb

    def puntatori_al_codice(self):
        """Indirizzi di codice citati come dato e non come destinazione di una `call`: probabili
        funzioni raggiunte solo tramite puntatore (tabelle di funzioni, callback, procedure di
        finestra). Si cercano fra i valori immediati di `push` e `mov` e fra le parole allineate
        delle sezioni di dati; si tengono solo quelli dove può cominciare una funzione. È una
        stima per eccesso: un indirizzo in più produce solo una funzione C mai chiamata."""
        bers = self.bersagli_di_chiamata()
        trovati = set(self._immediati)
        codice = self.pe.sezioni_di_codice()
        for s in self.pe.sezioni:
            if s in codice:
                continue
            dati = self.pe.dati[s.posizione:s.posizione + min(s.su_file, s.dimensione)]
            for k in range(0, len(dati) - 3, 4):
                v = struct.unpack_from('<I', dati, k)[0]
                if self.nel_codice(v):
                    trovati.add(v)
        return sorted(v for v in trovati if v not in bers and self._sembra_un_inizio(v))

    def pulizia(self, ingresso):
        """Byte di argomenti che la funzione toglie dallo stack al ritorno (`ret n`); 0 se non si sa."""
        if ingresso not in self._pulizia:
            try:
                f = self.scopri(ingresso)
                n = max([i.op[0].imm & 0xffff for i in f.istr.values() if i.mn in ('ret', 'retn') and i.op] or [0])
            except NonTradotta:
                n = 0
            self._pulizia[ingresso] = n
        return self._pulizia[ingresso]

    # --- scoperta di una funzione --------------------------------------------------------------
    def scopri(self, ingresso):
        if not self.nel_codice(ingresso):
            raise NonTradotta('indirizzo 0x%x fuori dal codice' % ingresso)
        f = Funzione(ingresso)
        bersagli = self.bersagli_di_chiamata()
        riscritti = self.riscritti
        coda = [ingresso]
        f.etichette.add(ingresso)
        while coda:
            ind = coda.pop()
            precedenti = []
            while ind not in f.istr:
                if self.esclusa(ind):
                    raise NonTradotta('entra in una zona esclusa')
                dati = self.leggi(ind, 16)
                dec = list(self.md.disasm(dati, ind, 1)) if dati else []
                if not dec:
                    raise NonTradotta('byte non decodificabili')
                i = Istr(dec[0])
                f.istr[ind] = i
                if len(f.istr) > 20000:
                    raise NonTradotta('funzione troppo lunga (più di 20000 istruzioni)')
                seguente = ind + i.dim
                mn = i.mn
                if mn in ('ret', 'retn'):
                    break
                if mn in ('int3', 'hlt', 'ud2'):
                    break
                if mn == 'jmp':
                    o = i.op[0]
                    if o.tipo == 'imm':
                        d = o.imm & 0xffffffff
                        if d != ingresso and d in bersagli and d not in f.istr:
                            i.coda = d
                            f.chiamate.add(d)
                        else:
                            i.succ = [d]
                            f.etichette.add(d)
                            coda.append(d)
                    else:
                        tab = self._tabella_di_salto(f, i, precedenti)
                        if tab:
                            i.tabella = tab
                            i.succ = sorted(set(tab))
                            f.etichette.update(i.succ)
                            coda.extend(i.succ)
                        else:
                            imp = self._importata(o)
                            if imp:
                                f.importate.add(imp)
                            else:
                                f.indirette += 1
                    break
                if mn == 'call':
                    o = i.op[0]
                    if o.tipo == 'imm':
                        f.chiamate.add(o.imm & 0xffffffff)
                    else:
                        imp = self._importata(o)
                        if imp:
                            f.importate.add(imp)
                        else:
                            f.indirette += 1
                elif mn[0] == 'j' or mn in ('loop', 'loope', 'loopne'):
                    d = i.op[0].imm & 0xffffffff
                    i.succ = [d]
                    f.etichette.add(d)
                    coda.append(d)
                if 0xd8 <= i.opcode <= 0xdf:
                    f.x87 += 1
                    if i.opcode == 0xd9 and i.modrm in TRASCENDENTI:
                        f.trascendenti.add(TRASCENDENTI[i.modrm])
                if riscritti:
                    toccati = [k for k in range(ind, seguente) if k in riscritti]
                    if toccati and not self._operandi_variabili(i, toccati) and f.riscritto is None:
                        f.riscritto = toccati[0]
                i.succ = [seguente] + i.succ
                precedenti.append(i)
                ind = seguente
            else:
                f.etichette.add(ind)
        return f

    def _operandi_variabili(self, i, toccati):
        """Codice che si modifica da solo, nel caso più comune (i "0x12345678" dei cicli di disegno,
        riempiti all'avvio con gli indirizzi delle tabelle): se altro codice riscrive solo lo
        spostamento dell'operando in memoria o il valore immediato, il C lo legge dalla memoria
        quando gira. Vero se è così (e segna gli operandi); falso per tutto il resto."""
        if i.mn in _MAI_VARIABILI or i.mn.startswith('j') or 0xd8 <= i.opcode <= 0xdf:
            return False
        dentro = lambda campo: campo and all(campo[0] <= k < campo[0] + campo[1] for k in toccati)
        def segna(tipo, campo):
            for o in i.op:
                if o.tipo == tipo and (tipo == 'imm' or o.seg is None or o.seg in ('ds', 'es', 'ss')):
                    o.variabile = campo
                    return True
            return False
        disp = [k for k in toccati if i.campo_disp and i.campo_disp[0] <= k < i.campo_disp[0] + i.campo_disp[1]]
        imm = [k for k in toccati if k not in disp]
        if imm and not dentro(i.campo_imm):
            return False
        if disp and not segna('mem', i.campo_disp):
            return False
        if imm and not segna('imm', i.campo_imm):
            return False
        return True

    def _importata(self, o):
        if o.tipo == 'mem' and not o.base and not o.indice and not o.seg:
            return self.pe.importate.get(o.disp & 0xffffffff)
        return None

    def _tabella_di_salto(self, f, i, precedenti):
        o = i.op[0]
        if o.tipo != 'mem' or o.scala != 4 or not o.indice or o.base or o.seg:
            return None
        tab = o.disp & 0xffffffff
        if self.u32(tab) is None:
            return None
        quante, byte_tab = None, None
        for p in reversed(precedenti[-10:]):
            if p.mn in ('mov', 'movzx') and len(p.op) == 2 and p.op[1].tipo == 'mem' and p.op[1].dim == 1 \
                    and not p.op[1].indice and p.op[1].base and self.nel_codice(p.op[1].disp & 0xffffffff):
                byte_tab = p.op[1].disp & 0xffffffff
            if p.mn == 'cmp' and p.op[1].tipo == 'imm':
                quante = (p.op[1].imm & 0xffffffff) + 1
                break
        if quante is not None and byte_tab is not None:
            indici = self.leggi(byte_tab, quante)
            quante = max(indici) + 1 if indici else None
        if quante is not None and quante <= 4096:
            voci = [self.u32(tab + 4 * k) for k in range(quante)]
            if all(v is not None and self.nel_codice(v) for v in voci):
                return voci
        # nessun limite riconosciuto (codice scritto a mano, tabelle usate anche all'indietro):
        # si prendono le voci vicine che puntano a codice nei dintorni della funzione
        def buona(k):
            v = self.u32(tab + 4 * k)
            return v is not None and self.nel_codice(v) and abs(v - f.ingresso) <= 0x10000 \
                and tab + 4 * k not in f.istr
        voci, k = [], 0
        if not buona(0) and buona(1):                  # la voce 0 può non esistere (indice mai nullo)
            k = 1
        while k < 512 and buona(k):
            voci.append(self.u32(tab + 4 * k))
            k += 1
        k = -1
        while k > -64 and buona(k):
            voci.append(self.u32(tab + 4 * k))
            k -= 1
        return voci or None

    # --- flag vivi -----------------------------------------------------------------------------
    @staticmethod
    def _flag(i):
        """(usati, definiti di sicuro, definiti forse) dall'istruzione."""
        mn = i.mn
        n, t = frozenset(), TUTTI
        if mn in ('add', 'sub', 'cmp', 'and', 'or', 'xor', 'test', 'neg', 'imul', 'mul', 'div', 'idiv',
                  'xadd', 'cmpxchg'):
            return n, t, n
        if mn in ('adc', 'sbb'):
            return frozenset('c'), t, n
        if mn in ('inc', 'dec'):
            return n, frozenset('pazso'), n
        if mn in ('shl', 'sal', 'shr', 'sar', 'shld', 'shrd'):
            fisso = i.op[-1].tipo == 'imm' and (i.op[-1].imm & 31)
            return (n, t, n) if fisso else (n, n, t)
        if mn in ('rol', 'ror'):
            return n, n, frozenset('co')
        if mn in ('rcl', 'rcr'):
            return frozenset('c'), n, frozenset('co')
        if mn in ('bt', 'bts', 'btr', 'btc'):
            return n, frozenset('c'), n
        if mn in ('bsf', 'bsr'):
            return n, frozenset('z'), n
        if mn == 'sahf':
            return n, frozenset('cpazs'), n
        if mn == 'lahf':
            return frozenset('cpazs'), n, n
        if mn in ('clc', 'stc'):
            return n, frozenset('c'), n
        if mn == 'cmc':
            return frozenset('c'), frozenset('c'), n
        if mn in STRINGHE and STRINGHE[mn][0] in ('scas', 'cmps'):
            return (n, n, t) if i.pref else (n, t, n)
        if mn in ('call',):
            return n, t, n
        if mn in ('loope', 'loopne'):
            return frozenset('z'), n, n
        for pref in ('set', 'cmov', 'j'):
            if mn.startswith(pref) and mn not in ('jmp', 'jecxz', 'jcxz'):
                c = _cond_di(mn, pref)
                if c:
                    return frozenset(CONDIZIONI[c][1]), n, n
        return n, n, n

    def _vivi(self, f):
        info = {a: self._flag(i) for a, i in f.istr.items()}
        entrata = {a: frozenset() for a in f.istr}
        cambiato = True
        ordine = sorted(f.istr, reverse=True)
        while cambiato:
            cambiato = False
            for a in ordine:
                i = f.istr[a]
                uscita = frozenset()
                for s in i.succ:
                    uscita |= entrata.get(s, frozenset())
                i.vivi = uscita
                usa, sicuri, _ = info[a]
                nuovo = usa | (uscita - sicuri)
                if nuovo != entrata[a]:
                    entrata[a] = nuovo
                    cambiato = True

    # --- operandi ------------------------------------------------------------------------------
    def _indirizzo(self, o):
        if o.seg and o.seg not in ('ds', 'es', 'ss', 'cs', 'fs'):
            raise NonTradotta('segmento %s' % o.seg)
        parti = ['X.fs'] if o.seg == 'fs' else []
        if o.base:
            parti.append(REGISTRI_C[o.base])
        if o.indice:
            parti.append(REGISTRI_C[o.indice] + (' * %d' % o.scala if o.scala != 1 else ''))
        if o.variabile:
            a, n = o.variabile
            parti.append('M32(0x%xu)' % a if n == 4 else '(uint32_t)(int%d_t)M%d(0x%xu)' % (n * 8, n * 8, a))
            return ' + '.join(parti)
        if o.disp or not parti:
            d = o.disp
            if parti and d < 0:
                return ' + '.join(parti) + ' - 0x%x' % -d
            parti.append('0x%xu' % (d & 0xffffffff))
        return ' + '.join(parti)

    def _leggi(self, o, dim=None):
        if o.tipo == 'reg':
            if o.reg not in REGISTRI_C:
                raise NonTradotta('registro %s' % o.reg)
            return REGISTRI_C[o.reg]
        if o.tipo == 'imm':
            if o.variabile:
                a, n = o.variabile
                v = 'M%d(0x%xu)' % (n * 8, a)
                d = dim or o.dim
                if n < d:                                   # immediato più corto: esteso col segno
                    v = '(uint%d_t)(int%d_t)%s' % (d * 8, n * 8, v)
                return '(%s & 0x%xu)' % (v, _maschera(d))
            return '0x%xu' % (o.imm & _maschera(dim or o.dim))
        if o.dim not in (1, 2, 4):
            raise NonTradotta('operando in memoria da %d byte' % o.dim)
        return 'M%d(%s)' % (o.dim * 8, self._indirizzo(o))

    def _scrivi(self, o, espr):
        return '%s = %s;' % (self._leggi(o), espr)

    # --- traduzione di un'istruzione -------------------------------------------------------------
    def _flag_comuni(self, v, bit, r='r'):
        out = []
        if 'z' in v:
            out.append('zf = %s == 0;' % r)
        if 's' in v:
            out.append('sf = %s >> %d;' % (r, bit - 1))
        if 'p' in v:
            out.append('pf = x86_par(%s);' % r)
        return out

    def _istruzione(self, f, i):
        mn, op, v = i.mn, i.op, i.vivi
        L = []
        seguente = i.ind + i.dim
        if 0xd8 <= i.opcode <= 0xdf and mn not in ('wait',):
            if mn in ('fnstenv', 'fnsave'):             # l'ambiente salvato non è quello di un x87 vero
                f.macchina.add(mn)
            return self._x87(i)
        if mn in ('nop', 'wait', 'fwait'):
            return []
        if mn == 'mov':
            return [self._scrivi(op[0], self._leggi(op[1], op[0].dim))]
        if mn in ('movzx', 'movsx'):
            s = self._leggi(op[1])
            if mn == 'movsx':
                s = '(int%d_t)(int%d_t)%s' % (op[0].dim * 8, op[1].dim * 8, s)
            return [self._scrivi(op[0], s)]
        if mn == 'lea':
            return [self._scrivi(op[0], self._indirizzo(op[1]))]
        if mn in ARITMETICHE:
            bit = op[0].dim * 8
            T = 'uint%d_t' % bit
            L.append('%s a = %s, b = %s;' % (T, self._leggi(op[0]), self._leggi(op[1], op[0].dim)))
            somma = mn in ('add', 'adc')
            if mn in ('adc', 'sbb'):
                L.append('uint64_t w = (uint64_t)a %s b %s cf;' % ('+' if somma else '-', '+' if somma else '-'))
                L.append('%s r = (%s)w;' % (T, T))
                carry = '(w >> %d) & 1' % bit
            elif mn == 'add':
                L.append('%s r = a + b;' % T)
                carry = 'r < a'
            elif mn in ('sub', 'cmp'):
                L.append('%s r = a - b;' % T)
                carry = 'a < b'
            else:
                L.append('%s r = a %s b;' % (T, {'and': '&', 'test': '&', 'or': '|', 'xor': '^'}[mn]))
                carry = '0'
            logica = mn in ('and', 'or', 'xor', 'test')
            if 'o' in v:
                if logica:
                    L.append('of = 0;')
                elif somma:
                    L.append('of = ((a ^ r) & (b ^ r)) >> %d & 1;' % (bit - 1))
                else:
                    L.append('of = ((a ^ b) & (a ^ r)) >> %d & 1;' % (bit - 1))
            if 'a' in v:
                L.append('af = %s;' % ('0' if logica else '((a ^ b ^ r) >> 4) & 1'))
            if 'c' in v:
                L.append('cf = %s;' % carry)
            L += self._flag_comuni(v, bit)
            if mn not in ('cmp', 'test'):
                L.append(self._scrivi(op[0], 'r'))
            return L
        if mn in ('inc', 'dec', 'neg', 'not'):
            bit = op[0].dim * 8
            T = 'uint%d_t' % bit
            msb = '0x%xu' % (1 << (bit - 1))
            L.append('%s a = %s;' % (T, self._leggi(op[0])))
            L.append('%s r = %s;' % (T, {'inc': 'a + 1', 'dec': 'a - 1', 'neg': '-a', 'not': '~a'}[mn]))
            if mn != 'not':
                if 'o' in v:
                    L.append('of = %s == %s;' % ('a' if mn == 'dec' else 'r', msb))
                if 'a' in v:
                    L.append('af = ((a ^ r) >> 4) & 1;')
                if mn == 'neg' and 'c' in v:
                    L.append('cf = a != 0;')
                L += self._flag_comuni(v, bit)
            L.append(self._scrivi(op[0], 'r'))
            return L
        if mn in SCORRIMENTI:
            return self._scorrimento(i)
        if mn in ('shld', 'shrd'):
            if op[0].dim != 4:
                raise NonTradotta('%s a %d bit' % (mn, op[0].dim * 8))
            L.append('uint32_t a = %s, b = %s, r; unsigned n = %s & 31;' % (
                self._leggi(op[0]), self._leggi(op[1]), self._leggi(op[2], 1)))
            L.append('if (n) {')
            if mn == 'shld':
                L.append('r = (a << n) | (b >> (32 - n));')
                c = '(a >> (32 - n)) & 1'
            else:
                L.append('r = (a >> n) | (b << (32 - n));')
                c = '(a >> (n - 1)) & 1'
            if 'c' in v:
                L.append('cf = %s;' % c)
            if 'o' in v:
                L.append('of = ((a ^ r) >> 31) & 1;')
            L += self._flag_comuni(v, 32)
            L.append(self._scrivi(op[0], 'r'))
            L.append('}')
            return L
        if mn in ('mul', 'imul', 'div', 'idiv'):
            return self._moltiplica_dividi(i)
        if mn == 'cdq':
            return ['EDX = (EAX & 0x80000000u) ? 0xffffffffu : 0;']
        if mn == 'cwde':
            return ['EAX = (uint32_t)(int32_t)(int16_t)AX;']
        if mn == 'cbw':
            return ['AX = (uint16_t)(int16_t)(int8_t)AL;']
        if mn == 'cwd':
            return ['DX = (AX & 0x8000) ? 0xffff : 0;']
        if mn == 'xchg':
            bit = op[0].dim * 8
            return ['uint%d_t a = %s;' % (bit, self._leggi(op[0])), self._scrivi(op[0], self._leggi(op[1])),
                    self._scrivi(op[1], 'a')]
        if mn == 'bswap':
            return [self._scrivi(op[0], '__builtin_bswap32(%s)' % self._leggi(op[0]))]
        if mn == 'push':
            o = op[0]
            if o.tipo == 'imm':
                return ['PUSH32(0x%xu);' % (o.imm & 0xffffffff)]
            if o.dim not in (2, 4):
                raise NonTradotta('push da %d byte' % o.dim)
            return ['PUSH%d(%s);' % (o.dim * 8, self._leggi(o))]
        if mn == 'pop':
            o = op[0]
            if o.dim not in (2, 4):
                raise NonTradotta('pop da %d byte' % o.dim)
            return ['POP%d(%s);' % (o.dim * 8, self._leggi(o))]
        if mn in ('pushal', 'pushad'):
            return ['{ uint32_t s = ESP; PUSH32(EAX); PUSH32(ECX); PUSH32(EDX); PUSH32(EBX); PUSH32(s); '
                    'PUSH32(EBP); PUSH32(ESI); PUSH32(EDI); }']
        if mn in ('popal', 'popad'):
            return ['POP32(EDI); POP32(ESI); POP32(EBP); ESP += 4; POP32(EBX); POP32(EDX); POP32(ECX); POP32(EAX);']
        if mn == 'leave':
            return ['ESP = EBP;', 'POP32(EBP);']
        if mn in ('ret', 'retn'):
            extra = (op[0].imm & 0xffff) if op else 0
            return ['ESP += %d;' % (4 + extra), 'return;']
        if mn == 'call':
            o = op[0]
            if o.tipo == 'imm' and self.locali and not self.banco:
                corpo = self._in_linea(o.imm & 0xffffffff)
                if corpo is not None:
                    return corpo
            imp = self._importata(o) if o.tipo != 'imm' else None
            if o.tipo != 'imm' and not imp:
                # La destinazione va letta prima di mettere sullo stack l'indirizzo di ritorno:
                # con `call [esp+n]` (o `call esp`) dopo sarebbe un'altra casella.
                return L + ['uint32_t dest = %s;' % self._leggi(o), 'PUSH32(0x%xu);' % seguente, 'x86_chiama(dest);']
            L.append('PUSH32(0x%xu);' % seguente)
            L.append('%s();' % _nome_importata(imp) if imp else (self.chiamata + '();') % (o.imm & 0xffffffff))
            return L
        if mn == 'jmp':
            o = op[0]
            if i.coda is not None:
                return [(self.chiamata + '();') % i.coda, 'return;']
            if o.tipo == 'imm':
                return ['goto L_%06x;' % (o.imm & 0xffffffff)]
            if i.tabella:
                L.append('switch (M32(%s)) {' % self._indirizzo(o))
                for d in sorted(set(i.tabella)):
                    L.append('case 0x%xu: goto L_%06x;' % (d, d))
                L.append('default: x86_eccezione(6); return;')
                L.append('}')
                return L
            imp = self._importata(o)
            return ['%s();' % _nome_importata(imp) if imp else 'x86_chiama(%s);' % self._leggi(o), 'return;']
        if mn in ('jecxz', 'jcxz'):
            return ['if (!%s) goto L_%06x;' % ('ECX' if mn == 'jecxz' else 'CX', op[0].imm & 0xffffffff)]
        if mn in ('loop', 'loope', 'loopne'):
            extra = {'loop': '', 'loope': ' && zf', 'loopne': ' && !zf'}[mn]
            return ['if (--ECX%s) goto L_%06x;' % (extra, op[0].imm & 0xffffffff)]
        if mn[0] == 'j':
            c = _cond_di(mn, 'j')
            if c:
                return ['if (%s) goto L_%06x;' % (CONDIZIONI[c][0], op[0].imm & 0xffffffff)]
        if mn.startswith('set'):
            c = _cond_di(mn, 'set')
            if c:
                return [self._scrivi(op[0], CONDIZIONI[c][0])]
        if mn.startswith('cmov'):
            c = _cond_di(mn, 'cmov')
            if c:
                return ['if (%s) %s' % (CONDIZIONI[c][0], self._scrivi(op[0], self._leggi(op[1])))]
        if mn in ('bt', 'bts', 'btr', 'btc'):
            if op[0].tipo != 'reg' and op[1].tipo != 'imm':
                raise NonTradotta('%s su memoria con indice in un registro' % mn)
            bit = op[0].dim * 8
            L.append('uint%d_t a = %s; unsigned n = %s & %d;' % (bit, self._leggi(op[0]), self._leggi(op[1], 1)
                                                                  if op[1].tipo == 'imm' else self._leggi(op[1]),
                                                                  bit - 1))
            if 'c' in v:
                L.append('cf = (a >> n) & 1;')
            if mn != 'bt':
                oper = {'bts': 'a | (1u << n)', 'btr': 'a & ~(1u << n)', 'btc': 'a ^ (1u << n)'}[mn]
                L.append(self._scrivi(op[0], oper))
            return L
        if mn in ('bsf', 'bsr'):
            if op[0].dim != 4:
                raise NonTradotta('%s a 16 bit' % mn)
            fn = '__builtin_ctz(a)' if mn == 'bsf' else '31 - __builtin_clz(a)'
            L.append('uint32_t a = %s;' % self._leggi(op[1]))
            L.append('if (a) { %s%s } %s' % ('zf = 0; ' if 'z' in v else '', self._scrivi(op[0], fn),
                                           'else zf = 1;' if 'z' in v else ''))
            return L
        if mn == 'sahf':
            for nome, pos in (('c', 0), ('p', 2), ('a', 4), ('z', 6), ('s', 7)):
                if nome in v:
                    L.append('%sf = (AH >> %d) & 1;' % (nome, pos))
            return L
        if mn == 'lahf':
            return ['AH = (uint8_t)(cf | 2 | (pf << 2) | (af << 4) | (zf << 6) | (sf << 7));']
        if mn in ('cld', 'std'):
            return ['X.df = %d;' % (mn == 'std')]
        if mn in ('clc', 'stc'):
            return ['cf = %d;' % (mn == 'stc')] if 'c' in v else []
        if mn == 'cmc':
            return ['cf = !cf;']
        if mn in ('xlatb', 'xlat'):
            return ['AL = M8(EBX + AL);']
        if mn == 'int3':
            return ['x86_eccezione(3);', 'return;']
        if mn in STRINGHE:
            return self._stringa(i)
        if mn in ('pushaw', 'popaw'):
            if mn == 'pushaw':
                return ['{ uint16_t s = SP; PUSH16(AX); PUSH16(CX); PUSH16(DX); PUSH16(BX); PUSH16(s); '
                        'PUSH16(BP); PUSH16(SI); PUSH16(DI); }']
            return ['POP16(DI); POP16(SI); POP16(BP); ESP += 2; POP16(BX); POP16(DX); POP16(CX); POP16(AX);']
        # Istruzioni che chiedono qualcosa alla macchina: la risposta la dà chi usa il C prodotto.
        if mn == 'rdtsc':
            f.macchina.add(mn)
            return ['uint64_t t = x86_rdtsc();', 'EAX = (uint32_t)t;', 'EDX = (uint32_t)(t >> 32);']
        if mn == 'cpuid':
            f.macchina.add(mn)
            return ['x86_cpuid();']
        if mn in ('in', 'out') and len(op) == 2:
            f.macchina.add(mn)
            dato, porta = (op[0], op[1]) if mn == 'in' else (op[1], op[0])
            if dato.tipo == 'reg' and porta.tipo in ('imm', 'reg'):
                p = '0x%xu' % (porta.imm & 0xffff) if porta.tipo == 'imm' else 'DX'
                if mn == 'in':
                    return [self._scrivi(dato, 'x86_in(%s, %d)' % (p, dato.dim))]
                return ['x86_out(%s, %s, %d);' % (p, self._leggi(dato), dato.dim)]
        raise NonTradotta('istruzione %s' % mn)

    def _scorrimento(self, i):
        mn, op, v = i.mn, i.op, i.vivi
        bit = op[0].dim * 8
        T = 'uint%d_t' % bit
        fisso = op[1].tipo == 'imm'
        L = ['%s a = %s, r; unsigned n = %s & 31;' % (T, self._leggi(op[0]), self._leggi(op[1], 1))]
        if fisso and not op[1].imm & 31:
            return []
        if not fisso:
            L.append('if (n) {')
        if mn in ('shl', 'sal'):
            L.append('r = (%s)((uint64_t)a << n);' % T)
            if 'c' in v:
                L.append('cf = ((uint64_t)a << n) >> %d & 1;' % bit)
            if 'o' in v:
                L.append('of = (r >> %d) ^ (((uint64_t)a << n) >> %d & 1);' % (bit - 1, bit))
        elif mn == 'shr':
            L.append('r = (%s)((uint32_t)a >> n);' % T)
            if 'c' in v:
                L.append('cf = ((uint32_t)a >> (n - 1)) & 1;')
            if 'o' in v:
                L.append('of = ((((uint32_t)a >> (n - 1)) ^ r) >> %d) & 1;' % (bit - 1))
        elif mn == 'sar':
            L.append('r = (%s)((int32_t)(int%d_t)a >> n);' % (T, bit))
            if 'c' in v:
                L.append('cf = ((int32_t)(int%d_t)a >> (n - 1)) & 1;' % bit)
            if 'o' in v:
                L.append('of = 0;')
        elif mn in ('rol', 'ror'):
            L.append('{ unsigned m = n %% %d;' % bit)
            if mn == 'rol':
                L.append('r = m ? (%s)((a << m) | (a >> (%d - m))) : a; }' % (T, bit))
                if 'c' in v:
                    L.append('cf = r & 1;')
                if 'o' in v:
                    L.append('of = ((r >> %d) ^ r) & 1;' % (bit - 1))
            else:
                L.append('r = m ? (%s)((a >> m) | (a << (%d - m))) : a; }' % (T, bit))
                if 'c' in v:
                    L.append('cf = r >> %d;' % (bit - 1))
                if 'o' in v:
                    L.append('of = ((r >> %d) ^ (r >> %d)) & 1;' % (bit - 1, bit - 2))
        else:                                           # rcl, rcr: rotazione a bit+1 bit con il riporto
            L.append('{ uint64_t w = ((uint64_t)cf << %d) | a; unsigned m = n %% %d;' % (bit, bit + 1))
            if mn == 'rcl':
                L.append('if (m) w = (w << m) | (w >> (%d - m));' % (bit + 1))
            else:
                L.append('if (m) w = (w >> m) | (w << (%d - m));' % (bit + 1))
            L.append('r = (%s)w; cf = (w >> %d) & 1; }' % (T, bit))
            if 'o' in v:
                if mn == 'rcl':
                    L.append('of = (r >> %d) ^ cf;' % (bit - 1))
                else:
                    L.append('of = ((r >> %d) ^ (r >> %d)) & 1;' % (bit - 1, bit - 2))
        if mn in ('shl', 'sal', 'shr', 'sar'):
            if 'a' in v:
                L.append('af = 0;')
            L += self._flag_comuni(v, bit)
        L.append(self._scrivi(op[0], 'r'))
        if not fisso:
            L.append('}')
        return L

    def _moltiplica_dividi(self, i):
        mn, op, v = i.mn, i.op, i.vivi
        L = []
        co = [f for f in 'co' if f in v]

        def metti(espr):
            return ['%sf = %s;' % (f, espr) for f in co]
        if mn == 'imul' and len(op) >= 2:
            bit = op[0].dim * 8
            a, b = (op[1], op[2]) if len(op) == 3 else (op[0], op[1])
            L.append('int64_t w = (int64_t)(int%d_t)%s * (int%d_t)%s;' % (bit, self._leggi(a), bit,
                                                                         self._leggi(b, op[0].dim)))
            L += metti('w != (int%d_t)w' % bit)
            L.append(self._scrivi(op[0], '(uint%d_t)w' % bit))
            return L
        bit = op[0].dim * 8
        s = self._leggi(op[0])
        if mn in ('mul', 'imul'):
            if bit == 8:
                L.append('AX = (uint16_t)(%s);' % ('AL * %s' % s if mn == 'mul' else '(int8_t)AL * (int8_t)%s' % s))
                L += metti('AH != 0' if mn == 'mul' else '(int16_t)AX != (int8_t)AL')
            elif bit == 16:
                L.append('uint32_t w = (uint32_t)(%s);' % ('AX * %s' % s if mn == 'mul'
                                                           else '(int16_t)AX * (int16_t)%s' % s))
                L.append('AX = (uint16_t)w; DX = (uint16_t)(w >> 16);')
                L += metti('DX != 0' if mn == 'mul' else '(int32_t)w != (int16_t)w')
            else:
                if mn == 'mul':
                    L.append('uint64_t w = (uint64_t)EAX * %s;' % s)
                else:
                    L.append('int64_t w = (int64_t)(int32_t)EAX * (int32_t)%s;' % s)
                L.append('EAX = (uint32_t)w; EDX = (uint32_t)((uint64_t)w >> 32);')
                L += metti('EDX != 0' if mn == 'mul' else 'w != (int32_t)w')
            return L
        segno = mn == 'idiv'
        if bit == 8:
            L.append('%s n = %sAX; %s d = %s%s;' % ('int32_t' if segno else 'uint32_t', '(int16_t)' if segno else '',
                                                    'int32_t' if segno else 'uint32_t', '(int8_t)' if segno else '', s))
            L.append('if (!d) { x86_eccezione(0); return; }')
            L.append('AL = (uint8_t)(n / d); AH = (uint8_t)(n % d);')
        elif bit == 16:
            L.append('%s n = (%s)(((uint32_t)DX << 16) | AX); %s d = %s%s;' % (
                'int32_t' if segno else 'uint32_t', 'int32_t' if segno else 'uint32_t',
                'int32_t' if segno else 'uint32_t', '(int16_t)' if segno else '', s))
            L.append('if (!d) { x86_eccezione(0); return; }')
            L.append('AX = (uint16_t)(n / d); DX = (uint16_t)(n % d);')
        else:
            L.append('%s n = (%s)(((uint64_t)EDX << 32) | EAX); %s d = %s%s;' % (
                'int64_t' if segno else 'uint64_t', 'int64_t' if segno else 'uint64_t',
                'int64_t' if segno else 'uint64_t', '(int32_t)' if segno else '', s))
            L.append('if (!d) { x86_eccezione(0); return; }')
            L.append('EAX = (uint32_t)(n / d); EDX = (uint32_t)(n % d);')
        return L

    def _stringa(self, i):
        tipo, dim = STRINGHE[i.mn]
        v = i.vivi
        bit = dim * 8
        rep = i.pref[0] if i.pref else None
        if rep not in (None, 'rep', 'repe', 'repne', 'repz', 'repnz'):
            raise NonTradotta('prefisso %s' % rep)
        acc = {1: 'AL', 2: 'AX', 4: 'EAX'}[dim]
        passo = '(X.df ? -%d : %d)' % (dim, dim)
        if tipo == 'movs':
            corpo = ['M%d(EDI) = M%d(ESI); ESI += %s; EDI += %s;' % (bit, bit, passo, passo)]
        elif tipo == 'stos':
            corpo = ['M%d(EDI) = %s; EDI += %s;' % (bit, acc, passo)]
        elif tipo == 'lods':
            corpo = ['%s = M%d(ESI); ESI += %s;' % (acc, bit, passo)]
        else:
            if tipo == 'scas':
                corpo = ['uint%d_t a = %s, b = M%d(EDI), r = a - b; EDI += %s;' % (bit, acc, bit, passo)]
            else:
                corpo = ['uint%d_t a = M%d(ESI), b = M%d(EDI), r = a - b; ESI += %s; EDI += %s;' % (
                    bit, bit, bit, passo, passo)]
            vv = v | (frozenset('z') if rep else frozenset())
            if 'o' in vv:
                corpo.append('of = ((a ^ b) & (a ^ r)) >> %d & 1;' % (bit - 1))
            if 'a' in vv:
                corpo.append('af = ((a ^ b ^ r) >> 4) & 1;')
            if 'c' in vv:
                corpo.append('cf = a < b;')
            corpo += self._flag_comuni(vv, bit)
        if not rep:
            return corpo
        L = ['while (ECX) {'] + corpo + ['ECX--;']
        if tipo in ('scas', 'cmps'):
            L.append('if (%szf) break;' % ('!' if rep in ('rep', 'repe', 'repz') else ''))
        L.append('}')
        return L

    def _x87(self, i):
        oc, modrm = i.opcode, i.modrm
        r, k = (modrm >> 3) & 7, modrm & 7
        nome = lambda n: 'ST(%d)' % n                                   # noqa: E731
        aritm = {0: '%s = %s + %s;', 1: '%s = %s * %s;', 4: '%s = %s - %s;', 5: '%s = %s - %s;',
                 6: '%s = x86_fdiv(%s, %s);', 7: '%s = x86_fdiv(%s, %s);'}
        if modrm >= 0xc0:
            if oc == 0xd8:
                if r in (2, 3):
                    return ['x86_fcom(ST(0), %s);' % nome(k)] + (['x86_fpop();'] if r == 3 else [])
                a, b = ('ST(0)', nome(k)) if r not in (5, 7) else (nome(k), 'ST(0)')
                return [aritm[r] % ('ST(0)', a, b)]
            if oc in (0xdc, 0xde):
                if oc == 0xde and modrm == 0xd9:
                    return ['x86_fcom(ST(0), ST(1));', 'x86_fpop();', 'x86_fpop();']
                if r in (2, 3):
                    raise NonTradotta('codifica x87 %02x %02x' % (oc, modrm))
                a, b = (nome(k), 'ST(0)') if r not in (4, 6) else ('ST(0)', nome(k))
                return [aritm[r] % (nome(k), a, b)] + (['x86_fpop();'] if oc == 0xde else [])
            if oc == 0xd9:
                if r == 0:
                    return ['x86_fpush(%s);' % nome(k)]
                if r == 1:
                    return ['{ x86_fl t = ST(0); ST(0) = %s; %s = t; }' % (nome(k), nome(k))]
                semplici = {
                    0xd0: [], 0xe0: ['ST(0) = -ST(0);'], 0xe1: ['ST(0) = X86_LM(fabs)(ST(0));'],
                    0xe4: ['x86_fcom(ST(0), 0.0L);'], 0xe5: ['x86_fxam(ST(0));'],
                    0xe8: ['x86_fpush(1.0L);'], 0xee: ['x86_fpush(0.0L);'],
                    0xe9: ['x86_fpush(3.32192809488736234787031942948939018L);'],
                    0xea: ['x86_fpush(1.44269504088896340735992468100189214L);'],
                    0xeb: ['x86_fpush(3.14159265358979323846264338327950288L);'],
                    0xec: ['x86_fpush(0.301029995663981195213738894724493027L);'],
                    0xed: ['x86_fpush(0.693147180559945309417232121458176568L);'],
                    0xf0: ['ST(0) = x86_f2xm1(ST(0));'],
                    0xf1: ['x86_op_fyl2x();'],
                    0xf2: ['x86_op_fptan();'],
                    0xf3: ['ST(1) = x86_fpatan(ST(1), ST(0));', 'x86_fpop();'],
                    0xf5: ['ST(0) = x86_fprem(ST(0), ST(1), 1);'],
                    0xf8: ['ST(0) = x86_fprem(ST(0), ST(1), 0);'],
                    0xfa: ['ST(0) = x86_fsqrt(ST(0));'],
                    0xfb: ['x86_op_fsincos();'],
                    0xfc: ['ST(0) = x86_arrotonda(ST(0));'],
                    0xfd: ['x86_op_fscale();'],
                    0xfe: ['x86_op_fsin();'], 0xff: ['x86_op_fcos();'],
                    0xf6: ['X.ftop = (X.ftop - 1) & 7;'], 0xf7: ['X.ftop = (X.ftop + 1) & 7;'],
                }
                if modrm in semplici:
                    return semplici[modrm]
            if oc == 0xda and modrm == 0xe9:
                return ['x86_fcom(ST(0), ST(1));', 'x86_fpop();', 'x86_fpop();']
            if oc == 0xdb and modrm == 0xe2:
                return ['x86_fnclex();']
            if oc == 0xdb and modrm == 0xe3:
                return ['x86_finit();']
            if oc == 0xdd:
                if r == 0:
                    return []
                if r in (2, 3):
                    return ['%s = ST(0);' % nome(k)] + (['x86_fpop();'] if r == 3 else [])
                if r in (4, 5):
                    return ['x86_fcom(ST(0), %s);' % nome(k)] + (['x86_fpop();'] if r == 5 else [])
            if oc == 0xdf and modrm == 0xe0:
                return ['AX = x86_fnstsw();']
            raise NonTradotta('codifica x87 %02x %02x' % (oc, modrm))
        mem = [o for o in i.op if o.tipo == 'mem']
        if not mem:
            raise NonTradotta('codifica x87 %02x %02x' % (oc, modrm))
        a = self._indirizzo(mem[0])
        if oc in (0xd8, 0xdc, 0xda, 0xde):
            val = {0xd8: 'MF32(%s)', 0xdc: 'MF64(%s)', 0xda: '(int32_t)M32(%s)', 0xde: '(int16_t)M16(%s)'}[oc] % a
            if r in (2, 3):
                return ['x86_fcom(ST(0), %s);' % val] + (['x86_fpop();'] if r == 3 else [])
            x, y = ('ST(0)', '(x86_fl)' + val) if r not in (5, 7) else ('(x86_fl)' + val, 'ST(0)')
            return [aritm[r] % ('ST(0)', x, y)]
        pop = ['x86_fpop();']
        tab = {
            (0xd9, 0): ['x86_fpush(MF32(%s));' % a],
            (0xd9, 2): ['MF32(%s) = (float)ST(0);' % a],
            (0xd9, 3): ['MF32(%s) = (float)ST(0);' % a] + pop,
            (0xd9, 5): ['x86_fldcw(M16(%s));' % a],
            (0xd9, 7): ['M16(%s) = X.fcw;' % a],
            (0xd9, 4): ['x86_fldenv(%s);' % a], (0xd9, 6): ['x86_fnstenv(%s);' % a],
            (0xdd, 4): ['x86_frstor(%s);' % a], (0xdd, 6): ['x86_fnsave(%s);' % a],
            (0xdb, 0): ['x86_fpush((int32_t)M32(%s));' % a],
            (0xdb, 2): ['M32(%s) = x86_fist32(ST(0));' % a],
            (0xdb, 3): ['M32(%s) = x86_fist32(ST(0));' % a] + pop,
            (0xdb, 5): ['x86_fpush(x86_ld80(%s));' % a],
            (0xdb, 7): ['x86_st80(%s, ST(0));' % a] + pop,
            (0xdd, 0): ['x86_fpush(MF64(%s));' % a],
            (0xdd, 2): ['MF64(%s) = (double)ST(0);' % a],
            (0xdd, 3): ['MF64(%s) = (double)ST(0);' % a] + pop,
            (0xdd, 7): ['M16(%s) = x86_fnstsw();' % a],
            (0xdf, 0): ['x86_fpush((int16_t)M16(%s));' % a],
            (0xdf, 2): ['M16(%s) = x86_fist16(ST(0));' % a],
            (0xdf, 3): ['M16(%s) = x86_fist16(ST(0));' % a] + pop,
            (0xdf, 5): ['x86_fpush((int64_t)M64(%s));' % a],
            (0xdf, 7): ['M64(%s) = x86_fist64(ST(0));' % a] + pop,
        }
        if (oc, r) in tab:
            return tab[(oc, r)]
        raise NonTradotta('codifica x87 %02x /%d su memoria' % (oc, r))

    # --- una funzione intera ---------------------------------------------------------------------
    def traduci(self, ingresso):
        """Restituisce (Funzione, testo C). Solleva NonTradotta se qualcosa non è reso."""
        chiave = (ingresso, self.chiamata, self.locali, self.banco)
        if chiave not in self._tradotte:
            try:
                self._tradotte[chiave] = self._traduci(ingresso)
            except NonTradotta as e:
                self._tradotte[chiave] = e
        r = self._tradotte[chiave]
        if isinstance(r, NonTradotta):
            raise r
        return r

    def _traduci(self, ingresso):
        f = self.scopri(ingresso)
        if f.riscritto is not None:
            raise NonTradotta('codice che si modifica da solo (a 0x%x: operando riscritto da altro codice)' % f.riscritto)
        fine = 0
        for a in sorted(f.istr):                        # due letture diverse degli stessi byte:
            if a < fine:                                # l'ingresso non era l'inizio di una funzione
                raise NonTradotta('istruzioni sovrapposte (a 0x%x)' % a)
            fine = a + f.istr[a].dim
        self._vivi(f)
        indirizzi = sorted(f.istr)
        righe_di = {}
        for a in indirizzi:
            i = f.istr[a]
            try:
                righe_di[a] = self._istruzione(f, i)
            except NonTradotta as e:
                raise NonTradotta('%s (a 0x%x: %s)' % (e, a, i.testo))
        all_ingresso = []
        if self.locali or self.banco:
            all_ingresso = self._x87_statico(f, righe_di)
        if self.locali:
            all_ingresso = self._locali(f, righe_di) + all_ingresso
        corpo = []
        usati = set()
        for n, a in enumerate(indirizzi):
            i = f.istr[a]
            righe = righe_di[a]
            if a in f.etichette:
                corpo.append('L_%06x:' % a)
            corpo.append('    /* %06x: %s */' % (a, i.testo))
            testo = ' '.join(righe)
            for fl in 'cpazso':
                if fl + 'f' in testo.replace('X.df', ''):
                    usati.add(fl)
            if righe:
                if len(righe) == 1 and not righe[0].startswith(('uint', 'int')):
                    corpo.append('    ' + righe[0])
                else:
                    corpo.append('    { ' + ' '.join(righe) + ' }')
            seguente = a + i.dim
            cade = i.succ and i.succ[0] == seguente
            if cade and (n + 1 == len(indirizzi) or indirizzi[n + 1] != seguente):
                corpo.append('    goto L_%06x;' % seguente)
        testa = ['void %s(void)' % f.nome, '{']
        if usati:
            testa.append('    unsigned %s;' % ', '.join('%sf = 0' % x for x in 'cpazso' if x in usati))
        testa += all_ingresso
        if indirizzi[0] != ingresso:                    # c'è codice della funzione prima dell'ingresso
            testa.append('    goto L_%06x;' % ingresso)
        return f, '\n'.join(testa + corpo + ['}'])

    # --- funzioni minuscole in linea ---------------------------------------------------------------
    def _in_linea(self, dest):
        """Con i registri locali: il C di una funzione minuscola (poche istruzioni in fila che solo copiano valori,
        poi ret; niente stack, salti, chiamate), da mettere al posto della chiamata; None se non è così.
        Serve soprattutto alle conversioni in intero (fistp + mov + ret), chiamate centinaia di volte."""
        if dest in self._linea:
            return self._linea[dest]
        self._linea[dest] = None
        if dest in self.non_in_linea or dest in self.effetti_noti:
            return None
        try:
            g = self.scopri(dest)
        except NonTradotta:
            return None
        ind = sorted(g.istr)
        if not 2 <= len(ind) <= 8 or ind[0] != dest or g.riscritto is not None:
            return None
        ultima = g.istr[ind[-1]]
        if ultima.mn not in ('ret', 'retn') or ultima.op:
            return None
        self._vivi(g)
        righe = []
        for n, a in enumerate(ind[:-1]):
            i = g.istr[a]
            if a + i.dim != ind[n + 1] or i.pref or i.mn not in ('mov', 'movzx', 'movsx', 'lea', 'fld', 'fild', 'fst', 'fstp',
                                                                  'fist', 'fistp', 'fldz', 'fld1', 'fxch', 'fabs', 'fchs', 'nop'):
                return None
            nomi = set(i.letti) | set(i.scritti)
            for o in i.op:
                nomi |= {o.reg, o.base, o.indice, o.seg}
            if nomi & {'esp', 'sp', 'fs'}:
                return None
            try:
                r = self._istruzione(g, i)
            except NonTradotta:
                return None
            if any(x.startswith(('uint', 'int', '{')) or 'return' in x or 'goto' in x or 'x86_eccezione' in x for x in r):
                return None
            righe += r
        self._linea[dest] = righe
        return righe

    # --- stack x87 statico -------------------------------------------------------------------------
    # Nel codice compilato la profondità dello stack x87 in ogni punto di una funzione è fissa. Con locali=True
    # i valori che una funzione mette sullo stack x87 stanno in variabili sue (x86_F1 il primo, x86_F2 il
    # secondo...) invece che in X.fst[(X.ftop + i) & 7], e vanno in X solo attorno alle chiamate e all'uscita.
    # Serve sapere di quanto ogni chiamata sposta lo stack (0, +1 se la funzione chiamata rende un numero
    # in virgola mobile, negativo per gli aiuti come _ftol): si calcola dalla funzione chiamata; per le
    # chiamate a destinazione calcolata si deduce da quello che viene dopo, e un controllo nel C lo verifica.
    # Le funzioni che non si prestano (toccano valori messi da chi le chiama, profondità diverse sullo stesso
    # punto, fnsave, fptan...) restano come prima.
    _X87_STRANE = ('x86_finit', 'x86_fldenv', 'x86_frstor', 'x86_fnsave')       # dopo, la profondità non si sa
    # Si sa di quanto spostano lo stack, ma non vanno nelle funzioni con lo stack statico: fuori dall'intervallo
    # ammesso fptan e fsincos non mettono il secondo valore (e fyl2x, come lo rende l'emulatore, non toglie il suo)
    _X87_NON_STATICHE = {'x86_op_fptan': [('usa', 0), ('su',)], 'x86_op_fsincos': [('usa', 0), ('su',)],
                         'x86_op_fyl2x': [('usa', 1), ('giu',)], 'X.ftop = (X.ftop - 1) & 7': [('su',)],
                         'X.ftop = (X.ftop + 1) & 7': [('giu',)], 'x86_fnstenv': []}
    _RE_ST = re.compile(r'ST\((\d)\)')
    _RE_X87 = re.compile(r'ST\(|x86_fpush\(|x86_fpop\(|x86_op_|x86_fnstsw\(|X\.ftop|x86_f(?:init|ldenv|rstor|nsave|nstenv)\(')

    def _x87_passi(self, righe):
        """Che cosa fa allo stack x87 il C di un'istruzione, in ordine: ('usa', n), ('su',), ('giu',), ('strana',)."""
        passi = []
        for r in righe:
            if any(s in r for s in self._X87_STRANE):
                passi.append(('strana',))
            elif any(s in r for s in self._X87_NON_STATICHE):
                passi += [('non statica',)] + next(v for s, v in self._X87_NON_STATICHE.items() if s in r)
            elif 'x86_op_fscale' in r:
                passi.append(('usa', 1))
            elif 'x86_op_fsin' in r or 'x86_op_fcos' in r:
                passi.append(('usa', 0))
            elif r.startswith('x86_fpush('):
                passi += [('usa', int(n)) for n in self._RE_ST.findall(r)] + [('su',)]
            elif r == 'x86_fpop();':
                passi.append(('giu',))
            else:
                passi += [('usa', int(n)) for n in self._RE_ST.findall(r)]
        return passi

    def effetto_x87(self, ingresso):
        """Di quanto la funzione sposta lo stack x87 (0, 1, -1...), o None se non si sa."""
        if ingresso in self.effetti_noti:
            return self.effetti_noti[ingresso]
        if ingresso in self._effetti:
            return self._effetti[ingresso]
        if ingresso in self._in_corso or len(self._in_corso) > 200:     # ricorsione: non si sa
            return None
        try:
            self.traduci(ingresso)                      # calcola e mette da parte l'effetto
        except NonTradotta:
            self._effetti[ingresso] = None
        return self._effetti.get(ingresso)

    def _x87_statico(self, f, righe_di):
        self._in_corso.add(f.ingresso)
        try:
            return self._x87_statico_dentro(f, righe_di)
        finally:
            self._in_corso.discard(f.ingresso)

    def _x87_statico_dentro(self, f, righe_di):
        re_chiamata = re.compile(r'(?:%s|imp_\w+|x86_chiama)\(' % (self.chiamata.replace('%06x', '[0-9a-f]+')))
        passi, chiama, effetto, dedotto = {}, {}, {}, set()
        for a, i in f.istr.items():
            righe = righe_di[a]
            # (dal testo, non dal codice dell'istruzione: una chiamata può avere in linea il corpo di una funzione)
            passi[a] = self._x87_passi(righe) if self._RE_X87.search(' '.join(righe)) else []
            if any(re_chiamata.match(r) for r in righe):
                chiama[a] = 'coda' if 'return;' in righe else 'chiama'
                dest = i.coda if i.coda is not None else (i.op[0].imm & 0xffffffff) if i.mn == 'call' and i.op[0].tipo == 'imm' else None
                if dest is not None:
                    effetto[a] = self.effetto_x87(dest)
                elif any(r.startswith('imp_') for r in righe):
                    effetto[a] = 0                      # le funzioni di Windows usate qui non rendono numeri in virgola mobile
                else:
                    effetto[a] = None
        usa_x87 = any(passi.values())

        def serve_un_valore(a, d):
            """Dopo la chiamata in `a` (profondità d) il codice prende dallo stack x87 un valore che non c'è?"""
            visti, coda = set(), list(f.istr[a].succ)
            while coda and len(visti) < 200:
                b = coda.pop()
                if b in visti or b not in f.istr:
                    continue
                visti.add(b)
                if b in chiama or not f.istr[b].succ:
                    continue
                if passi[b]:
                    p = passi[b][0]
                    if (p[0] == 'usa' and p[1] >= d) or (p[0] == 'giu' and d <= 0):
                        return True
                    continue
                coda.extend(f.istr[b].succ)
            return False

        # profondità all'ingresso di ogni istruzione (0 = quella all'ingresso della funzione), "macchia" se dopo
        # una chiamata dall'effetto sconosciuto non si è ancora visto codice x87
        prof, statica, strana, uscite = {f.ingresso: (0, False)}, True, False, set()
        massimo, coda = 0, [f.ingresso]
        while coda:
            a = coda.pop()
            d, macchia = prof[a]
            i = f.istr[a]
            for p in passi[a]:
                macchia = False
                if p[0] == 'strana':
                    strana = True
                elif p[0] == 'non statica':
                    statica = False
                elif p[0] == 'usa':
                    if p[1] >= d:
                        statica = False                 # un valore messo da chi chiama
                elif p[0] == 'su':
                    d += 1
                    massimo = max(massimo, d)
                else:
                    if d <= 0:
                        statica = False
                    d -= 1
            if a in chiama:
                e = effetto[a]
                if e is None:
                    if a not in dedotto and chiama[a] == 'chiama':
                        e = effetto[a] = 1 if serve_un_valore(a, d) else 0
                        dedotto.add(a)
                    macchia = True
                    e = e or 0
                d += e
                massimo = max(massimo, d)
            if not i.succ or chiama.get(a) == 'coda':
                uscite.add((d, macchia))
            for s in i.succ:
                if s not in f.istr:
                    continue
                if s not in prof:
                    prof[s] = (d, macchia)
                    coda.append(s)
                elif prof[s][0] != d:
                    statica = False                     # due profondità sullo stesso punto: non è codice compilato
                    strana = True
                elif prof[s][1] and not macchia:
                    prof[s] = (d, False)
                    coda.append(s)
        if strana or len({d for d, _ in uscite}) != 1 or any(m for _, m in uscite):
            self._effetti[f.ingresso] = None
        else:
            self._effetti[f.ingresso] = next(iter(uscite))[0]
        if strana or massimo > 8 or len(prof) != len(f.istr):
            statica = False
        f.x87_statico = bool(statica and usa_x87)
        f.x87_massimo = massimo
        f.x87_perche = (strana, sorted(uscite), statica, len(prof), len(f.istr))
        if self.banco:                                  # la risposta finta deve spostare lo stack come la funzione vera
            for a in chiama:
                righe = righe_di[a]
                k = next(n for n, r in enumerate(righe) if re_chiamata.match(r))
                righe_di[a] = righe[:k] + ['x86_banco_x87 = %d;' % (effetto[a] or 0)] + righe[k:]
        if not (self.locali and f.x87_statico):
            return []
        # quale profondità dice X.ftop in ogni punto (0 all'ingresso, quella lasciata dall'ultima chiamata; None se
        # dipende dalla strada): dove è già quella giusta non serve riscriverla
        prec = collections.defaultdict(list)
        for a, i in f.istr.items():
            for s in i.succ:
                if s in f.istr:
                    prec[s].append(a)
        dopo = {a: prof[a][0] + sum({'su': 1, 'giu': -1}.get(p[0], 0) for p in passi[a]) + (effetto.get(a) or 0) for a in f.istr}
        detta_in = {a: 0 for a in f.istr}
        detta_out = {}
        cambiato = True
        while cambiato:
            cambiato = False
            for a in sorted(f.istr):
                viste = {detta_out[q] for q in prec[a] if q in detta_out} | ({0} if a == f.ingresso else set())
                e = next(iter(viste)) if len(viste) == 1 else None
                u = dopo[a] if a in chiama else e
                if a not in detta_out or e != detta_in[a] or u != detta_out[a]:
                    detta_in[a], detta_out[a] = e, u
                    cambiato = True
        var = lambda k: 'x86_F%d' % k                                   # noqa: E731
        posto = lambda k: 'X.fst[(x86_T - %d) & 7]' % k                 # noqa: E731

        def fuori(d, detta):
            return (['X.ftop = (x86_T - %d) & 7;' % d] if detta != d else []) + ['%s = %s;' % (posto(k), var(k)) for k in range(1, d + 1)]
        for a in sorted(f.istr):
            d = prof[a][0]
            righe, out = righe_di[a], []
            for r in righe:
                if self._RE_X87.search(r):
                    if r == 'x86_fpop();':
                        d -= 1
                        continue
                    if 'x86_op_fscale' in r:
                        r = '%s = x86_s_fscale(%s, %s);' % (var(d), var(d), var(d - 1))
                    elif 'x86_op_fsin' in r or 'x86_op_fcos' in r:
                        r = 'x86_s_%s(&%s);' % ('fsin' if 'fsin' in r else 'fcos', var(d))
                    spinge = r.startswith('x86_fpush(')
                    r = self._RE_ST.sub(lambda m: var(d - int(m.group(1))), r)
                    if spinge:
                        d += 1
                        r = '%s = %s;' % (var(d), r[len('x86_fpush('):-2])
                    r = r.replace('x86_fnstsw()', 'x86_fnstsw_t((x86_T - %d) & 7)' % d)
                    out.append(r)
                elif re_chiamata.match(r):
                    out += fuori(d, detta_in[a])
                    out.append(r)
                    if chiama[a] == 'chiama':
                        d += effetto[a] or 0
                        out += ['%s = %s;' % (var(k), posto(k)) for k in range(1, d + 1)]
                        if a in dedotto:
                            out.append('if (X.ftop != ((x86_T - %d) & 7)) x86_x87_sbilanciato(0x%xu);' % (d, a))
                elif r == 'return;' and not chiama.get(a):
                    out += fuori(d, detta_in[a])
                    out.append(r)
                else:
                    out.append(r)
            righe_di[a] = out
        testa = ['    x86_fl %s;' % ', '.join(var(k) for k in range(1, massimo + 1))] if massimo else []
        if any('x86_T' in r for righe in righe_di.values() for r in righe):
            testa.append('    int x86_T = X.ftop;')
        return testa

    # --- registri locali -------------------------------------------------------------------------
    @staticmethod
    def _registri_del_testo(righe):
        """I registri nominati nel C di un'istruzione: (tutti, scritti, quante volte ciascuno)."""
        testo = ' '.join(righe)
        tutti, scritti, volte = set(), set(), collections.Counter()
        for m in _RE_REGISTRO.finditer(testo):
            b = BASI[m.group(1).lower()]
            tutti.add(b)
            volte[b] += 1
            if _RE_ASSEGNA.match(testo, m.end()) or _RE_PRIMA.search(testo, 0, m.start()):
                scritti.add(b)
        if _RE_PILA.search(testo):
            tutti.add('sp')
            scritti.add('sp')
            volte['sp'] += 2
        return tutti, scritti, volte

    def _locali(self, f, righe_di):
        """Mette nel C delle istruzioni gli scambi fra registri locali e X; rende le righe d'ingresso."""
        re_chiamata = re.compile(r'(?:%s|imp_\w+|x86_chiama|x86_cpuid)\(' % (self.chiamata.replace('%06x', '[0-9a-f]+')))
        usa, scrive, puro, tipo = {}, {}, {}, {}
        for a, i in f.istr.items():
            righe = righe_di[a]
            tutti, scritti, volte = self._registri_del_testo(righe)
            # sicurezza doppia: un registro conta come scritto se lo dice capstone o se lo dice il testo
            scritti |= {BASI[r] for r in i.scritti if r in BASI}
            tutti |= scritti | {BASI[r] for r in i.letti if r in BASI}
            p = set()
            if i.op and i.op[0].tipo == 'reg' and i.op[0].reg in INTERI:
                b = BASI[i.op[0].reg]
                if (i.mn in ('mov', 'lea', 'movzx', 'movsx') or (i.mn == 'pop' and b != 'sp')) and volte[b] == 1 \
                        and not any(BASI.get(r) == b for r in i.letti):
                    p.add(b)                            # scritto per intero e di sicuro, senza leggerlo
            usa[a], scrive[a], puro[a] = frozenset(tutti - p), frozenset(scritti), frozenset(p)
            if any(re_chiamata.match(r) for r in righe):
                tipo[a] = 'esce' if 'return;' in righe else 'chiama'
            elif 'return;' in righe:
                tipo[a] = 'esce'
            elif any('x86_eccezione(' in r for r in righe):
                tipo[a] = 'eccezione'
        # sporchi, in avanti
        prec = collections.defaultdict(list)
        for a, i in f.istr.items():
            for s in i.succ:
                if s in f.istr:
                    prec[s].append(a)
        sporchi_in = {a: frozenset() for a in f.istr}
        sporchi_out = {}
        ordine = sorted(f.istr)
        cambiato = True
        while cambiato:
            cambiato = False
            for a in ordine:
                e = frozenset().union(*[sporchi_out.get(q, frozenset()) for q in prec[a]]) if prec[a] else frozenset()
                u = frozenset() if tipo.get(a) == 'chiama' else e | scrive[a]
                if e != sporchi_in[a] or u != sporchi_out.get(a):
                    sporchi_in[a], sporchi_out[a] = e, u
                    cambiato = True
        # vivi, all'indietro: chi scambia "usa" anche i registri sporchi (li copia in X)
        vivi_in = {a: frozenset() for a in f.istr}
        vivi_out = {a: frozenset() for a in f.istr}
        cambiato = True
        while cambiato:
            cambiato = False
            for a in reversed(ordine):
                i = f.istr[a]
                o = frozenset().union(*[vivi_in[s] for s in i.succ if s in f.istr]) if i.succ else frozenset()
                k = tipo.get(a)
                if k in ('chiama', 'esce'):
                    e = usa[a] | sporchi_in[a]
                elif k == 'eccezione':
                    e = usa[a] | sporchi_in[a] | (o - puro[a])
                else:
                    e = usa[a] | (o - puro[a])
                if o != vivi_out[a] or e != vivi_in[a]:
                    vivi_out[a], vivi_in[a] = o, e
                    cambiato = True
        fuori = lambda s: ' '.join('X.%s = x86_L%s;' % (b, b) for b in ORDINE_BASI if b in s)     # noqa: E731
        dentro = lambda s: ' '.join('x86_L%s = X.%s;' % (b, b) for b in ORDINE_BASI if b in s)    # noqa: E731
        for a in f.istr:
            k = tipo.get(a)
            if not k:
                continue
            righe, out = righe_di[a], []
            esce = fuori(sporchi_in[a] | scrive[a])
            for n, r in enumerate(righe):
                if re_chiamata.match(r):
                    out += [esce, r] if esce else [r]
                    if not (n + 1 < len(righe) and righe[n + 1] == 'return;') and vivi_out[a]:
                        out.append(dentro(vivi_out[a]))
                elif r == 'return;':
                    if not (n and re_chiamata.match(righe[n - 1])) and esce:
                        out.append(esce)
                    out.append(r)
                elif 'x86_eccezione(' in r:
                    out.append(r.replace('x86_eccezione(', fuori(sporchi_in[a]) + ' x86_eccezione('))
                else:
                    out.append(r)
            righe_di[a] = out
        testa = ['    X86_LOCALI;']
        if vivi_in[f.ingresso]:
            testa.append('    ' + dentro(vivi_in[f.ingresso]))
        return testa

    def traduci_tutte(self, ingressi, chiusura=False):
        """Traduce più funzioni; con chiusura=True anche quelle che chiamano. Restituisce
        (tradotte {indirizzo: (Funzione, C)}, fallite {indirizzo: motivo})."""
        fatte, fallite = collections.OrderedDict(), collections.OrderedDict()
        coda = list(ingressi)
        while coda:
            a = coda.pop(0)
            if a in fatte or a in fallite:
                continue
            try:
                fatte[a] = self.traduci(a)
            except NonTradotta as e:
                fallite[a] = str(e)
                continue
            if chiusura:
                coda.extend(sorted(fatte[a][0].chiamate))
        return fatte, fallite


def _nome_importata(imp):
    dll, nome = imp
    pulito = ''.join(c if c.isalnum() else '_' for c in dll.rsplit('.', 1)[0].upper() + '_' + nome)
    return 'imp_' + pulito


_CONTROLLO_REGISTRI = '''
/* --controlla-registri: dopo ogni chiamata a una funzione del programma si guarda se EBX, ESI, EDI
 * ed EBP sono tornati come prima (le funzioni compilate li conservano); se no, x86_registri_cambiati.
 * In più, la guardia: se x86_guardia non è 0, prima e dopo ogni chiamata (anche a Windows) si guarda
 * se i quattro byte a quell'indirizzo valgono ancora x86_guardia_valore; se no, x86_guardia_cambiata. */
#define X86_REG_PRIMA uint32_t x86_rb = EBX, x86_rs = ESI, x86_rd = EDI, x86_rp = EBP
#define X86_REG_DOPO(rit, f) do { if (__builtin_expect(x86_rb != EBX || x86_rs != ESI || x86_rd != EDI || x86_rp != EBP, 0)) \\
    x86_registri_cambiati(rit, f, x86_rb, x86_rs, x86_rd, x86_rp); } while (0)
#define X86_GUARDIA(rit, f, dopo) do { if (__builtin_expect(x86_guardia != 0, 0) && M32(x86_guardia) != x86_guardia_valore) \\
    x86_guardia_cambiata(rit, f, dopo); } while (0)
'''


def controlla_registri(testo):
    """Aggiunge al C tradotto il controllo dei registri da conservare dopo ogni chiamata a una
    funzione del programma (diretta o indiretta; non quelle di Windows) e quello della guardia
    prima e dopo ogni chiamata (anche a Windows). Rende (testo, chiamate)."""
    testo, n1 = re.subn(r'\{ PUSH32\((0x[0-9a-f]+u)\); f_([0-9a-f]+)\(\); \}',
                        r'{ X86_REG_PRIMA; X86_GUARDIA(\1, 0x\2u, 0); PUSH32(\1); f_\2(); X86_REG_DOPO(\1, 0x\2u); X86_GUARDIA(\1, 0x\2u, 1); }', testo)
    testo, n2 = re.subn(r'\{ uint32_t dest = ([^;]+); PUSH32\((0x[0-9a-f]+u)\); x86_chiama\(dest\); \}',
                        r'{ X86_REG_PRIMA; uint32_t dest = \1; X86_GUARDIA(\2, dest, 0); PUSH32(\2); x86_chiama(dest); X86_REG_DOPO(\2, dest); X86_GUARDIA(\2, dest, 1); }', testo)
    testo, n3 = re.subn(r'\{ PUSH32\((0x[0-9a-f]+u)\); (imp_\w+)\(\); \}',
                        r'{ X86_GUARDIA(\1, 0, 0); PUSH32(\1); \2(); X86_GUARDIA(\1, 0, 1); }', testo)
    return testo, n1 + n2


def scrivi_c(fatte, nome_file_origine='', intestazione='x86rt.h', chiamata='f_%06x', smistamento=True,
             segnaposto=False, sostituibili=(), registri=False, locali=False):
    """Mette insieme il file C: prototipi, funzioni, smistamento delle chiamate indirette.
    Con segnaposto=True ogni funzione chiamata ma non tradotta riceve una definizione debole che
    chiama x86_non_tradotta(): il programma si collega lo stesso, e chi lo usa può sostituirla
    scrivendo a mano una funzione con lo stesso nome.
    Le funzioni in `sostituibili` (indirizzi) si chiamano f_XXXXXX_originale, e f_XXXXXX diventa un
    loro sinonimo debole: un progetto può scrivere la sua f_XXXXXX, che riceve tutte le chiamate,
    e chiamare dentro la versione tradotta (che toglie lei l'indirizzo di ritorno dallo stack).
    Con registri=True dopo ogni chiamata a una funzione del programma si controlla che EBX, ESI, EDI
    ed EBP siano tornati come prima; se no si chiama x86_registri_cambiati() (vedi x86rt.h)."""
    out = ['/* Prodotto da x86_a_c.py (retro-tools)%s. Non modificare a mano. */' %
           (' da ' + nome_file_origine if nome_file_origine else ''),
           '#include "%s"' % intestazione, _CONTROLLO_REGISTRI if registri else ''] + ([LOCALI_C] if locali else [])
    esterne, importate = set(), set()
    for f, _ in fatte.values():
        esterne |= f.chiamate
        importate |= f.importate
    if chiamata != 'f_%06x':
        for a in sorted(fatte):
            out.append('void f_%06x(void);' % a)
        for a in sorted(esterne):
            out.append(('void ' + chiamata + '(void);') % a)
    else:
        for a in sorted(set(fatte) | esterne):
            out.append('void f_%06x(void);%s' % (a, '' if a in fatte else '   /* non tradotta qui */'))
    for imp in sorted(importate):
        out.append('void %s(void);   /* %s: %s */' % (_nome_importata(imp), imp[0], imp[1]))
    out.append('')
    sostituibili = set(sostituibili) & set(fatte) if chiamata == 'f_%06x' else set()
    for a in sorted(sostituibili):
        out.append('void f_%06x_originale(void);' % a)
    for a, (_, testo) in fatte.items():
        if a in sostituibili:
            testo = testo.replace('void f_%06x(void)' % a, 'void f_%06x_originale(void)' % a, 1)
            testo += '\nvoid f_%06x(void) __attribute__((weak, alias("f_%06x_originale")));' % (a, a)
        out += [controlla_registri(testo)[0] if registri else testo, '']
    mancanti = sorted(esterne - set(fatte)) if segnaposto and chiamata == 'f_%06x' else []
    for a in mancanti:
        out += ['__attribute__((weak)) void f_%06x(void) { x86_non_tradotta(0x%xu); }' % (a, a)]
    if mancanti:
        out.append('')
    if not smistamento:
        return '\n'.join(out)
    if locali:                                          # una tabella a dispersione: una o due prove per chiamata
        tutte = sorted(set(fatte) | set(mancanti))
        bit = max(4, (2 * len(tutte) - 1).bit_length())
        posti = {}
        for a in tutte:
            k = ((a * 2654435761) & 0xffffffff) >> (32 - bit)
            while k in posti:
                k = (k + 1) & ((1 << bit) - 1)
            posti[k] = a
        out += ['static const struct { uint32_t ind; void (*f)(void); } x86_tabella[%d] = {' % (1 << bit)]
        out += ['    [%d] = { 0x%xu, f_%06x },' % (k, a, a) for k, a in sorted(posti.items())]
        out += ['};', 'void x86_chiama(uint32_t indirizzo)', '{',
                '    for (uint32_t k = (indirizzo * 2654435761u) >> %d; x86_tabella[k].ind; k = (k + 1) & %du)' % (32 - bit, (1 << bit) - 1),
                '        if (x86_tabella[k].ind == indirizzo) { x86_tabella[k].f(); return; }',
                '    x86_non_tradotta(indirizzo);', '}', '']
        return '\n'.join(out)
    out += ['void x86_chiama(uint32_t indirizzo)', '{', '    switch (indirizzo) {']
    for a in sorted(set(fatte) | set(mancanti)):
        out.append('    case 0x%xu: f_%06x(); break;' % (a, a))
    out += ['    default: x86_non_tradotta(indirizzo); break;', '    }', '}', '']
    return '\n'.join(out)


# --- Modo libreria ------------------------------------------------------------------------------
# Il codice tradotto si compila a parte, in una libreria condivisa (.so / .dll), anche con un altro
# compilatore e su un altro computer (per esempio su quello di chi gioca, dalla sua copia del gioco);
# il resto del programma (il Windows finto, le funzioni scritte a mano) si compila una volta sola e
# carica la libreria all'avvio. I due lati si parlano solo tramite due tabelle di indirizzi:
#   esterne: ciò che il codice tradotto usa dal programma (funzioni importate, x86_eccezione...,
#            le funzioni del gioco che il progetto ha riscritto)
#   interne: ciò che il programma usa dalla libreria (x86_chiama e tutte le funzioni tradotte)
# L'ordine delle tabelle viene dalla traduzione stessa, quindi i due lati vanno fatti con lo stesso
# eseguibile e lo stesso traduttore: l'impronta (sha1 degli elenchi) lo controlla al caricamento.
# Nella libreria vive anche la CPU (X): il programma la usa tramite un puntatore (X86_CPU_ESTERNA).

# Funzioni del programma che il codice tradotto può chiamare (x86rt.h): nome -> (risultato, argomenti)
AIUTI_LIBRERIA = (
    ('x86_non_tradotta', 'void', 'uint32_t'),
    ('x86_eccezione', 'void', 'int'),
    ('x86_rdtsc', 'uint64_t', 'void'),
    ('x86_cpuid', 'void', 'void'),
    ('x86_in', 'uint32_t', 'uint16_t, int'),
    ('x86_out', 'void', 'uint16_t, uint32_t, int'),
)


def traduci_programma(pe, escludi=(), altri=(), puntatori=True):
    """La traduzione di tutto il programma come la fa winfinto.py: ingresso, funzioni chiamate
    direttamente, altri ingressi e (con puntatori) le probabili funzioni raggiunte da puntatori.
    Restituisce (fatte, fallite) come Traduttore.traduci_tutte."""
    tr = Traduttore(pe, escludi)
    partenze = [pe.base + pe.ingresso_rva] + sorted(tr.bersagli_di_chiamata()) + list(altri)
    if puntatori:
        partenze += tr.puntatori_al_codice()
    return tr.traduci_tutte(partenze, chiusura=True)


def elenchi_libreria(fatte, sostituibili=(), opzioni=''):
    """Gli elenchi del modo libreria: (esterne, interne, mancanti_riscritte, mancanti, impronta).
    `sostituibili`: indirizzi delle funzioni che il progetto riscrive; `opzioni`: testo che deve
    essere uguale sui due lati (per esempio la memoria spostata), entra nell'impronta."""
    esterne_f, importate = set(), set()
    for f, _ in fatte.values():
        esterne_f |= f.chiamate
        importate |= f.importate
    sostituibili = set(sostituibili)
    mancanti = sorted(esterne_f - set(fatte))
    sost = sorted(sostituibili & set(fatte))
    mancanti_riscritte = [a for a in mancanti if a in sostituibili]
    esterne = sorted(set(_nome_importata(i) for i in importate)) + [n for n, _, _ in AIUTI_LIBRERIA] + \
        ['f_%06x' % a for a in sost + mancanti_riscritte]
    interne = ['x86_chiama', 'x86_libreria_base'] + \
        ['f_%06x' % a for a in sorted(fatte) if a not in sostituibili] + \
        ['f_%06x_originale' % a for a in sost] + \
        ['f_%06x' % a for a in mancanti if a not in sostituibili]
    impronta = hashlib.sha1(('\n'.join(esterne) + '\n|\n' + '\n'.join(interne) + '\n|\n' + opzioni)
                            .encode()).hexdigest()[:16]
    return esterne, interne, mancanti_riscritte, mancanti, impronta


def _firma(nome):
    for n, ris, arg in AIUTI_LIBRERIA:
        if n == nome:
            return ris, arg
    if nome == 'x86_chiama':
        return 'void', 'uint32_t'
    if nome == 'x86_libreria_base':
        return 'void', 'uintptr_t'
    return 'void', 'void'


def _trampolino(nome, tabella, k):
    ris, arg = _firma(nome)
    nomi_arg = [] if arg == 'void' else ['a%d' % i for i in range(len(arg.split(',')))]
    parametri = 'void' if arg == 'void' else ', '.join('%s %s' % (t.strip(), n) for t, n in zip(arg.split(','), nomi_arg))
    chiamata = '((%s (*)(%s))%s[%d])(%s)' % (ris, arg, tabella, k, ', '.join(nomi_arg))
    return '%s %s(%s) { %s%s; }' % (ris, nome, parametri, '' if ris == 'void' else 'return ', chiamata)


def scrivi_libreria(fatte, nome_file_origine='', intestazione='x86rt.h', sostituibili=(), parti=1, opzioni=''):
    """Il C della libreria: {nome del file: testo}, cioè `parti` file con le funzioni tradotte
    (si compilano anche insieme, in parallelo) e ponte.c con le tabelle e x86_libreria_collega(),
    l'unica funzione esportata. Compilare tutto con -fvisibility=hidden (e -DX86_MEM_SPOSTATA se il
    programma la usa). Il programma che la carica si fa con scrivi_ponte_programma()."""
    esterne, interne, mancanti_riscritte, mancanti, impronta = elenchi_libreria(fatte, sostituibili, opzioni)
    sost = set(sostituibili) & set(fatte)
    testa = ['/* Prodotto da x86_a_c.py (retro-tools)%s, modo libreria. Non modificare a mano. */' %
             (' da ' + nome_file_origine if nome_file_origine else ''),
             '#include <stdint.h>', '#include <string.h>', '#include <math.h>', '#include <fenv.h>',
             '#pragma GCC visibility push(hidden)', '#include "%s"' % intestazione]
    esterne_f, importate = set(), set()
    for f, _ in fatte.values():
        esterne_f |= f.chiamate
        importate |= f.importate
    for a in sorted(set(fatte) | esterne_f):
        testa.append('void f_%06x(void);' % a)
    for a in sorted(sost):
        testa.append('void f_%06x_originale(void);' % a)
    for imp in sorted(importate):
        testa.append('void %s(void);' % _nome_importata(imp))
    testa.append('')
    corpi = []
    for a, (_, testo) in fatte.items():
        if a in sost:
            testo = testo.replace('void f_%06x(void)' % a, 'void f_%06x_originale(void)' % a, 1)
        corpi.append(testo)
    parti = max(1, min(parti, len(corpi) or 1))
    # parti di misura simile (in caratteri), funzioni in ordine
    totale = sum(len(c) for c in corpi) or 1
    file, gruppo, misura = {}, [], 0
    for c in corpi:
        gruppo.append(c)
        misura += len(c)
        if misura >= totale * (len(file) + 1) / parti and len(file) < parti - 1:
            file['parte%02d.c' % len(file)] = '\n'.join(testa + gruppo) + '\n'
            gruppo = []
    file['parte%02d.c' % len(file)] = '\n'.join(testa + gruppo) + '\n'
    # il ponte
    p = ['/* Prodotto da x86_a_c.py (retro-tools), modo libreria: il ponte con il programma. */',
         '#define X86_MEM_BASE_SCRIVIBILE', '#include <stdint.h>', '#include <string.h>', '#include <math.h>',
         '#include <fenv.h>', '#pragma GCC visibility push(hidden)', '#include "%s"' % intestazione,
         '#ifdef _WIN32', '#define X86_ESPORTA __declspec(dllexport)', '#else',
         '#define X86_ESPORTA __attribute__((visibility("default")))', '#endif',
         '#define X86_IMPRONTA "%s"' % impronta, '']
    p += testa[7:]
    p += ['x86_cpu X;', '#ifdef X86_MEM_SPOSTATA', 'uintptr_t x86_mem_base;', '#endif',
          'static void **x86_e;', '', '/* esterne: dal programma */']
    for k, n in enumerate(esterne):
        p.append(_trampolino(n, 'x86_e', k))
    p += ['', '/* funzioni chiamate ma non tradotte */']
    for a in mancanti:
        if a not in mancanti_riscritte:
            p.append('void f_%06x(void) { x86_non_tradotta(0x%xu); }' % (a, a))
    p += ['', 'void x86_libreria_base(uintptr_t base)', '{',
          '#ifdef X86_MEM_SPOSTATA', '    x86_mem_base = base;', '#else', '    (void)base;', '#endif', '}', '',
          'void x86_chiama(uint32_t indirizzo)', '{', '    switch (indirizzo) {']
    for a in sorted(set(fatte) | set(mancanti)):
        p.append('    case 0x%xu: f_%06x(); break;' % (a, a))
    p += ['    default: x86_non_tradotta(indirizzo); break;', '    }', '}', '',
          '/* interne: per il programma */', 'static void *x86_i[] = {']
    p += ['    (void *)%s,' % n for n in interne]
    p += ['};', '', '#pragma GCC visibility pop',
          'X86_ESPORTA const char *x86_libreria_collega(const char *impronta, void **esterne, int n_esterne,',
          '                                             void ***interne, int *n_interne, x86_cpu **cpu, int dim_cpu)', '{',
          '    if (dim_cpu != (int)sizeof(x86_cpu)) return "x86rt.h diverso nel programma e nella libreria";',
          '    if (!impronta || strcmp(impronta, X86_IMPRONTA))',
          '        return "la libreria e il programma non vengono dalla stessa traduzione (impronta " X86_IMPRONTA ")";',
          '    if (n_esterne != %d) return "numero di funzioni esterne diverso";' % len(esterne),
          '    x86_e = esterne;', '    *interne = x86_i;', '    *n_interne = %d;' % len(interne), '    *cpu = &X;',
          '    return 0;', '}', '']
    file['ponte.c'] = '\n'.join(p)
    return file, impronta


def scrivi_ponte_programma(fatte, intestazione='x86rt.h', sostituibili=(), opzioni=''):
    """Il C del lato programma del modo libreria (da compilare con -DX86_CPU_ESTERNA insieme al resto):
    le funzioni tradotte diventano chiamate attraverso la tabella della libreria, e
    x86_libreria_programma(collega) la collega (collega = l'indirizzo di x86_libreria_collega nella
    libreria aperta); restituisce NULL oppure il motivo per cui non va."""
    esterne, interne, _, _, impronta = elenchi_libreria(fatte, sostituibili, opzioni)
    p = ['/* Prodotto da x86_a_c.py (retro-tools), modo libreria: il ponte dal lato del programma. */',
         '#include "%s"' % intestazione, '#include <stddef.h>', '',
         'static x86_cpu x86_X_prima;',
         'x86_cpu *x86_X = &x86_X_prima;   /* poi la CPU della libreria */', 'static void **x86_i;',
         'const char *x86_libreria_impronta = "%s";' % impronta, '']
    for n in esterne:
        if not n.startswith('x86_'):
            p.append('void %s(void);' % n)
    p.append('')
    for k, n in enumerate(interne):
        p.append(_trampolino(n, 'x86_i', k))
    p += ['', 'static void *x86_e[] = {'] + ['    (void *)%s,' % n for n in esterne] + ['};', '',
          'typedef const char *(*x86_funzione_collega)(const char *, void **, int, void ***, int *, x86_cpu **, int);',
          '',
          'const char *x86_libreria_programma(void *collega)', '{',
          '    void **interne = NULL;', '    int n = 0;', '    x86_cpu *cpu = NULL;',
          '    if (!collega) return "nella libreria manca x86_libreria_collega";',
          '    const char *e = ((x86_funzione_collega)collega)(x86_libreria_impronta, x86_e, %d, &interne, &n, &cpu, (int)sizeof(x86_cpu));'
          % len(esterne),
          '    if (e) return e;', '    if (n != %d) return "numero di funzioni interne diverso";' % len(interne),
          '    *cpu = *x86_X;', '    x86_X = cpu;', '    x86_i = interne;', '    return 0;', '}', '']
    return '\n'.join(p)


def statistiche(tr, ingressi=None):
    """Prova a tradurre ogni funzione chiamata direttamente e conta esiti e motivi."""
    bers = tr.bersagli_di_chiamata()
    ingressi = sorted(bers) if ingressi is None else ingressi
    ok, motivi, esempi = {}, collections.Counter(), {}
    istr_ok = istr_x87 = 0
    for a in ingressi:
        try:
            f, _ = tr.traduci(a)
        except NonTradotta as e:
            m = str(e).split(' (a 0x')[0]
            motivi[m] += 1
            esempi.setdefault(m, a)
            continue
        ok[a] = f
        istr_ok += len(f.istr)
        istr_x87 += f.x87
    return {
        'funzioni': len(ingressi), 'tradotte': len(ok), 'istruzioni_tradotte': istr_ok,
        'istruzioni_x87': istr_x87,
        'con_importate': sum(1 for f in ok.values() if f.importate),
        'con_indirette': sum(1 for f in ok.values() if f.indirette),
        'con_x87': sum(1 for f in ok.values() if f.x87),
        'con_trascendenti': sum(1 for f in ok.values() if f.trascendenti),
        'motivi': [{'motivo': m, 'funzioni': n, 'esempio': '0x%x' % esempi[m]} for m, n in motivi.most_common()],
    }, ok


def leggi_effetti(percorso):
    """File degli effetti x87 noti (per locali): righe "0x4f3a0a -1", # per i commenti. Rende {indirizzo: effetto}."""
    out = {}
    with open(percorso) as f:
        for riga in f:
            parti = riga.split('#')[0].split()
            if len(parti) == 2:
                out[int(parti[0], 16)] = int(parti[1])
    return out


def leggi_ingressi(percorso):
    """Legge un file di indirizzi esadecimali, uno per riga; il resto della riga è commento."""
    ingressi = []
    with open(percorso) as f:
        for riga in f:
            riga = riga.split('#')[0].split()
            if riga:
                ingressi.append(int(riga[0], 16))
    return ingressi


def _intervallo(testo):
    a, b = testo.split('-')
    return int(a, 16), int(b, 16)


def _numero(testo):
    return int(testo, 16)


def main():
    ap = argparse.ArgumentParser(
        description='Traduttore statico da x86 a 32 bit a C per eseguibili Windows PE (prototipo).')
    sub = ap.add_subparsers(dest='comando')
    a = sub.add_parser('traduci', help='traduce le funzioni agli indirizzi dati e scrive un file C')
    a.add_argument('file')
    a.add_argument('indirizzi', nargs='*', type=_numero, help='indirizzi d\'ingresso in esadecimale (0x401000)')
    a.add_argument('--tutte', action='store_true',
                   help='parte dall\'ingresso del programma e da tutte le funzioni chiamate direttamente')
    a.add_argument('--puntatori', action='store_true',
                   help='aggiunge le probabili funzioni raggiunte solo tramite puntatore')
    a.add_argument('--ingressi', metavar='FILE',
                   help='file di testo con altri indirizzi d\'ingresso, uno per riga (# per i commenti)')
    a.add_argument('--segnaposto', action='store_true',
                   help='definisce (deboli) le funzioni non tradotte, così il programma si collega lo stesso')
    a.add_argument('--chiusura', action='store_true', help='traduce anche le funzioni chiamate, a catena')
    a.add_argument('--controlla-registri', action='store_true',
                   help='dopo ogni chiamata controlla che EBX, ESI, EDI, EBP siano tornati come prima '
                        '(chiama x86_registri_cambiati se no: per trovare traduzioni o funzioni scritte a mano sbagliate)')
    a.add_argument('--locali', action='store_true',
                   help='registri e stack x87 in variabili locali delle funzioni: codice più veloce (vedi il README, "Registri locali")')
    a.add_argument('--effetti-x87', metavar='FILE',
                   help='con --locali: effetto sullo stack x87 delle funzioni che il traduttore non capisce da solo (righe "0x4f3a0a -1")')
    a.add_argument('-o', '--uscita', help='file C da scrivere (altrimenti sullo schermo)')
    b = sub.add_parser('statistiche', help='quante funzioni dell\'eseguibile si traducono e perché le altre no')
    b.add_argument('file')
    b.add_argument('--json', help='salva i numeri in un file JSON')
    c = sub.add_parser('funzioni', help='elenca le funzioni chiamate direttamente e quante volte')
    c.add_argument('file')
    for p in (a, b, c):
        p.add_argument('--escludi', action='append', type=_intervallo, default=[], metavar='DA-A',
                       help='zona di codice da non tradurre, in esadecimale (ripetibile)')
    args = ap.parse_args()
    if not args.comando:
        ap.print_help()
        return 1
    try:
        tr = Traduttore(PE.apri(args.file), args.escludi)
    except (OSError, ErrorePE, NonTradotta) as e:
        print('Errore: %s' % e, file=sys.stderr)
        return 1
    if args.comando == 'funzioni':
        for ind, n in sorted(tr.bersagli_di_chiamata().items()):
            print('0x%06x  %d' % (ind, n))
        return 0
    if args.comando == 'statistiche':
        st, _ = statistiche(tr)
        print('Funzioni chiamate direttamente: %d' % st['funzioni'])
        print('Tradotte per intero:            %d (%.1f%%), %d istruzioni di cui %d x87' % (
            st['tradotte'], 100.0 * st['tradotte'] / max(1, st['funzioni']), st['istruzioni_tradotte'],
            st['istruzioni_x87']))
        print('  con funzioni importate: %d   con chiamate indirette: %d   con x87: %d   con trascendenti: %d' % (
            st['con_importate'], st['con_indirette'], st['con_x87'], st['con_trascendenti']))
        print('Non tradotte, per motivo:')
        for m in st['motivi']:
            print('  %5d  %s  (es. %s)' % (m['funzioni'], m['motivo'], m['esempio']))
        if args.json:
            with open(args.json, 'w') as fj:
                json.dump(st, fj, indent=1, ensure_ascii=False)
        return 0
    ingressi = list(args.indirizzi)
    if args.ingressi:
        try:
            ingressi += leggi_ingressi(args.ingressi)
        except (OSError, ValueError) as e:
            print('Errore nel file degli ingressi: %s' % e, file=sys.stderr)
            return 1
    if args.tutte:
        ingressi += [tr.pe.base + tr.pe.ingresso_rva] + sorted(tr.bersagli_di_chiamata())
    sicuri = set(ingressi)
    if args.puntatori:
        ingressi += tr.puntatori_al_codice()
    if not ingressi:
        print('Errore: nessun indirizzo da tradurre (dare degli indirizzi, --tutte o --ingressi).', file=sys.stderr)
        return 1
    if args.locali:
        if args.controlla_registri:
            ap.error('--locali non va con --controlla-registri')
        sys.setrecursionlimit(max(sys.getrecursionlimit(), 20000))
        tr.locali = True
        tr.effetti_noti = leggi_effetti(args.effetti_x87) if args.effetti_x87 else {}
    fatte, fallite = tr.traduci_tutte(ingressi, args.chiusura or args.tutte)
    for ind, motivo in fallite.items():
        if ind in sicuri or ind in tr.bersagli_di_chiamata():   # i puntatori solo probabili falliscono in silenzio
            print('0x%06x non tradotta: %s' % (ind, motivo), file=sys.stderr)
    testo = scrivi_c(fatte, os.path.basename(args.file), segnaposto=args.segnaposto, registri=args.controlla_registri,
                     locali=args.locali)
    if args.uscita:
        with open(args.uscita, 'w') as fo:
            fo.write(testo)
        print('%d funzioni scritte in %s' % (len(fatte), args.uscita), file=sys.stderr)
    else:
        sys.stdout.write(testo)
    return 0 if fatte and not any(i in fallite for i in args.indirizzi) else 1


if __name__ == '__main__':
    sys.exit(main())
