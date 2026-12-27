/* x86rt.h — supporto per il C prodotto da x86_a_c.py (retro-tools, licenza MIT).
 *
 * Modello: i registri x86 sono una variabile globale (X), lo stack del programma originale vive
 * nella memoria emulata e viene mosso da ESP come nell'originale, la memoria sta agli indirizzi
 * originali. Di norma un indirizzo a 32 bit viene usato così com'è: funziona compilando a 32 bit
 * oppure a 64 bit se l'immagine del programma è mappata al suo indirizzo originale (sotto i 4 GB).
 * Per mettere la memoria altrove definire X86_MEM prima di includere questo file, per esempio
 *     #define X86_MEM(a) ((uintptr_t)(memoria + (uint32_t)(a)))
 * oppure compilare con -DX86_MEM_SPOSTATA: indirizzo più la variabile x86_mem_base.
 *
 * Limiti dichiarati: host little-endian; l'unità in virgola mobile x87 è resa con x86_fl, che
 * è l'x87 vero solo su processori x86 (lì il risultato è identico all'originale, parola di controllo
 * compresa); su altri processori la precisione è quella di x86_fl dell'host.
 */
#ifndef X86RT_H
#define X86RT_H
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <fenv.h>

/* Tipo dei registri x87. Di norma long double: sui processori x86 è l'x87 vero (80 bit).
 * In WebAssembly long double è a 128 bit calcolato in software, molto lento: lì si usa double
 * (53 bit di mantissa invece di 64, come un x87 con la precisione a 53 bit che usano molti giochi).
 * Sull'ARM a 32 bit long double è già a 64 bit: vale lo stesso.
 * Si può scegliere a mano definendo X86_FL_DOUBLE prima di includere questo file. */
#if (defined(__wasm__) || defined(__arm__)) && !defined(X86_FL_DOUBLE)
#define X86_FL_DOUBLE
#endif
#ifdef X86_FL_DOUBLE
typedef double x86_fl;
#define X86_LM(f) f              /* funzioni matematiche per x86_fl: sin, rint... */
#else
typedef long double x86_fl;
#define X86_LM(f) f##l           /* sinl, rintl... */
#endif

typedef union { uint32_t d; uint16_t w; struct { uint8_t l, h; } b; } x86_reg;

typedef struct {
    x86_reg a, c, d, b, sp, bp, si, di;
    uint32_t fs;             /* base del segmento FS: su Windows il blocco del thread (TIB) */
    uint8_t df;              /* flag di direzione (gli altri flag sono variabili locali) */
    uint16_t fcw;            /* parola di controllo x87 */
    uint16_t fsw;            /* parola di stato x87: solo C0, C1, C2, C3 */
    int ftop;                /* cima dello stack x87 */
    x86_fl fst[8];      /* registri x87 fisici */
} x86_cpu;

#ifdef X86_CPU_ESTERNA
/* Modo libreria (x86_a_c.scrivi_libreria): il codice tradotto sta in una libreria caricata all'avvio,
 * che ha la sua CPU; il programma la usa tramite questo puntatore (definito nel ponte del programma). */
extern x86_cpu *x86_X;
#define X (*x86_X)
void x86_libreria_base(uintptr_t base);      /* con la memoria spostata: la base scelta, alla libreria */
#else
extern x86_cpu X;            /* da definire una volta: x86_cpu X; */
#endif

#define EAX X.a.d
#define ECX X.c.d
#define EDX X.d.d
#define EBX X.b.d
#define ESP X.sp.d
#define EBP X.bp.d
#define ESI X.si.d
#define EDI X.di.d
#define AX X.a.w
#define CX X.c.w
#define DX X.d.w
#define BX X.b.w
#define SP X.sp.w
#define BP X.bp.w
#define SI X.si.w
#define DI X.di.w
#define AL X.a.b.l
#define CL X.c.b.l
#define DL X.d.b.l
#define BL X.b.b.l
#define AH X.a.b.h
#define CH X.c.b.h
#define DH X.d.b.h
#define BH X.b.b.h

