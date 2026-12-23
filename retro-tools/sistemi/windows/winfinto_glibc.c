/* winfinto_glibc.c — far partire su sistemi più vecchi un eseguibile compilato su uno nuovo.
 *
 * Un programma Linux chiede almeno la glibc del sistema dove è stato compilato se usa funzioni nate
 * (o cambiate) lì. Compilando con glibc 2.38 o più nuova succede senza volerlo: sscanf e strtol
 * diventano __isoc23_sscanf e __isoc23_strtol, fmod prende una versione nuova, e SDL2 trova strlcpy.
 * Qui quelle poche funzioni si danno noi, appoggiate alle versioni di sempre: l'eseguibile scende
 * alla glibc 2.34 (Ubuntu 22.04, Mint 21, Debian 12, Steam Deck). Si collega da solo in
 * "winfinto.py costruisci --sdl-statica" su Linux x86-64; appimage.py controlla e dice la glibc che serve.
 * Differenza con le __isoc23_: i numeri binari "0b101" non si leggono, come in ogni C prima del C23.
 * (retro-tools, licenza MIT)
 */
#if defined(__linux__) && defined(__x86_64__)
#include <stdarg.h>
#include <stddef.h>
#include <wchar.h>

#define NASCOSTA __attribute__((visibility("hidden")))
#define VECCHIA(nostra, vera) __asm__(".symver " #nostra "," #vera "@GLIBC_2.2.5")

extern int v_vsscanf(const char *, const char *, va_list);
extern int v_vfscanf(void *, const char *, va_list);
extern long v_strtol(const char *, char **, int);
extern unsigned long v_strtoul(const char *, char **, int);
extern long long v_strtoll(const char *, char **, int);
extern unsigned long long v_strtoull(const char *, char **, int);
extern double v_fmod(double, double);
extern float v_fmodf(float, float);
__asm__(".symver v_vsscanf,__isoc99_vsscanf@GLIBC_2.7");
__asm__(".symver v_vfscanf,__isoc99_vfscanf@GLIBC_2.7");
VECCHIA(v_strtol, strtol);
VECCHIA(v_strtoul, strtoul);
VECCHIA(v_strtoll, strtoll);
VECCHIA(v_strtoull, strtoull);
VECCHIA(v_fmod, fmod);
VECCHIA(v_fmodf, fmodf);

NASCOSTA int __isoc23_vsscanf(const char *s, const char *f, va_list a) { return v_vsscanf(s, f, a); }
NASCOSTA int __isoc23_sscanf(const char *s, const char *f, ...)
{
    va_list a; va_start(a, f); int r = v_vsscanf(s, f, a); va_end(a); return r;
}
NASCOSTA int __isoc23_fscanf(void *s, const char *f, ...)
{
    va_list a; va_start(a, f); int r = v_vfscanf(s, f, a); va_end(a); return r;
}
NASCOSTA long __isoc23_strtol(const char *s, char **e, int b) { return v_strtol(s, e, b); }
NASCOSTA unsigned long __isoc23_strtoul(const char *s, char **e, int b) { return v_strtoul(s, e, b); }
NASCOSTA long long __isoc23_strtoll(const char *s, char **e, int b) { return v_strtoll(s, e, b); }
NASCOSTA unsigned long long __isoc23_strtoull(const char *s, char **e, int b) { return v_strtoull(s, e, b); }
NASCOSTA double fmod(double x, double y) { return v_fmod(x, y); }
NASCOSTA float fmodf(float x, float y) { return v_fmodf(x, y); }

NASCOSTA size_t strlcpy(char *d, const char *s, size_t n)
{
    size_t l = 0;
    while (s[l]) { if (l + 1 < n) d[l] = s[l]; l++; }
    if (n) d[l < n ? l : n - 1] = 0;
    return l;
}
NASCOSTA size_t strlcat(char *d, const char *s, size_t n)
{
    size_t l = 0;
    while (l < n && d[l]) l++;
    return l + strlcpy(d + l, s, n - l);
}
NASCOSTA size_t wcslcpy(wchar_t *d, const wchar_t *s, size_t n)
{
    size_t l = 0;
    while (s[l]) { if (l + 1 < n) d[l] = s[l]; l++; }
    if (n) d[l < n ? l : n - 1] = 0;
    return l;
}
NASCOSTA size_t wcslcat(wchar_t *d, const wchar_t *s, size_t n)
{
    size_t l = 0;
    while (l < n && d[l]) l++;
    return l + wcslcpy(d + l, s, n - l);
}
#endif
