#!/usr/bin/env python3
"""Verifica il C prodotto da x86_a_c.py: esegue ogni funzione originale in un emulatore di
processore (Unicorn) e la sua traduzione compilata, con gli stessi ingressi, e confronta registri,
stack x87 e memoria. Il programma originale non viene mai avviato: gira una funzione alla volta.

Due modi:
  - normale: la funzione viene provata insieme a tutte quelle che chiama (devono essere tutte
    traducibili e non chiamare Windows né destinazioni calcolate);
  - --isolate: la funzione viene provata da sola; ogni chiamata verso l'esterno è sostituita, sia
    nell'emulatore sia nel C, dalla stessa risposta finta. Copre quasi tutte le funzioni.

Uso:
    python3 confronta_x86.py GIOCO.EXE 0x401000 0x402340 [--prove 200]
    python3 confronta_x86.py GIOCO.EXE --tutte --isolate [--massimo 500] [--json esito.json]

Dipendenze: capstone, unicorn (pip install capstone unicorn), gcc (o il compilatore della variabile
CC, per esempio CC="zig cc", per verificare il C compilato con un altro compilatore). Solo su Linux x86-64: la
traduzione viene compilata ed eseguita con l'immagine del programma mappata al suo indirizzo.
"""
import argparse
import json
import math
import os
import shlex
import random
import struct
import subprocess
import sys
import tempfile

QUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, QUI)
import x86_a_c  # noqa: E402
from x86_a_c import PE, ErrorePE, NonTradotta, Traduttore  # noqa: E402

try:
    import unicorn
    from unicorn import x86_const as ux
except ImportError:                                   # pragma: no cover
    unicorn = None

PROVA = 0x50000000          # memoria di prova: valori, numeri in virgola mobile, puntatori a se stessa
STACK = 0x60000000
RITORNO = 0x70000000        # indirizzo di ritorno finto: l'emulazione si ferma lì
DIM = 0x4000
CIMA = STACK + DIM - 0x400  # ESP all'ingresso
PAROLA_FPU = 0x027f         # quella che imposta il runtime di Visual C++: precisione a 53 bit
MAX_ISTRUZIONI = 200000