/* --- memoria ------------------------------------------------------------------------------ */
#ifndef X86_MEM
#ifdef X86_MEM_SPOSTATA
/* Memoria spostata: l'indirizzo a 32 bit del programma più una base scelta all'avvio
 * (x86_mem_base, da definire nel programma), quando agli indirizzi originali c'è già altro.
 * Qui è dichiarata costante: si scrive una volta sola, prima di eseguire il programma, e così
 * il compilatore non la rilegge dopo ogni scrittura in memoria. */
#ifdef X86_MEM_BASE_SCRIVIBILE
extern uintptr_t x86_mem_base;            /* nel file che la sceglie */
#else
extern const uintptr_t x86_mem_base;
#endif
#define X86_MEM(a) (x86_mem_base + (uint32_t)(a))
#else
#define X86_MEM(a) ((uintptr_t)(uint32_t)(a))
#endif
#endif
typedef uint16_t __attribute__((may_alias, aligned(1))) x86_u16;
typedef uint32_t __attribute__((may_alias, aligned(1))) x86_u32;
typedef uint64_t __attribute__((may_alias, aligned(1))) x86_u64;
typedef float    __attribute__((may_alias, aligned(1))) x86_f32;
typedef double   __attribute__((may_alias, aligned(1))) x86_f64;
#define M8(a)   (*(uint8_t *)X86_MEM(a))
#define M16(a)  (*(x86_u16 *)X86_MEM(a))
#define M32(a)  (*(x86_u32 *)X86_MEM(a))
#define M64(a)  (*(x86_u64 *)X86_MEM(a))
#define MF32(a) (*(x86_f32 *)X86_MEM(a))
#define MF64(a) (*(x86_f64 *)X86_MEM(a))

#define PUSH32(v) do { uint32_t x86_t = (v); ESP -= 4; M32(ESP) = x86_t; } while (0)
#define PUSH16(v) do { uint16_t x86_t = (v); ESP -= 2; M16(ESP) = x86_t; } while (0)
#define POP32(d)  do { uint32_t x86_t = M32(ESP); ESP += 4; (d) = x86_t; } while (0)
#define POP16(d)  do { uint16_t x86_t = M16(ESP); ESP += 2; (d) = x86_t; } while (0)

/* --- da fornire a chi usa il codice tradotto ------------------------------------------------ */
void x86_chiama(uint32_t indirizzo);          /* chiamata indiretta: la genera x86_a_c.py */
void x86_non_tradotta(uint32_t indirizzo);    /* destinazione non tradotta */
/* Solo con x86_a_c.py --controlla-registri: la funzione a `funzione`, chiamata con ritorno a `ritorno`,
 * è tornata con EBX, ESI, EDI o EBP diversi da prima (gli altri argomenti: i valori di prima). */
void x86_registri_cambiati(uint32_t ritorno, uint32_t funzione, uint32_t ebx, uint32_t esi, uint32_t edi, uint32_t ebp);
/* La guardia (solo con --controlla-registri): messo in x86_guardia un indirizzo della memoria del programma
 * e in x86_guardia_valore i quattro byte che ci stanno, prima e dopo ogni chiamata si guarda se sono ancora
 * quelli; se no x86_guardia_cambiata(ritorno, funzione, dopo): `dopo` 1 = al ritorno da `funzione` (0 = una
 * funzione di Windows), 0 = prima di chiamarla, cioè nel corpo della funzione che contiene `ritorno`.
 * Chi la scrive rimette x86_guardia_valore, o azzera x86_guardia. Per trovare chi scrive dove non deve. */
