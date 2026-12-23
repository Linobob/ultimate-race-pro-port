/* winfinto_os.h — le poche differenze fra Linux e Windows del Windows finto (le funzioni per
 * Windows stanno in winfinto_win32.c). Va incluso dopo le intestazioni di sistema.
 * (retro-tools, licenza MIT) */
#ifndef WINFINTO_OS_H
#define WINFINTO_OS_H
#include <stdint.h>
#include <stddef.h>

/* Da indirizzo del programma (32 bit) a indirizzo vero: di norma lo stesso, con -DX86_MEM_SPOSTATA
 * più x86_mem_base (vedi x86rt.h). */
#ifdef X86_MEM_SPOSTATA
#ifdef X86_MEM_BASE_SCRIVIBILE
extern uintptr_t x86_mem_base;
#else
extern const uintptr_t x86_mem_base;
#endif
#define OS_BASE x86_mem_base
#else
#define OS_BASE ((uintptr_t)0)
#endif
#define OS_H(a) ((void *)(OS_BASE + (uint64_t)(a)))

#if defined(_WIN32) || defined(__EMSCRIPTEN__)
/* Su Windows in winfinto_win32.c, nel browser in winfinto_web.c */
void *os_riserva(uint32_t ind, uint32_t dim);                        /* memoria all'indirizzo esatto, o NULL */
void  os_libera(void *p);
void *os_mappa_copia(int fd, uint64_t posizione, uint32_t n, uint32_t ind, int prenotata);
const uint8_t *os_mappa_lettura(const char *percorso, size_t *n);
void  os_guardiano(void (*f)(const char *cosa, uintptr_t indirizzo));
void  os_sveglia(int secondi, void (*f)(void));
int   os_corrisponde(const char *modello, const char *nome);        /* 1 se corrisponde (* e ?) */
#endif

/* Librerie (modo libreria): apre (NULL e il motivo in errore se non va) e cerca un simbolo */
void *os_libreria_apri(const char *percorso, char *errore, size_t n);
void *os_libreria_simbolo(void *libreria, const char *nome);

#ifdef _WIN32
void *os_prenota(uint32_t ind, uint32_t dim);                        /* tiene da parte, senza memoria vera */
void *os_impegna(uint32_t ind, uint32_t dim);                        /* memoria vera dentro una prenotazione */
void  os_disimpegna(void *p, uint32_t dim);
void  os_prenota_libere(uint32_t ind, uint32_t dim, void (*f)(uint32_t ind, uint32_t dim));
void  os_avviso(const char *titolo, const char *testo);             /* finestra d'errore (testo in UTF-8) */
void  os_descrivi_memoria(uint32_t ind, uint32_t dim, char *testo, size_t n);  /* chi occupa la zona */
uint64_t os_trova_spazio(uint64_t dim);                             /* un posto libero di dim byte, o 0 */
int   os_zona_libera(uint32_t ind, uint32_t dim);                   /* 1 se da ind a ind+dim è tutto libero */
#endif

#ifdef __EMSCRIPTEN__
/* Nel browser: il programma deve restituire il controllo al browser di tanto in tanto. */
#define WEB_FINE_ZONE 0x24000000u    /* sotto: la memoria del programma tradotto; sopra: la nostra */
void  os_web_fotogramma(int tre_d);  /* immagine finita (3D o no): aspetta il prossimo fotogramma del browser */
void  os_web_respira(void);          /* chiamata spesso mentre il programma aspetta (orologio, messaggi) */
extern int os_web_senza_cedere;      /* > 0: niente sospensioni (chiamate dalla pagina con il programma fermo) */
void  os_web_dormi(uint32_t ms);     /* Sleep: aspetta lasciando lavorare il browser */
void  os_web_file(const char *radice, const char *resto);   /* un file sta per essere cercato: Module.webFile */
#define WIN_RESPIRA() os_web_respira()
#else
#define WIN_RESPIRA() ((void)0)
#endif

#ifdef _WIN32
#include <io.h>
#include <direct.h>
#include <fcntl.h>
#define mkdir(p, m) _mkdir(p)
#ifndef O_BINARY
#define O_BINARY _O_BINARY
#endif
#include <time.h>
#include <string.h>
#include <strings.h>
static inline struct tm *os_localtime_r(const time_t *t, struct tm *r) { return localtime_s(r, t) ? NULL : r; }
static inline struct tm *os_gmtime_r(const time_t *t, struct tm *r) { return gmtime_s(r, t) ? NULL : r; }
#define localtime_r os_localtime_r
#define gmtime_r os_gmtime_r
static inline char *os_strcasestr(const char *s, const char *t)
{
    size_t n = strlen(t);
    for (; *s; s++) if (!strncasecmp(s, t, n)) return (char *)s;
    return n ? NULL : (char *)s;
}
#define strcasestr os_strcasestr
#else
#ifndef O_BINARY
#define O_BINARY 0
#endif
#endif
#endif