BANCO_C = r'''
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <setjmp.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/time.h>
#include "x86rt.h"

x86_cpu X;
static sigjmp_buf salto;
void x86_non_tradotta(uint32_t a) { (void)a; siglongjmp(salto, 2); }
void x86_eccezione(int n) { (void)n; siglongjmp(salto, 3); }
static void segnale(int s) { siglongjmp(salto, s == SIGALRM ? 4 : 1); }
void banco_avvia(uint32_t indirizzo);

/* Risposta finta di una chiamata verso l'esterno (modo --isolate): uguale a quella che dà
 * l'emulatore. n = byte di argomenti che la funzione chiamata toglierebbe dallo stack. */
static uint32_t finte[8];
static unsigned nfinte;
int x86_banco_x87;       /* (--locali) di quanto la funzione vera sposterebbe lo stack x87: lo scrive il C tradotto */
void x86_x87_sbilanciato(uint32_t a) { (void)a; siglongjmp(salto, 5); }
/* Le istruzioni che chiedono qualcosa alla macchina: risposte fisse (servono solo con --locali, dove le due
 * traduzioni ricevono le stesse; il confronto con l'emulatore quelle funzioni le salta). */
uint64_t x86_rdtsc(void) { static uint64_t t; return t += 1000; }
void x86_cpuid(void) { EAX = 0x633; EBX = 0; ECX = 0; EDX = 0x0080f9ffu; }
uint32_t x86_in(uint16_t porta, int byte) { return porta * 7u + (uint32_t)byte; }
void x86_out(uint16_t porta, uint32_t valore, int byte) { (void)porta; (void)valore; (void)byte; }
void x86_finta(uint32_t n)
{
    uint32_t v = finte[nfinte++ & 7];
    for (; x86_banco_x87 > 0; x86_banco_x87--) x86_fpush((x86_fl)(int32_t)v / 7);
    for (; x86_banco_x87 < 0; x86_banco_x87++) { ST(0) = (x86_fl)(int32_t)(v ^ nfinte) / 3; x86_fpop(); }
    EAX = v; ECX = v ^ 0x55; EDX = nfinte; ESP += 4 + n;
}

typedef struct { uint32_t ind, dim; uint8_t *copia; } zona;
static zona zone[64];
static int nzone;
#define PROVA %(prova)du
#define STACK %(stack)du
#define DIM %(dim)du

static void *mappa(uint32_t ind, uint32_t dim)
{
    void *p = mmap((void *)(uintptr_t)ind, dim, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p != (void *)(uintptr_t)ind) { fprintf(stderr, "impossibile mappare 0x%%x\n", ind); exit(2); }
    return p;
}

static void differenze(FILE *out, uint32_t ind, uint32_t dim, const uint8_t *prima, int ripristina)
{
    uint8_t *ora = (uint8_t *)(uintptr_t)ind;
    for (uint32_t b = 0; b < dim; b += 4096) {
        uint32_t n = dim - b < 4096 ? dim - b : 4096;
        if (!memcmp(ora + b, prima + b, n)) continue;
        for (uint32_t k = b; k < b + n; k++)
            if (ora[k] != prima[k]) {
                uint32_t a = ind + k;
                fwrite(&a, 4, 1, out); fputc(ora[k], out);
                if (ripristina) ora[k] = prima[k];
            }
    }
}

int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    FILE *im = fopen(argv[1], "rb"), *casi = fopen(argv[2], "rb"), *out = fopen(argv[3], "wb");
    if (!im || !casi || !out) return 2;
    uint32_t t[3];
    while (fread(t, 4, 3, im) == 3) {          /* indirizzo, dimensione mappata, scrivibile */
        uint8_t *p = mappa(t[0], t[1]);
        if (fread(p, 1, t[1], im) != t[1]) return 2;
        if (t[2]) {
            zone[nzone].ind = t[0]; zone[nzone].dim = t[1];
            zone[nzone].copia = malloc(t[1]); memcpy(zone[nzone].copia, p, t[1]); nzone++;
        } else mprotect(p, t[1], PROT_READ);
    }
    uint8_t *prova = mappa(PROVA, DIM), *stack = mappa(STACK, DIM);
    static uint8_t prova0[DIM], stack0[DIM];
    signal(SIGSEGV, segnale); signal(SIGBUS, segnale); signal(SIGFPE, segnale); signal(SIGALRM, segnale);
    uint32_t testa[10];
    uint8_t st0[30];
    while (fread(testa, 4, 10, casi) == 10) {  /* funzione, 8 registri, parola di controllo x87 */
        if (fread(finte, 4, 8, casi) != 8) return 2;   /* risposte delle chiamate finte */
        if (fread(st0, 1, 30, casi) != 30) return 2;   /* tre numeri già sullo stack x87 */
        nfinte = 0;
        if (fread(prova0, 1, DIM, casi) != DIM || fread(stack0, 1, DIM, casi) != DIM) return 2;
        memcpy(prova, prova0, DIM); memcpy(stack, stack0, DIM);
        memset(&X, 0, sizeof X);
        X.fs = PROVA + DIM - 0x800;            /* blocco del thread finto, dentro la memoria di prova */
        EAX = testa[1]; ECX = testa[2]; EDX = testa[3]; EBX = testa[4];
        ESP = testa[5]; EBP = testa[6]; ESI = testa[7]; EDI = testa[8];
        X.ftop = 5;
        for (int k = 0; k < 3; k++) memcpy(&X.fst[5 + k], st0 + 10 * k, 10);
        x86_fnclex();
        x86_fldcw((uint16_t)testa[9]);
        uint32_t esito = sigsetjmp(salto, 1);
        if (!esito) {
            /* tempo massimo per caso: 10 s, o i millisecondi di BANCO_MS */
            const char *ms = getenv("BANCO_MS");
            if (ms) { struct itimerval t = { { 0, 0 }, { atoi(ms) / 1000, atoi(ms) %% 1000 * 1000 } }; setitimer(ITIMER_REAL, &t, NULL); }
            else alarm(10);
            banco_avvia(testa[0]);
        }
        { struct itimerval t = { { 0, 0 }, { 0, 0 } }; setitimer(ITIMER_REAL, &t, NULL); }
        { uint16_t normale = 0x037f; __asm__ volatile ("fnclex; fldcw %%0" : : "m" (normale)); }
        fwrite(&esito, 4, 1, out);
        uint32_t r[10] = { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI, X.df, (uint32_t)X.ftop };
        fwrite(r, 4, 10, out);
        for (int k = 0; k < 8; k++) fwrite(&X.fst[k], 1, 10, out);
        for (int z = 0; z < nzone; z++) differenze(out, zone[z].ind, zone[z].dim, zone[z].copia, 1);
        differenze(out, PROVA, DIM, prova0, 0);
        differenze(out, STACK, DIM, stack0, 0);
        uint32_t fine = 0xffffffffu; fwrite(&fine, 4, 1, out);
    }
    fclose(out);
    return 0;
}
'''