extern uint32_t x86_guardia, x86_guardia_valore;
void x86_guardia_cambiata(uint32_t ritorno, uint32_t funzione, int dopo);
void x86_eccezione(int numero);               /* 0 divisione per zero, 3 int3, 6 istruzione non valida */
/* Solo se il programma usa queste istruzioni: la risposta dipende dalla macchina che si vuole
 * far vedere al programma. */
uint64_t x86_rdtsc(void);                     /* contatore dei cicli del processore */
void x86_cpuid(void);                         /* legge EAX, scrive EAX, EBX, ECX, EDX */
uint32_t x86_in(uint16_t porta, int byte);    /* lettura da una porta di ingresso/uscita */
void x86_out(uint16_t porta, uint32_t valore, int byte);

static inline unsigned x86_par(uint32_t v) { return !(__builtin_popcount(v & 0xff) & 1); }

/* --- x87 ------------------------------------------------------------------------------------ */
#define ST(i) X.fst[(X.ftop + (i)) & 7]
#define X86_C0 0x0100
#define X86_C1 0x0200
#define X86_C2 0x0400
#define X86_C3 0x4000

static inline void x86_fpush(x86_fl v) { X.ftop = (X.ftop - 1) & 7; X.fst[X.ftop] = v; }
static inline void x86_fpop(void) { X.ftop = (X.ftop + 1) & 7; }
/* Parola di stato. Su x86 i sei bit bassi (eccezioni accumulate: operazione non valida, divisione
 * per zero, risultato inesatto...) si leggono dall'x87 vero, che ha fatto gli stessi calcoli.
 * Con X86_COME_QEMU si tiene solo la divisione per zero, come fa l'emulatore (vedi più sotto). */
static inline uint16_t x86_fnstsw(void)
{
    uint16_t sw = (uint16_t)((X.fsw & 0x473f) | (X.ftop << 11));
#if !defined(X86_COME_QEMU) && (defined(__i386__) || defined(__x86_64__))
    uint16_t vera;
    __asm__ volatile ("fnstsw %0" : "=m" (vera));
    sw |= vera & 0x3f;
#endif
    return sw;
}

/* La stessa, per il codice con lo stack x87 statico (x86_a_c.py, locali): la cima la dice chi chiama. */
static inline uint16_t x86_fnstsw_t(int cima)
{
    int vera = X.ftop;
    X.ftop = cima;
    uint16_t sw = x86_fnstsw();
    X.ftop = vera;
    return sw;
}
void x86_x87_sbilanciato(uint32_t indirizzo);  /* (locali) una chiamata ha spostato lo stack x87 diversamente dal previsto */

static inline void x86_fnclex(void)
{
    X.fsw &= ~0x00ff;
#if defined(__i386__) || defined(__x86_64__)
    __asm__ volatile ("fnclex");
#endif
}

static inline x86_fl x86_fdiv(x86_fl a, x86_fl b)
{
#ifdef X86_COME_QEMU
    if (b == 0) X.fsw |= 0x0004;
#endif
    return a / b;
}

/* fxam: che tipo di numero è ST(0). C1 = segno; C3 C2 C0 = 001 NaN, 010 normale, 011 infinito,
 * 100 zero, 110 denormale. Il registro vuoto (101) non è reso: lo stack x87 non ha le etichette. */
static inline void x86_fxam(x86_fl v)
{
    X.fsw &= ~(X86_C0 | X86_C1 | X86_C2 | X86_C3);
    if (__builtin_signbit(v)) X.fsw |= X86_C1;
    switch (__builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, v)) {
    case FP_NAN: X.fsw |= X86_C0; break;
    case FP_NORMAL: X.fsw |= X86_C2; break;
    case FP_INFINITE: X.fsw |= X86_C2 | X86_C0; break;
    case FP_ZERO: X.fsw |= X86_C3; break;
    default: X.fsw |= X86_C3 | X86_C2; break;
    }
}

static inline void x86_fcom(x86_fl a, x86_fl b)
{
    X.fsw &= ~(X86_C0 | X86_C2 | X86_C3);
    if (__builtin_isunordered(a, b)) X.fsw |= X86_C0 | X86_C2 | X86_C3;
    else if (a < b) X.fsw |= X86_C0;
    else if (a == b) X.fsw |= X86_C3;
}

/* Parola di controllo: precisione (bit 8-9) e arrotondamento (bit 10-11). Su x86 viene caricata
 * davvero nell'x87, così x86_fl si comporta come nel programma originale. */
static inline void x86_fldcw(uint16_t cw)
{
    X.fcw = cw;
#if defined(__i386__) || defined(__x86_64__)
    cw |= 0x003f;            /* le eccezioni restano mascherate: mai un segnale dal sistema */
    __asm__ volatile ("fldcw %0" : : "m" (cw));
#elif defined(__arm__)
    /* niente fesetround: cambiare modo costa caro sull'ARM, e i programmi lo fanno a ogni conversione
     * in intero (che sceglie l'arrotondamento a mano, in x86_arrotonda) */
#else
    static const int modo[4] = { FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO };
    fesetround(modo[(cw >> 10) & 3]);
#endif
}

static inline void x86_finit(void) { X.ftop = 0; X.fsw = 0; x86_fnclex(); x86_fldcw(0x037f); }

/* Con l'x87 vero (long double su x86) alcune operazioni si fanno con le istruzioni x87, non con la
 * libreria matematica: così il risultato non dipende dalla libreria del sistema (quella di zig per
 * Windows, per esempio, calcola rintl in software senza guardare la parola di controllo). */
#if !defined(X86_FL_DOUBLE) && (defined(__i386__) || defined(__x86_64__))
#define X86_X87_VERO 1
#endif

/* Arrotondamento all'intero secondo la parola di controllo. Con l'x87 vero la parola di controllo
 * è caricata nel processore e frndint la rispetta; altrimenti (double, o WebAssembly, che non cambia
 * modo di arrotondamento) lo si sceglie qui a mano. */
static inline x86_fl x86_arrotonda(x86_fl v)
{
#ifdef X86_X87_VERO
    __asm__ volatile ("frndint" : "+t" (v));   /* volatile: dipende dalla parola di controllo */
    return v;
#else
    switch ((X.fcw >> 10) & 3) {
    case 1: return X86_LM(floor)(v);
    case 2: return X86_LM(ceil)(v);
    case 3: return X86_LM(trunc)(v);
    default: return X86_LM(rint)(v);
    }
#endif
}
#ifndef X86_X87_VERO
/* Senza x87: per i numeri che stanno comodi in 32 bit l'arrotondamento si fa a mano dalla parte intera e dal
 * resto (esatti), senza chiamare la libreria matematica (sull'ARM a 32 bit trunc e rint sono funzioni lente).
 * Rende 0 se il numero è fuori da quell'intervallo: allora si passa dalla strada generale. */
static inline int x86_intero_svelto(x86_fl v, int32_t *esito)
{
    if (!(v > -2147483000.0 && v < 2147483000.0)) return 0;
    int32_t t = (int32_t)v;                 /* verso lo zero */
    x86_fl r = v - (x86_fl)t;               /* esatto, con il segno di v */
    switch ((X.fcw >> 10) & 3) {
    case 0: if (r > 0.5 || (r == 0.5 && (t & 1))) t++; else if (r < -0.5 || (r == -0.5 && (t & 1))) t--; break;
    case 1: if (r < 0) t--; break;
    case 2: if (r > 0) t++; break;
    default: break;
    }
    *esito = t;
    return 1;
}
#endif
static inline uint16_t x86_fist16(x86_fl v)
{
#ifndef X86_X87_VERO
    int32_t t;
    if (x86_intero_svelto(v, &t)) return (t >= -32768 && t <= 32767) ? (uint16_t)(int16_t)t : 0x8000;
#endif
    x86_fl r = x86_arrotonda(v);
    return (r >= -32768.0 && r <= 32767.0) ? (uint16_t)(int16_t)r : 0x8000;
}
static inline uint32_t x86_fist32(x86_fl v)
{
#ifndef X86_X87_VERO
    int32_t t;
    if (x86_intero_svelto(v, &t)) return (uint32_t)t;
#endif
    x86_fl r = x86_arrotonda(v);
    return (r >= -2147483648.0 && r <= 2147483647.0) ? (uint32_t)(int32_t)r : 0x80000000u;
}
static inline uint64_t x86_fist64(x86_fl v)
{
    x86_fl r = x86_arrotonda(v);
    return (r >= -9223372036854775808.0 && r < 9223372036854775808.0)
        ? (uint64_t)(int64_t)r : 0x8000000000000000ull;
}