class Banco:
    """Immagine del programma in memoria, generatore degli ingressi ed esecuzione nell'emulatore."""

    def __init__(self, pe, seme=1, riempi_bss=True):
        if unicorn is None:
            raise NonTradotta('manca la libreria unicorn (pip install unicorn)')
        self.pe = pe
        self.caso = random.Random(seme)
        self.zone = []                                 # (indirizzo, dati, scrivibile)
        base = random.Random(seme + 1000)
        for s in pe.sezioni:
            dim = (max(s.dimensione, s.su_file) + 0xfff) & ~0xfff
            dati = bytearray(dim)
            su_file = min(s.su_file, s.dimensione) if s.dimensione else s.su_file
            dati[:su_file] = pe.dati[s.posizione:s.posizione + su_file]
            if riempi_bss and s.permessi & x86_a_c.SCRIVIBILE and s.dimensione > s.su_file + 16:
                # i dati non inizializzati valgono zero sul file: con soli zeri quasi ogni funzione
                # si fermerebbe su un puntatore nullo, quindi si riempiono di valori di prova
                inizio = (s.su_file + 3) & ~3
                n = (s.dimensione - inizio) // 4
                dati[inizio:inizio + 4 * n] = struct.pack('<%dI' % n, *[self.valore(base) for _ in range(n)])
            self.zone.append((s.indirizzo, bytes(dati), bool(s.permessi & x86_a_c.SCRIVIBILE)))
        self.uc = uc = unicorn.Uc(unicorn.UC_ARCH_X86, unicorn.UC_MODE_32)
        for ind, dati, scrivibile in self.zone:        # le sezioni di sola lettura restano tali
            uc.mem_map(ind, len(dati), unicorn.UC_PROT_ALL if scrivibile else
                       unicorn.UC_PROT_READ | unicorn.UC_PROT_EXEC)
            uc.mem_write(ind, dati)
        uc.mem_map(PROVA, DIM)
        uc.mem_map(STACK, DIM)
        uc.mem_map(RITORNO, 0x1000)
        # segmento FS (blocco del thread finto, in fondo alla memoria di prova): serve una voce
        # nella tabella dei descrittori, che sta nella pagina del ritorno
        tib, limite = PROVA + DIM - 0x800, 0xfffff
        uc.mem_write(RITORNO + 0x800 + 8 * 14, struct.pack(
            '<HHBBBB', limite & 0xffff, tib & 0xffff, (tib >> 16) & 0xff, 0xf2, (limite >> 16) | 0xc0, tib >> 24))
        uc.mem_write(RITORNO + 0x800 + 8 * 15, struct.pack('<HHBBBB', 0xffff, 0, 0, 0x92, 0xcf, 0))
        uc.reg_write(ux.UC_X86_REG_GDTR, (0, RITORNO + 0x800, 0x7f, 0))
        uc.reg_write(ux.UC_X86_REG_SS, 15 * 8)         # dati e stack: tutto lo spazio, a 32 bit
        uc.reg_write(ux.UC_X86_REG_DS, 15 * 8)
        uc.reg_write(ux.UC_X86_REG_ES, 15 * 8)
        uc.reg_write(ux.UC_X86_REG_FS, 14 * 8 + 3)
        self.scritte = set()
        uc.hook_add(unicorn.UC_HOOK_MEM_WRITE, self._scrittura)
        uc.hook_add(unicorn.UC_HOOK_BLOCK, self._blocco)
        self.isolata = None                            # (istruzioni, ritorni, code, pulizia) nel modo --isolate
        self.reg = [ux.UC_X86_REG_EAX, ux.UC_X86_REG_ECX, ux.UC_X86_REG_EDX, ux.UC_X86_REG_EBX,
                    ux.UC_X86_REG_ESP, ux.UC_X86_REG_EBP, ux.UC_X86_REG_ESI, ux.UC_X86_REG_EDI]

    def _scrittura(self, uc, accesso, indirizzo, dim, valore, dati):
        for k in range(dim):
            self.scritte.add(indirizzo + k)

    def importate_finte(self):
        """Mette nelle caselle delle funzioni importate indirizzi finti (dentro la pagina del
        ritorno), così una chiamata a Windows arriva in un punto riconoscibile."""
        for n, casella in enumerate(sorted(self.pe.importate)):
            for k, (ind, dati, scrivibile) in enumerate(self.zone):
                if ind <= casella < ind + len(dati) - 3:
                    d = bytearray(dati)
                    struct.pack_into('<I', d, casella - ind, RITORNO + 0x100 + 4 * n)
                    self.zone[k] = (ind, bytes(d), scrivibile)
                    self.uc.mem_write(casella, struct.pack('<I', RITORNO + 0x100 + 4 * n))

    def _blocco(self, uc, ind, dim, dati):
        if self.isolata is None or ind == RITORNO:
            return
        istruzioni, ritorni, code, pulizia, libera = self.isolata
        if ind in istruzioni:
            return
        esp = uc.reg_read(ux.UC_X86_REG_ESP)
        try:
            ritorno = struct.unpack('<I', uc.mem_read(esp, 4))[0]
        except unicorn.UcError:
            ritorno = None
        if ritorno is None or not (ritorno in ritorni or ind in code or libera):
            self.fuori_strada = True                   # un ret verso un indirizzo qualsiasi: caso da scartare
            uc.emu_stop()
            return
        v = self.finte[self.nfinte & 7]
        self.nfinte += 1
        uc.reg_write(ux.UC_X86_REG_EAX, v)
        uc.reg_write(ux.UC_X86_REG_ECX, v ^ 0x55)
        uc.reg_write(ux.UC_X86_REG_EDX, self.nfinte)
        uc.reg_write(ux.UC_X86_REG_ESP, (esp + 4 + pulizia(ind)) & 0xffffffff)
        uc.reg_write(ux.UC_X86_REG_EIP, ritorno)

    @staticmethod
    def valore(r):
        """Una parola d'ingresso: numero in virgola mobile, intero piccolo, puntatore alla memoria
        di prova, oppure bit a caso."""
        x = r.random()
        if x < 0.30:
            scelta = r.random()
            f = r.uniform(-1000, 1000) if scelta < 0.5 else r.uniform(0, 1) if scelta < 0.8 else float(r.randint(-50, 50))
            return struct.unpack('<I', struct.pack('<f', f))[0]
        if x < 0.55:
            return r.randint(-4, 300) & 0xffffffff
        if x < 0.82:
            return PROVA + 4 * r.randrange(DIM * 3 // 16)
        if x < 0.90:
            return r.getrandbits(32)
        return r.randint(0, 1)

    def immagine(self):
        out = bytearray()
        for ind, dati, scrivibile in self.zone:
            out += struct.pack('<III', ind, len(dati), int(scrivibile)) + dati
        return bytes(out)

    def nuovo_caso(self, funzione):
        r = self.caso
        prova = struct.pack('<%dI' % (DIM // 4), *[self.valore(r) for _ in range(DIM // 4)])
        stack = bytearray(DIM)
        argomenti = [self.valore(r) for _ in range(48)]
        struct.pack_into('<I48I', stack, CIMA - STACK, RITORNO, *argomenti)
        reg = [self.valore(r) for _ in range(8)]
        reg[4] = CIMA
        st = [_in_float80(struct.unpack('<f', struct.pack('<I', v))[0])
              for v in (self.valore(r) & 0x7fffffff | 0x30000000 if k else self.valore(r) for k in range(3))]
        return funzione, reg, prova, bytes(stack), st, [self.valore(r) for _ in range(8)]

    def emula(self, caso):
        """Esegue l'originale. Restituisce None se l'esecuzione non arriva in fondo (accesso a
        memoria non mappata, troppe istruzioni), altrimenti (registri, df, cima x87, st, memoria)."""
        funzione, reg, prova, stack, st0, self.finte = caso
        self.nfinte, self.fuori_strada = 0, False
        uc = self.uc
        uc.mem_write(PROVA, prova)
        uc.mem_write(STACK, stack)
        for k, r in enumerate(self.reg):
            uc.reg_write(r, reg[k])
        uc.reg_write(ux.UC_X86_REG_EFLAGS, 0x202)
        uc.reg_write(ux.UC_X86_REG_FPSW, 5 << 11)
        uc.reg_write(ux.UC_X86_REG_FPCW, PAROLA_FPU)
        uc.reg_write(ux.UC_X86_REG_FPTAG, 0x03ff)
        for k in range(8):
            uc.reg_write(ux.UC_X86_REG_FP0 + k, struct.unpack('<QH', st0[k - 5]) if k >= 5 else (0, 0))
        self.scritte = set()
        esito = None
        try:
            uc.emu_start(funzione, RITORNO, count=MAX_ISTRUZIONI)
            finito = uc.reg_read(ux.UC_X86_REG_EIP) == RITORNO and not self.fuori_strada
        except unicorn.UcError:
            finito = False
        if finito:
            mem = {}
            for a in self.scritte:
                z = self._zona(a, prova, stack)
                if z is None:
                    continue
                ora = bytes(uc.mem_read(a, 1))[0]
                if ora != z:
                    mem[a] = ora
            cima = (uc.reg_read(ux.UC_X86_REG_FPSW) >> 11) & 7
            st = []
            for k in range(8):
                m, e = uc.reg_read(ux.UC_X86_REG_FP0 + k)
                st.append(struct.pack('<QH', m, e & 0xffff))
            esito = ([uc.reg_read(r) for r in self.reg], (uc.reg_read(ux.UC_X86_REG_EFLAGS) >> 10) & 1,
                     cima, st, mem)
        # rimette a posto l'immagine per il caso seguente
        for ind, dati, scrivibile in self.zone:
            if scrivibile:
                for a in self.scritte:
                    if ind <= a < ind + len(dati):
                        uc.mem_write(a, dati[a - ind:a - ind + 1])
        return esito

    def _zona(self, a, prova, stack):
        if PROVA <= a < PROVA + DIM:
            return prova[a - PROVA]
        if STACK <= a < STACK + DIM:
            return stack[a - STACK]
        for ind, dati, _ in self.zone:
            if ind <= a < ind + len(dati):
                return dati[a - ind]
        return None


def _in_float80(v):
    """Numero Python -> 10 byte del formato esteso x87."""
    if v == 0 or v != v or v in (float('inf'), float('-inf')):
        return bytes(10)
    m, e = math.frexp(abs(v))                          # v = m * 2**e, 0.5 <= m < 1
    return struct.pack('<QH', int(m * (1 << 64)), (e - 1 + 16383) | (0x8000 if v < 0 else 0))


def _coda_c(tr, tutte, isolate):
    """Il C che il banco aggiunge a quello tradotto: avvio delle funzioni e, nel modo --isolate,
    le risposte finte delle chiamate verso l'esterno."""
    out = ['', 'void x86_finta(uint32_t n);']
    if isolate:
        esterne, importate = set(), set()
        for f, _ in tutte.values():
            esterne |= f.chiamate
            importate |= f.importate
        for a in sorted(esterne):
            out.append('void finta_%06x(void) { x86_finta(%d); }' % (a, tr.pulizia(a)))
        for imp in sorted(importate):
            out.append('void %s(void) { x86_finta(0); }' % x86_a_c._nome_importata(imp))
        note = sorted((a, tr.pulizia(a)) for a in tr.bersagli_di_chiamata() if tr.pulizia(a))
        out.append('static const uint32_t pulizia[][2] = { %s {0, 0} };' % ' '.join('{0x%xu, %d},' % x for x in note))
        out += ['void x86_chiama(uint32_t indirizzo)', '{',
                '    int a = 0, b = %d;' % (len(note) - 1),
                '    while (a <= b) {',
                '        int m = (a + b) / 2;',
                '        if (pulizia[m][0] == indirizzo) { x86_finta(pulizia[m][1]); return; }',
                '        if (pulizia[m][0] < indirizzo) a = m + 1; else b = m - 1;',
                '    }', '    x86_finta(0);', '}']
        out += ['void banco_avvia(uint32_t indirizzo)', '{', '    switch (indirizzo) {']
        out += ['    case 0x%xu: f_%06x(); break;' % (a, a) for a in sorted(tutte)]
        out += ['    default: x86_non_tradotta(indirizzo); break;', '    }', '}', '']
    else:
        out.append('void banco_avvia(uint32_t indirizzo) { x86_chiama(indirizzo); }')
    return '\n'.join(out) + '\n'


def _float80(b):
    m, e = struct.unpack('<QH', b)
    segno = -1.0 if e & 0x8000 else 1.0
    e &= 0x7fff
    if e == 0x7fff:
        return float('nan') if m << 1 & 0xffffffffffffffff else segno * float('inf')
    try:
        return segno * m * 2.0 ** (e - 16383 - 63)
    except OverflowError:
        return segno * float('inf')


def _leggi_risultati(percorso):
    with open(percorso, 'rb') as f:
        d = f.read()
    pos, out = 0, []
    while pos + 4 + 40 + 80 <= len(d):
        esito = struct.unpack_from('<I', d, pos)[0]
        r = struct.unpack_from('<10I', d, pos + 4)
        st = [d[pos + 44 + 10 * k:pos + 54 + 10 * k] for k in range(8)]
        pos += 124
        mem = {}
        while True:
            a = struct.unpack_from('<I', d, pos)[0]
            if a == 0xffffffff:
                pos += 4
                break
            mem[a] = d[pos + 4]
            pos += 5
        out.append((esito, list(r[:8]), r[8], r[9], st, mem))
    return out


NOMI = ['eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi']


def _solo_nan_quieto(a, v, mem, omem):
    """Vero se il byte `a` differisce dall'originale solo perché un NaN segnalante è diventato
    quieto. Un x87 vero, caricando da memoria un NaN segnalante (fld), ne alza il bit "quieto";
    l'emulatore (Unicorn, da QEMU 5) lo lascia com'è. La traduzione gira su un x87 vero, quindi
    qui ha ragione lei: 0x7f800003 nell'originale emulato, 0x7fc00003 nella traduzione."""
    o = omem.get(a)
    if o is None or mem.get(a + 1) != omem.get(a + 1) or mem.get(a + 1) is None or mem[a + 1] & 0x7f != 0x7f:
        return False
    if o ^ v == 0x40 and o & 0xc0 == 0x80:              # float: esponente tutto a uno, bit 22
        return True
    return o ^ v == 0x08 and o & 0xf8 == 0xf0           # double: esponente tutto a uno, bit 51


def _differenza(orig, trad, tolleranza):
    """Prima differenza fra originale e traduzione, o None se coincidono."""
    esito, reg, df, cima, st, mem = trad
    oreg, odf, ocima, ost, omem = orig
    if esito:
        return {1: 'la traduzione accede a memoria non valida', 2: 'la traduzione chiama codice non tradotto',
                3: 'la traduzione solleva un\'eccezione', 4: 'la traduzione non termina', 5: 'stack x87 spostato diversamente dal previsto'}[esito]
    for k in range(8):
        if reg[k] != oreg[k]:
            return '%s: originale 0x%08x, traduzione 0x%08x' % (NOMI[k], oreg[k], reg[k])
    if df != odf:
        return 'flag di direzione diverso'
    if cima != ocima:
        return 'stack x87: cima %d nell\'originale, %d nella traduzione' % (ocima, cima)
    for k in range(cima, 8 if cima else 0):                # i registri x87 occupati
        if st[k] != ost[k]:
            a, b = _float80(ost[k]), _float80(st[k])
            if a != a and b != b:
                continue
            if tolleranza and abs(a - b) <= tolleranza * max(1.0, abs(a)):
                continue
            return 'st(%d): originale %r, traduzione %r' % (k - cima, a, b)
    if mem != omem:
        tollerati = {a for a, v in mem.items() if _solo_nan_quieto(a, v, mem, omem)}
        mem = {a: v for a, v in mem.items() if a not in tollerati}
        omem = {a: v for a, v in omem.items() if a not in tollerati}
    if mem != omem:
        diversi = sorted(a for a in set(mem) | set(omem) if mem.get(a) != omem.get(a))
        a = diversi[0]
        return 'memoria a 0x%08x: originale %s, traduzione %s (%d byte diversi)' % (
            a, 'invariato' if a not in omem else '0x%02x' % omem[a],
            'invariato' if a not in mem else '0x%02x' % mem[a], len(diversi))
    return None


def verifica(pe, ingressi, prove=100, seme=1, riempi_bss=True, escludi=(), cartella=None, ottimizza='-O1',
             avanzamento=None, isolate=False):
    """Verifica le funzioni date. Restituisce un elenco di dizionari, uno per funzione:
    stato ('uguale', 'diversa', 'non verificabile', 'nessun caso valido'), casi validi, dettagli."""
    tr = Traduttore(pe, escludi)
    banco = Banco(pe, seme, riempi_bss)
    esiti, da_provare, tutte = [], [], {}
    if isolate:
        tr.chiamata = 'finta_%06x'
        banco.importate_finte()
    for ind in ingressi:
        motivo = None
        if isolate:
            try:
                fatte = {ind: tr.traduci(ind)}
                if ind in fatte[ind][0].chiamate:
                    motivo = 'chiama se stessa'
            except NonTradotta as e:
                motivo = 'non tradotta: %s' % e
        else:
            fatte, fallite = tr.traduci_tutte([ind], chiusura=True)
            if fallite:
                a, m = next(iter(fallite.items()))
                motivo = 'non tradotta 0x%x: %s' % (a, m)
            elif any(f.importate for f, _ in fatte.values()):
                motivo = 'chiama funzioni di Windows'
            elif any(f.indirette for f, _ in fatte.values()):
                motivo = 'ha chiamate a destinazione calcolata'
        if not motivo:
            macchina = sorted(set().union(*(f.macchina for f, _ in fatte.values())))
            if macchina:
                motivo = 'non confrontabile con l\'emulatore (%s)' % ', '.join(macchina)
        if motivo:
            esiti.append({'funzione': ind, 'stato': 'non verificabile', 'motivo': motivo})
            continue
        tutte.update(fatte)
        da_provare.append((ind, fatte))
    if not da_provare:
        return esiti
    tmp = cartella or tempfile.mkdtemp(prefix='confronta_x86_')
    with open(os.path.join(tmp, 'tradotto.c'), 'w') as f:
        f.write(x86_a_c.scrivi_c(tutte, intestazione=os.path.join(QUI, 'x86rt.h'), chiamata=tr.chiamata,
                                 smistamento=not isolate))
        f.write(_coda_c(tr, tutte, isolate))
    with open(os.path.join(tmp, 'banco.c'), 'w') as f:
        f.write(BANCO_C.replace('"x86rt.h"', '"%s"' % os.path.join(QUI, 'x86rt.h'))
                % {'prova': PROVA, 'stack': STACK, 'dim': DIM})
    banco_exe = os.path.join(tmp, 'banco')
    # il compilatore: gcc, oppure quello della variabile CC (per esempio CC="zig cc")
    c = subprocess.run(shlex.split(os.environ.get('CC') or 'gcc') + [ottimizza, '-fPIE', '-pie', '-frounding-math', '-fno-strict-aliasing', '-w', '-DX86_COME_QEMU',
                        '-o', banco_exe, os.path.join(tmp, 'banco.c'), os.path.join(tmp, 'tradotto.c'), '-lm'],
                       capture_output=True, text=True)
    if c.returncode:
        raise NonTradotta('il C prodotto non si compila:\n' + c.stderr[:3000])
    with open(os.path.join(tmp, 'immagine.bin'), 'wb') as f:
        f.write(banco.immagine())
    for n, (ind, fatte) in enumerate(da_provare):
        if avanzamento:
            avanzamento(n, len(da_provare), ind)
        casi, attesi = [], []
        tentativi = 0
        if isolate:
            f0 = fatte[ind][0]
            banco.isolata = (set(f0.istr), {i.ind + i.dim for i in f0.istr.values() if i.mn == 'call'},
                             {i.coda for i in f0.istr.values() if i.coda is not None}, tr.pulizia,
                             any(i.mn == 'jmp' and i.coda is None and not i.succ for i in f0.istr.values()))
        while len(casi) < prove and tentativi < prove * 4:
            tentativi += 1
            caso = banco.nuovo_caso(ind)
            r = banco.emula(caso)
            if r is not None:
                casi.append(caso)
                attesi.append(r)
        info = {'funzione': ind, 'istruzioni': sum(len(f.istr) for f, _ in fatte.values()),
                'funzioni_coinvolte': len(fatte), 'x87': sum(f.x87 for f, _ in fatte.values()),
                'trascendenti': sorted(set().union(*[f.trascendenti for f, _ in fatte.values()])),
                'casi': len(casi), 'tentativi': tentativi}
        if not casi:
            info['stato'] = 'nessun caso valido'
            esiti.append(info)
            continue
        with open(os.path.join(tmp, 'casi.bin'), 'wb') as f:
            for funzione, reg, prova, stack, st0, finte in casi:
                f.write(struct.pack('<18I', funzione, *reg, PAROLA_FPU, *finte) + b''.join(st0) + prova + stack)
        ris = os.path.join(tmp, 'risultati.bin')
        subprocess.run([banco_exe, os.path.join(tmp, 'immagine.bin'), os.path.join(tmp, 'casi.bin'), ris],
                       capture_output=True)
        ottenuti = _leggi_risultati(ris)
        tolleranza = 1e-9 if info['trascendenti'] else 0
        diversi, primo = 0, None
        for k, atteso in enumerate(attesi):
            d = _differenza(atteso, ottenuti[k], tolleranza) if k < len(ottenuti) else 'il banco di prova si è interrotto'
            if d:
                diversi += 1
                primo = primo or 'caso %d: %s' % (k, d)
        info['diversi'] = diversi
        info['stato'] = 'diversa' if diversi else 'uguale'
        if primo:
            info['dettaglio'] = primo
        esiti.append(info)
    return esiti


def verifica_locali(pe, ingressi, prove=30, seme=1, riempi_bss=True, escludi=(), cartella=None, ottimizza='-O1',
                    avanzamento=None, effetti=None):
    """Confronta, funzione per funzione, la traduzione con i registri locali (Traduttore.locali) con quella
    normale, che è il riferimento già verificato con l'emulatore. Tutte e due compilate, stessi ingressi,
    ogni funzione da sola come con --isolate (le chiamate verso l'esterno ricevono la stessa risposta finta).
    Qui l'emulatore non serve, quindi si fa in pochi minuti. Rende gli esiti come verifica()."""
    banco = Banco(pe, seme, riempi_bss)
    banco.importate_finte()
    esiti, da_provare = [], []
    tmp = cartella or tempfile.mkdtemp(prefix='confronta_x86_')
    programmi = []
    for locali in (False, True):
        tr = Traduttore(pe, escludi)
        tr.chiamata, tr.locali, tr.banco = 'finta_%06x', locali, True
        tr.effetti_noti = dict(effetti or {})
        tutte = {}
        for ind in ingressi:
            try:
                tutte[ind] = tr.traduci(ind)
            except NonTradotta as e:
                if not locali:
                    esiti.append({'funzione': ind, 'stato': 'non verificabile', 'motivo': 'non tradotta: %s' % e})
                continue
            if not locali:
                da_provare.append(ind)
        nome = 'locali' if locali else 'normale'
        with open(os.path.join(tmp, nome + '.c'), 'w') as f:
            f.write('extern int x86_banco_x87;\n')
            f.write(x86_a_c.scrivi_c(tutte, intestazione=os.path.join(QUI, 'x86rt.h'), chiamata=tr.chiamata,
                                     smistamento=False, locali=locali))
            f.write(_coda_c(tr, tutte, True))
        if locali:
            profonde = {a_: f_.x87_massimo for a_, (f_, _) in tutte.items() if f_.x87_statico}
        with open(os.path.join(tmp, 'banco.c'), 'w') as f:
            f.write(BANCO_C.replace('"x86rt.h"', '"%s"' % os.path.join(QUI, 'x86rt.h'))
                    % {'prova': PROVA, 'stack': STACK, 'dim': DIM})
        exe = os.path.join(tmp, 'banco-' + nome)
        c = subprocess.run(shlex.split(os.environ.get('CC') or 'gcc') + [ottimizza, '-fPIE', '-pie', '-frounding-math',
                            '-fno-strict-aliasing', '-w', '-DX86_COME_QEMU'] + shlex.split(os.environ.get('CFLAGS_BANCO', '')) + [
                            '-o', exe, os.path.join(tmp, 'banco.c'), os.path.join(tmp, nome + '.c'), '-lm'],
                           capture_output=True, text=True)
        if c.returncode:
            raise NonTradotta('il C prodotto (%s) non si compila:\n%s' % (nome, c.stderr[:3000]))
        programmi.append(exe)
    with open(os.path.join(tmp, 'immagine.bin'), 'wb') as f:
        f.write(banco.immagine())
    ambiente = dict(os.environ, BANCO_MS='300')
    for n, ind in enumerate(da_provare):
        if avanzamento:
            avanzamento(n, len(da_provare), ind)
        with open(os.path.join(tmp, 'casi.bin'), 'wb') as f:
            for _ in range(prove):
                funzione, reg, prova, stack, st0, finte = banco.nuovo_caso(ind)
                f.write(struct.pack('<18I', funzione, *reg, PAROLA_FPU, *finte) + b''.join(st0) + prova + stack)
        in_corso = [subprocess.Popen([exe, os.path.join(tmp, 'immagine.bin'), os.path.join(tmp, 'casi.bin'),
                                      os.path.join(tmp, 'ris%d.bin' % k)], env=ambiente,
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) for k, exe in enumerate(programmi)]
        for q in in_corso:
            q.wait()
        a, b = (_leggi_risultati(os.path.join(tmp, 'ris%d.bin' % k)) for k in (0, 1))
        validi = diversi = 0
        primo = None
        for k in range(prove):
            if k >= len(a) or a[k][0]:                  # il riferimento non è arrivato in fondo: caso non valido
                # (se si ferma su un indirizzo sbagliato e i locali no, non è un errore: con i registri locali il
                # compilatore toglie le letture in memoria il cui valore non serve)
                # (e se finisce il tempo, i locali possono farcela perché sono più veloci: esito 4)
                if k < len(a) and a[k][0] not in (1, 4) and (k >= len(b) or not b[k][0]):
                    diversi += 1
                    primo = primo or 'caso %d: il riferimento si ferma (esito %d), i locali no' % (k, a[k][0])
                continue
            validi += 1
            d = None
            if k >= len(b):
                d = 'il banco di prova si è interrotto'
            elif b[k][0]:
                d = 'i locali si fermano (esito %d)' % b[k][0]
            else:                                       # i registri x87 liberi (sopra la cima) non contano
                st_a, st_b = list(a[k][4]), list(b[k][4])
                if profonde.get(ind, 0) > 5:            # più valori dei posti liberi del banco (5): il riferimento
                    st_a[5:] = st_b[5:] = [b'', b'', b'']   # li scrive sopra i tre valori di prova, i locali no
                d = _differenza((a[k][1], a[k][2], a[k][3], st_a, a[k][5]), b[k][:4] + (st_b, b[k][5]), 0)
            if d:
                diversi += 1
                primo = primo or 'caso %d: %s' % (k, d)
        info = {'funzione': ind, 'casi': validi, 'diversi': diversi, 'istruzioni': 0, 'x87': 0,
                'stato': 'diversa' if diversi else 'uguale' if validi else 'nessun caso valido'}
        if primo:
            info['dettaglio'] = primo
        esiti.append(info)
    return esiti


def main():
    ap = argparse.ArgumentParser(
        description='Confronta le funzioni x86 originali (emulate) con il C prodotto da x86_a_c.py.')
    ap.add_argument('file', help='eseguibile Windows PE a 32 bit')
    ap.add_argument('indirizzi', nargs='*', type=lambda t: int(t, 16), help='funzioni da verificare (0x401000)')
    ap.add_argument('--tutte', action='store_true', help='tutte le funzioni chiamate direttamente')
    ap.add_argument('--isolate', action='store_true',
                    help='prova ogni funzione da sola, con risposte finte al posto delle chiamate verso l\'esterno')
    ap.add_argument('--massimo', type=int, help='con --tutte: al più questo numero di funzioni')
    ap.add_argument('--prove', type=int, default=100, help='casi di prova per funzione (predefinito 100)')
    ap.add_argument('--seme', type=int, default=1, help='seme dei numeri casuali (predefinito 1)')
    ap.add_argument('--bss-a-zero', action='store_true',
                    help='lascia a zero i dati non inizializzati invece di riempirli di valori di prova')
    ap.add_argument('--escludi', action='append', type=x86_a_c._intervallo, default=[], metavar='DA-A',
                    help='zona di codice da non tradurre, in esadecimale (ripetibile)')
    ap.add_argument('--ottimizza', default='-O1', help='opzione di ottimizzazione per gcc, da scrivere con l\'uguale: --ottimizza=-O2 (predefinita -O1)')
    ap.add_argument('--cartella', help='dove lasciare il C prodotto e il banco di prova')
    ap.add_argument('--locali', action='store_true',
                    help='confronta la traduzione con i registri locali (x86_a_c.py --locali) con quella normale, '
                         'tutte e due compilate: senza emulatore, ogni funzione da sola')
    ap.add_argument('--effetti-x87', metavar='FILE', help='con --locali: il file degli effetti x87 noti (vedi x86_a_c.py)')
    ap.add_argument('--json', help='salva gli esiti in un file JSON')
    args = ap.parse_args()
    try:
        pe = PE.apri(args.file)
        ingressi = list(args.indirizzi)
        if args.tutte:
            ingressi = sorted(Traduttore(pe, args.escludi).bersagli_di_chiamata())
            if args.massimo:
                passo = max(1, len(ingressi) // args.massimo)
                ingressi = ingressi[::passo][:args.massimo]
        if not ingressi:
            ap.error('indicare almeno un indirizzo oppure --tutte')
        if args.cartella:
            os.makedirs(args.cartella, exist_ok=True)
        avanza = (lambda n, t, i: print('\r%d/%d' % (n + 1, t), end='', file=sys.stderr, flush=True)) \
            if len(ingressi) > 20 else None
        if args.locali:
            esiti = verifica_locali(pe, ingressi, args.prove, args.seme, not args.bss_a_zero, args.escludi,
                                    args.cartella, args.ottimizza, avanza,
                                    x86_a_c.leggi_effetti(args.effetti_x87) if args.effetti_x87 else None)
        else:
            esiti = verifica(pe, ingressi, args.prove, args.seme, not args.bss_a_zero, args.escludi, args.cartella,
                             args.ottimizza, avanza, args.isolate)
    except (OSError, ErrorePE, NonTradotta) as e:
        print('Errore: %s' % e, file=sys.stderr)
        return 1
    conta = {}
    for e in esiti:
        conta[e['stato']] = conta.get(e['stato'], 0) + 1
        if len(esiti) <= 40 or e['stato'] == 'diversa':
            riga = '0x%06x  %-18s' % (e['funzione'], e['stato'])
            if 'casi' in e:
                riga += ' %3d casi, %4d istruzioni, %3d x87' % (e['casi'], e['istruzioni'], e['x87'])
            riga += '  ' + e.get('motivo', e.get('dettaglio', ''))
            print(riga)
    print('\nRiepilogo: ' + ', '.join('%s %d' % (k, v) for k, v in sorted(conta.items())))
    if args.json:
        with open(args.json, 'w') as f:
            json.dump(esiti, f, indent=1, ensure_ascii=False)
    return 1 if conta.get('diversa') else 0


if __name__ == '__main__':
    sys.exit(main())