/* Numeri a 80 bit in memoria (fld/fstp tbyte). Dove x86_fl è l'x87 basta copiarli; altrove si
 * converte il formato esteso (segno, 15 bit di esponente, 64 di mantissa con l'uno esplicito). */
#if !defined(X86_FL_DOUBLE) && (defined(__i386__) || defined(__x86_64__))
static inline x86_fl x86_ld80(uint32_t a) { x86_fl v = 0; memcpy(&v, (void *)X86_MEM(a), 10); return v; }
static inline void x86_st80(uint32_t a, x86_fl v) { memcpy((void *)X86_MEM(a), &v, 10); }
#else
static inline x86_fl x86_ld80(uint32_t a)
{
    uint64_t m; uint16_t se;
    memcpy(&m, (void *)X86_MEM(a), 8); memcpy(&se, (void *)X86_MEM(a + 8), 2);
    int e = se & 0x7fff;
    x86_fl v;
    if (e == 0x7fff) v = (m << 1) ? (x86_fl)NAN : (x86_fl)INFINITY;
    else v = X86_LM(ldexp)((x86_fl)m, (e ? e : 1) - 16383 - 63);
    return (se & 0x8000) ? -v : v;
}
static inline void x86_st80(uint32_t a, x86_fl v)
{
    uint64_t m = 0; uint16_t se = signbit(v) ? 0x8000 : 0;
    if (isnan(v)) { se |= 0x7fff; m = 0xc000000000000000ull; }
    else if (isinf(v)) { se |= 0x7fff; m = 0x8000000000000000ull; }
    else if (v != 0) {
        int e;
        x86_fl f = X86_LM(frexp)(X86_LM(fabs)(v), &e);     /* v = f * 2^e, 0.5 <= f < 1 */
        int be = e - 1 + 16383;
        if (be <= 0) { m = (uint64_t)X86_LM(ldexp)(f, 63 + be); be = 0; }
        else m = (uint64_t)X86_LM(ldexp)(f, 64);
        se |= (uint16_t)be;
    }
    memcpy((void *)X86_MEM(a), &m, 8); memcpy((void *)X86_MEM(a + 8), &se, 2);
}
#endif

/* Ambiente x87 in memoria (formato a 32 bit: 28 byte, più 80 di registri per fnsave e frstor).
 * La parola delle etichette non è tenuta: si scrive "tutti i registri validi", e in lettura si
 * ignora. Basta al runtime C, che salva l'ambiente, cambia la parola di controllo o chiama una
 * funzione, e lo rimette. */
static inline void x86_fnstenv(uint32_t a)
{
    memset((void *)X86_MEM(a), 0, 28);
    M16(a) = X.fcw; M16(a + 4) = x86_fnstsw();
    x86_fldcw(X.fcw | 0x003f);               /* dopo fnstenv tutte le eccezioni sono mascherate */
}
static inline void x86_fldenv(uint32_t a)
{
    x86_fldcw(M16(a));
    X.fsw = M16(a + 4) & 0x473f;
    X.ftop = (M16(a + 4) >> 11) & 7;
}
static inline void x86_fnsave(uint32_t a)
{
    memset((void *)X86_MEM(a), 0, 28);
    M16(a) = X.fcw; M16(a + 4) = x86_fnstsw();
    for (int i = 0; i < 8; i++) x86_st80(a + 28 + 10 * (uint32_t)i, ST(i));
    x86_finit();                             /* fnsave lascia l'x87 come appena acceso */
}
static inline void x86_frstor(uint32_t a)
{
    x86_fldenv(a);
    for (int i = 0; i < 8; i++) ST(i) = x86_ld80(a + 28 + 10 * (uint32_t)i);
}

/* Funzioni trascendenti: su x86 si usa l'istruzione originale, altrove la libreria matematica
 * (gli ultimi bit possono cambiare: conta per replay e registrazioni).
 * Con X86_COME_QEMU si imita invece l'emulatore usato da confronta_x86.py (Unicorn, derivato da
 * QEMU 5), che le calcola in double con la libreria matematica: serve solo ad avere un confronto
 * esatto fra originale emulato e traduzione, non va usato nel programma finale. */
#if defined(X86_COME_QEMU)
#define X86_FUORI(v) ((double)(v) > 9223372036854775808.0 || (double)(v) < -9223372036854775808.0)
static inline x86_fl x86_fsin(x86_fl v) { return sin((double)v); }
static inline x86_fl x86_fcos(x86_fl v) { return cos((double)v); }
static inline x86_fl x86_fpatan(x86_fl y, x86_fl x) { return atan2((double)y, (double)x); }
static inline x86_fl x86_fptan(x86_fl v) { return tan((double)v); }
static inline x86_fl x86_f2xm1(x86_fl v) { return pow(2.0, (double)v) - 1.0; }
#elif defined(__i386__) || defined(__x86_64__)
#define X86_FUORI(v) (X86_LM(fabs)(v) >= 9223372036854775808.0)
static inline x86_fl x86_fsin(x86_fl v) { __asm__("fsin" : "+t" (v)); return v; }
static inline x86_fl x86_fcos(x86_fl v) { __asm__("fcos" : "+t" (v)); return v; }
static inline x86_fl x86_fpatan(x86_fl y, x86_fl x) { __asm__("fpatan" : "+t" (x) : "u" (y) : "st(1)"); return x; }
static inline x86_fl x86_fyl2x(x86_fl y, x86_fl x) { __asm__("fyl2x" : "+t" (x) : "u" (y) : "st(1)"); return x; }
static inline x86_fl x86_fptan(x86_fl v) { x86_fl uno; __asm__("fptan" : "=t" (uno), "=u" (v) : "0" (v)); (void)uno; return v; }
static inline x86_fl x86_f2xm1(x86_fl v) { __asm__("f2xm1" : "+t" (v)); return v; }
#else
#define X86_FUORI(v) (X86_LM(fabs)(v) >= 9223372036854775808.0)
static inline x86_fl x86_fsin(x86_fl v) { return X86_LM(sin)(v); }
static inline x86_fl x86_fcos(x86_fl v) { return X86_LM(cos)(v); }
static inline x86_fl x86_fpatan(x86_fl y, x86_fl x) { return X86_LM(atan2)(y, x); }
static inline x86_fl x86_fyl2x(x86_fl y, x86_fl x) { return y * X86_LM(log2)(x); }
static inline x86_fl x86_fptan(x86_fl v) { return X86_LM(tan)(v); }
static inline x86_fl x86_f2xm1(x86_fl v) { return X86_LM(exp2)(v) - 1.0; }
#endif

/* Le istruzioni intere, che lavorano sullo stack x87. Fuori dall'intervallo ammesso (2^63) seno,
 * coseno e tangente lasciano il valore com'è e alzano C2. */
static inline void x86_s_fsin(x86_fl *v)            /* le x86_s_...: sul valore dato, per lo stack x87 statico */
{
    if (X86_FUORI(*v)) { X.fsw |= X86_C2; return; }
    X.fsw &= ~X86_C2; *v = x86_fsin(*v);
}
static inline void x86_s_fcos(x86_fl *v)
{
    if (X86_FUORI(*v)) { X.fsw |= X86_C2; return; }
    X.fsw &= ~X86_C2; *v = x86_fcos(*v);
}
static inline void x86_op_fsin(void) { x86_s_fsin(&ST(0)); }
static inline void x86_op_fcos(void) { x86_s_fcos(&ST(0)); }
static inline void x86_op_fsincos(void)
{
    if (X86_FUORI(ST(0))) { X.fsw |= X86_C2; return; }
    x86_fl t = ST(0);
    X.fsw &= ~X86_C2; ST(0) = x86_fsin(t); x86_fpush(x86_fcos(t));
}
static inline void x86_op_fptan(void)
{
    if (X86_FUORI(ST(0))) { X.fsw |= X86_C2; return; }
    X.fsw &= ~X86_C2; ST(0) = x86_fptan(ST(0)); x86_fpush(1.0);
}
static inline void x86_op_fyl2x(void)
{
#if defined(X86_COME_QEMU)
    double x = (double)ST(0);
    if (x > 0.0) { x = log(x) / log(2.0); x *= (double)ST(1); ST(1) = x; x86_fpop(); }
    else { X.fsw &= ~0x4700; X.fsw |= X86_C2; }
#else
    ST(1) = x86_fyl2x(ST(1), ST(0)); x86_fpop();
#endif
}
static inline x86_fl x86_s_fscale(x86_fl v, x86_fl n)
{
#ifdef X86_X87_VERO
    __asm__ volatile ("fscale" : "+t" (v) : "u" (n));
    return v;
#else
    if (__builtin_isnan(n)) return n;
    if (n > 100000.0) n = 100000.0;
    if (n < -100000.0) n = -100000.0;
    return X86_LM(scalbn)(v, (int)n);
#endif
}
static inline void x86_op_fscale(void) { ST(0) = x86_s_fscale(ST(0), ST(1)); }

/* fsqrt */
static inline x86_fl x86_fsqrt(x86_fl v)
{
#ifdef X86_X87_VERO
    __asm__ volatile ("fsqrt" : "+t" (v));
    return v;
#else
    return X86_LM(sqrt)(v);
#endif
}

/* fprem: resto con quoziente troncato; i tre bit bassi del quoziente vanno in C0, C3, C1. */
static inline x86_fl x86_fprem(x86_fl a, x86_fl b, int vicino)
{
#ifdef X86_X87_VERO
    /* l'istruzione vera, ripetuta finché il resto è completo (C2 = 0): resto e bit del quoziente esatti */
    uint16_t sw;
    if (vicino) __asm__ volatile ("1:\n\tfprem1\n\tfnstsw %%ax\n\ttestb $4, %%ah\n\tjnz 1b" : "+t" (a), "=a" (sw) : "u" (b) : "cc");
    else __asm__ volatile ("1:\n\tfprem\n\tfnstsw %%ax\n\ttestb $4, %%ah\n\tjnz 1b" : "+t" (a), "=a" (sw) : "u" (b) : "cc");
    X.fsw &= ~(X86_C0 | X86_C1 | X86_C2 | X86_C3);
    X.fsw |= sw & (X86_C0 | X86_C1 | X86_C3);
    return a;
#else
    x86_fl r = vicino ? X86_LM(remainder)(a, b) : X86_LM(fmod)(a, b);
    x86_fl q = (a - r) / b;
    long long qi = (long long)X86_LM(fabs)(q);
    X.fsw &= ~(X86_C0 | X86_C1 | X86_C2 | X86_C3);
    if (qi & 4) X.fsw |= X86_C0;
    if (qi & 2) X.fsw |= X86_C3;
    if (qi & 1) X.fsw |= X86_C1;
    return r;
#endif
}

#endif
