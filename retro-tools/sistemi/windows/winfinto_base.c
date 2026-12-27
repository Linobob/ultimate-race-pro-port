/* winfinto_base.c — le funzioni di Windows che servono a quasi ogni programma per partire:
 * memoria, riga di comando, ambiente, pagine di codice, tempo, file. Niente finestre, grafica,
 * suono o registro di sistema: quelli dipendono dal gioco e restano al progetto.
 * Tutte deboli (WIN_BASE): un progetto può sostituirne una scrivendo la sua con WIN(...).
 * (retro-tools, licenza MIT)
 */
#define _GNU_SOURCE
#include <math.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#if !defined(_WIN32)
#include <fnmatch.h>
#endif
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "winfinto.h"

#define VERO 1
#define FALSO 0
#define NON_VALIDA 0xffffffffu

/* --- processo, versione, riga di comando ---------------------------------------------------- */
WIN_BASE(KERNEL32, GetVersion)        { return 0xc0000a04u; }           /* Windows 98 (4.10) */
WIN_BASE(KERNEL32, GetVersionExA)
{
    uint32_t p = a[0];
    M32(p + 4) = 4; M32(p + 8) = 10; M32(p + 12) = 0x040a07ceu; M32(p + 16) = 1;   /* 4.10.1998, Windows 9x */
    M8(p + 20) = 0;
    return VERO;
}
WIN_BASE(KERNEL32, GetCommandLineA)
{
    static uint32_t riga;
    if (!riga) {
        char t[1600];
        snprintf(t, sizeof t, "\"%s\\%s\"%s%s", win_cartella_virtuale, win_nome_programma,
                 win_opz.argomenti && win_opz.argomenti[0] ? " " : "", win_opz.argomenti ? win_opz.argomenti : "");
        riga = G(win_copia_stringa(t));
    }
    return riga;
}
WIN_BASE(KERNEL32, GetModuleFileNameA)
{
    char t[600];
    snprintf(t, sizeof t, "%s\\%s", win_cartella_virtuale, win_nome_programma);
    if (!a[2]) return 0;
    snprintf(S(a[1]), a[2], "%s", t);
    return (uint32_t)strlen(S(a[1]));
}
WIN_BASE(KERNEL32, GetModuleHandleA)
{
    if (!a[0]) return win_base;
    const char *b = strrchr(S(a[0]), '\\');
    return !strcasecmp(b ? b + 1 : S(a[0]), win_nome_programma) ? win_base : 0;
}
WIN_BASE(KERNEL32, GetStartupInfoA)   { memset(P(a[0]), 0, 68); M32(a[0]) = 68; return 0; }
WIN_BASE(KERNEL32, GetEnvironmentStrings)
{
    static uint32_t amb;
    if (!amb) amb = G(win_alloca(16, 1));          /* ambiente vuoto: due zeri */
    return amb;
}
WIN_BASE(KERNEL32, GetEnvironmentStringsW)    { return 0; }       /* così il programma usa la versione A */
WIN_BASE(KERNEL32, FreeEnvironmentStringsA)   { return VERO; }
WIN_BASE(KERNEL32, FreeEnvironmentStringsW)   { return VERO; }
WIN_BASE(KERNEL32, SetEnvironmentVariableA)   { return VERO; }
WIN_BASE(KERNEL32, GetCurrentProcess)         { return 0xffffffffu; }
WIN_BASE(KERNEL32, GetCurrentThread)          { return 0xfffffffeu; }
WIN_BASE(KERNEL32, GetCurrentProcessId)       { return 0x1000; }
WIN_BASE(KERNEL32, GetLastError)              { return win_leggi_ultimo_errore(); }
WIN_BASE(KERNEL32, SetUnhandledExceptionFilter) { return 0; }
WIN_BASE(KERNEL32, SetHandleCount)            { return a[0]; }
WIN_BASE(KERNEL32, GetSystemDefaultLangID)    { return 0x0410; }  /* italiano */
WIN_BASE(KERNEL32, ExitProcess)
{
    win_log("Il programma chiede di uscire (ExitProcess) con codice %u", a[0]);
    win_fine((int)a[0]);
}
WIN_BASE(KERNEL32, TerminateProcess)
{
    win_log("Il programma si chiude da solo (TerminateProcess) con codice %u", a[1]);
    win_fine((int)a[1]);
}
WIN_BASE(KERNEL32, OutputDebugStringA)        { win_log("messaggio di debug: %s", S(a[0])); return 0; }
WIN_BASE(KERNEL32, IsBadReadPtr)              { return !win_mappato(a[0], a[1] ? a[1] : 1); }
WIN_BASE(KERNEL32, IsBadWritePtr)             { return !win_mappato(a[0], a[1] ? a[1] : 1); }
WIN_BASE(KERNEL32, IsBadCodePtr)              { return !(a[0] >= win_base && a[0] < win_base + win_dim_immagine); }
WIN_BASE(KERNEL32, GetProfileStringA)
{
    /* sezione, voce, valore predefinito, dove metterlo, spazio: WIN.INI è vuoto, vale il predefinito */
    if (!a[4]) return 0;
    snprintf(S(a[3]), a[4], "%s", a[2] ? S(a[2]) : "");
    return (uint32_t)strlen(S(a[3]));
}
WIN_BASE(KERNEL32, lstrcpyA)                  { strcpy(S(a[0]), S(a[1])); return a[0]; }

/* Sezioni critiche: un thread solo, non c'è niente da proteggere. */
WIN_BASE(KERNEL32, InitializeCriticalSection) { memset(P(a[0]), 0, 24); return 0; }
WIN_BASE(KERNEL32, DeleteCriticalSection)     { return 0; }
WIN_BASE(KERNEL32, EnterCriticalSection)      { return 0; }
WIN_BASE(KERNEL32, LeaveCriticalSection)      { return 0; }

/* --- librerie caricate a richiesta ---------------------------------------------------------- */
WIN_BASE(KERNEL32, LoadLibraryA)
{
    /* Una libreria "c'è" se il progetto ne ha registrato almeno una funzione con win_registra(). */
    if (!win_libreria_presente(S(a[0]))) { win_ultimo_errore(1157); return 0; }   /* ERROR_DLL_NOT_FOUND, come Windows 9x */
    return G(win_copia_stringa(S(a[0])));           /* la maniglia è il nome */
}
WIN_BASE(KERNEL32, FreeLibrary)               { return VERO; }
WIN_BASE(KERNEL32, GetProcAddress)
{
    const char *dll = a[0] == win_base ? win_nome_programma : win_stringa(a[0]);
    if (a[1] < 0x10000 || !dll) return 0;
    uint32_t r = win_cerca(dll, S(a[1]));
    if (!r) win_ultimo_errore(127);
    return r;
}

/* --- memoria -------------------------------------------------------------------------------- */
#define AZZERA 0x08                                  /* HEAP_ZERO_MEMORY */
WIN_BASE(KERNEL32, HeapCreate)    { return win_nuova_maniglia(WIN_M_HEAP, -1, NULL); }
WIN_BASE(KERNEL32, HeapDestroy)   { win_chiudi_maniglia(a[0]); return VERO; }
WIN_BASE(KERNEL32, HeapAlloc)     { return G(win_alloca(a[2], a[1] & AZZERA)); }
WIN_BASE(KERNEL32, HeapFree)      { win_libera(P(a[2])); return VERO; }
WIN_BASE(KERNEL32, HeapReAlloc)   { return G(win_rialloca(P(a[2]), a[3], a[1] & AZZERA)); }
WIN_BASE(KERNEL32, HeapSize)      { return win_dimensione(P(a[2])); }
WIN_BASE(KERNEL32, VirtualAlloc)
{
    if (a[0]) return win_mappato(a[0], a[1]) ? (a[0] & ~0xfffu) : 0;    /* conferma di pagine già riservate */
    return G(win_pagine(a[1]));
}
WIN_BASE(KERNEL32, VirtualFree)   { return VERO; }
WIN_BASE(KERNEL32, GlobalAlloc)   { return G(win_alloca(a[1], a[0] & 0x40)); }
WIN_BASE(KERNEL32, GlobalFree)    { win_libera(P(a[0])); return 0; }
WIN_BASE(KERNEL32, GlobalLock)    { return a[0]; }
WIN_BASE(KERNEL32, GlobalUnlock)  { return VERO; }
WIN_BASE(KERNEL32, LocalAlloc)    { return G(win_alloca(a[1], a[0] & 0x40)); }
WIN_BASE(KERNEL32, LocalFree)     { win_libera(P(a[0])); return 0; }
WIN_BASE(KERNEL32, GlobalMemoryStatus)
{
    uint32_t p = a[0];
    M32(p) = 32; M32(p + 4) = 20;                    /* 20% di memoria usata */
    M32(p + 8) = 64u << 20; M32(p + 12) = 48u << 20; /* 64 MB di RAM, 48 liberi */
    M32(p + 16) = 256u << 20; M32(p + 20) = 200u << 20;
    M32(p + 24) = 0x7ffe0000u; M32(p + 28) = 0x7f000000u;
    return 0;
}

/* --- pagine di codice e testi --------------------------------------------------------------- */
WIN_BASE(KERNEL32, GetACP)        { return 1252; }
WIN_BASE(KERNEL32, GetOEMCP)      { return 850; }
WIN_BASE(KERNEL32, GetCPInfo)
{
    memset(P(a[1]), 0, 20);
    M32(a[1]) = 1; M8(a[1] + 4) = '?';
    return VERO;
}
static uint16_t tipo_carattere(unsigned c)
{
    uint16_t t = 0;
    if (c > 255) return 0;
    if (isupper(c)) t |= 0x001;
    if (islower(c)) t |= 0x002;
    if (isdigit(c)) t |= 0x004;
    if (isspace(c)) t |= 0x008;
    if (ispunct(c)) t |= 0x010;
    if (iscntrl(c)) t |= 0x020;
    if (c == ' ' || c == '\t') t |= 0x040;
    if (isxdigit(c)) t |= 0x080;
    if (isalpha(c)) t |= 0x100;
    return t;
}
WIN_BASE(KERNEL32, GetStringTypeA)
{
    int n = (int)a[3] < 0 ? (int)strlen(S(a[2])) + 1 : (int)a[3];
    for (int k = 0; k < n; k++) M16(a[4] + 2 * k) = a[1] == 1 ? tipo_carattere(M8(a[2] + k)) : 0;
    return VERO;
}
WIN_BASE(KERNEL32, GetStringTypeW)
{
    int n = (int)a[2];
    if (n < 0) for (n = 0; M16(a[1] + 2 * n); n++) ;
    for (int k = 0; k < n; k++) M16(a[3] + 2 * k) = a[0] == 1 ? tipo_carattere(M16(a[1] + 2 * k)) : 0;
    return VERO;
}
WIN_BASE(KERNEL32, MultiByteToWideChar)
{
    int n = (int)a[3] < 0 ? (int)strlen(S(a[2])) + 1 : (int)a[3];
    if (!a[5]) return (uint32_t)n;
    if ((int)a[5] < n) n = (int)a[5];
    for (int k = 0; k < n; k++) M16(a[4] + 2 * k) = M8(a[2] + k);
    return (uint32_t)n;
}
WIN_BASE(KERNEL32, WideCharToMultiByte)
{
    int n = (int)a[3];
    if (n < 0) { for (n = 0; M16(a[2] + 2 * n); n++) ; n++; }
    if (!a[5]) return (uint32_t)n;
    if ((int)a[5] < n) n = (int)a[5];
    for (int k = 0; k < n; k++) { uint16_t c = M16(a[2] + 2 * k); M8(a[4] + k) = c < 256 ? (uint8_t)c : '?'; }
    return (uint32_t)n;
}
#define LCMAP_MINUSCOLE 0x100
#define LCMAP_MAIUSCOLE 0x200
WIN_BASE(KERNEL32, LCMapStringA)
{
    int n = (int)a[3] < 0 ? (int)strlen(S(a[2])) + 1 : (int)a[3];
    if (!a[5]) return (uint32_t)n;
    if ((int)a[5] < n) return 0;
    for (int k = 0; k < n; k++) {
        int c = M8(a[2] + k);
        M8(a[4] + k) = (uint8_t)(a[1] & LCMAP_MAIUSCOLE ? toupper(c) : a[1] & LCMAP_MINUSCOLE ? tolower(c) : c);
    }
    return (uint32_t)n;
}
WIN_BASE(KERNEL32, LCMapStringW)
{
    int n = (int)a[3];
    if (n < 0) { for (n = 0; M16(a[2] + 2 * n); n++) ; n++; }
    if (!a[5]) return (uint32_t)n;
    if ((int)a[5] < n) return 0;
    for (int k = 0; k < n; k++) {
        int c = M16(a[2] + 2 * k);
        if (c < 128) c = a[1] & LCMAP_MAIUSCOLE ? toupper(c) : a[1] & LCMAP_MINUSCOLE ? tolower(c) : c;
        M16(a[4] + 2 * k) = (uint16_t)c;
    }
    return (uint32_t)n;
}
WIN_BASE(KERNEL32, CompareStringA)
{
    int n1 = (int)a[3] < 0 ? (int)strlen(S(a[2])) : (int)a[3], n2 = (int)a[5] < 0 ? (int)strlen(S(a[4])) : (int)a[5];
    int n = n1 < n2 ? n1 : n2;
    int r = a[1] & 1 ? strncasecmp(S(a[2]), S(a[4]), (size_t)n) : strncmp(S(a[2]), S(a[4]), (size_t)n);
    if (!r) r = n1 - n2;
    return r < 0 ? 1 : r > 0 ? 3 : 2;
}
WIN_BASE(USER32, CharToOemA)      { if (a[0] != a[1]) strcpy(S(a[1]), S(a[0])); return VERO; }

/* --- tempo ---------------------------------------------------------------------------------- */
static uint64_t microsecondi(void)
{
    static uint64_t inizio;
    uint64_t t = win_orologio_us();
    if (!inizio) inizio = t;
    return t - inizio + 60000000u;
}
WIN_BASE(KERNEL32, GetTickCount)  { WIN_RESPIRA(); return (uint32_t)(microsecondi() / 1000); }
WIN_BASE(KERNEL32, QueryPerformanceFrequency) { M64(a[0]) = 1193182; return VERO; }   /* il timer dei PC */
WIN_BASE(KERNEL32, QueryPerformanceCounter)
{
    WIN_RESPIRA();
    uint64_t us = microsecondi();        /* secondi e resto a parte: il prodotto intero non sta in 64 bit */
    M64(a[0]) = us / 1000000u * 1193182u + us % 1000000u * 1193182u / 1000000u;
    return VERO;
}
WIN_BASE(KERNEL32, Sleep)
{
#ifdef __EMSCRIPTEN__
    os_web_dormi(a[0]);
    return 0;
#endif
    struct timespec t = { a[0] / 1000, (long)(a[0] % 1000) * 1000000L };
    nanosleep(&t, NULL);
    return 0;
}
static void ora_di_sistema(uint32_t p, int locale)
{
    const char *finto = getenv("WINFINTO_OROLOGIO");        /* orologio finto: sempre la stessa data */
    time_t ora = finto && !strcmp(finto, "finto") ? 883612800 + (time_t)(win_orologio_us() / 1000000u) : time(NULL);
    struct tm t;
    if (locale) localtime_r(&ora, &t); else gmtime_r(&ora, &t);
    M16(p) = (uint16_t)(t.tm_year + 1900); M16(p + 2) = (uint16_t)(t.tm_mon + 1);
    M16(p + 4) = (uint16_t)t.tm_wday; M16(p + 6) = (uint16_t)t.tm_mday;
    M16(p + 8) = (uint16_t)t.tm_hour; M16(p + 10) = (uint16_t)t.tm_min;
    M16(p + 12) = (uint16_t)t.tm_sec; M16(p + 14) = 0;
}
WIN_BASE(KERNEL32, GetLocalTime)  { ora_di_sistema(a[0], 1); return 0; }
WIN_BASE(KERNEL32, GetSystemTime) { ora_di_sistema(a[0], 0); return 0; }
WIN_BASE(KERNEL32, GetTimeZoneInformation) { memset(P(a[0]), 0, 172); return 0; }
#define DA_1601_A_1970 11644473600ull
static void scrivi_filetime(uint32_t p, time_t t) { M64(p) = ((uint64_t)t + DA_1601_A_1970) * 10000000ull; }
WIN_BASE(KERNEL32, FileTimeToLocalFileTime) { M64(a[1]) = M64(a[0]); return VERO; }
WIN_BASE(KERNEL32, FileTimeToSystemTime)
{
    time_t ora = (time_t)(M64(a[0]) / 10000000ull - DA_1601_A_1970);
    struct tm t;
    uint32_t p = a[1];
    gmtime_r(&ora, &t);
    M16(p) = (uint16_t)(t.tm_year + 1900); M16(p + 2) = (uint16_t)(t.tm_mon + 1);
    M16(p + 4) = (uint16_t)t.tm_wday; M16(p + 6) = (uint16_t)t.tm_mday;
    M16(p + 8) = (uint16_t)t.tm_hour; M16(p + 10) = (uint16_t)t.tm_min;
    M16(p + 12) = (uint16_t)t.tm_sec; M16(p + 14) = 0;
    return VERO;
}

/* --- file ----------------------------------------------------------------------------------- */
WIN_BASE(KERNEL32, GetStdHandle)  { return 0; }      /* programma a finestre: niente console */
WIN_BASE(KERNEL32, SetStdHandle)  { return VERO; }
WIN_BASE(KERNEL32, GetFileType)   { return win_maniglia_di(a[0], WIN_M_FILE) ? 1 : 0; }
WIN_BASE(KERNEL32, GetCurrentDirectoryA)
{
    snprintf(S(a[1]), a[0], "%s", win_cartella_virtuale);
    return (uint32_t)strlen(win_cartella_virtuale);
}
WIN_BASE(KERNEL32, SetCurrentDirectoryA)
{
    char ass[600], vero[1200];
    struct stat st;
    win_percorso_assoluto(S(a[0]), ass, sizeof ass);
    if (win_percorso(ass, vero, sizeof vero, 0) || stat(vero, &st) || !S_ISDIR(st.st_mode)) { win_ultimo_errore(3); return FALSO; }
    snprintf(win_cartella_virtuale, sizeof win_cartella_virtuale, "%s", ass);
    return VERO;
}
/* Unità: quelle collegate con win_monta(); le unità CD si dichiarano con win_monta_cd(). */
WIN_BASE(KERNEL32, GetLogicalDriveStringsA)
{
    char t[128]; uint32_t n = 0;
    for (char l = 'A'; l <= 'Z'; l++)
        if (win_tipo_unita(l)) { t[n++] = l; t[n++] = ':'; t[n++] = '\\'; t[n++] = 0; }
    t[n] = 0;
    if (a[0] > n) memcpy(P(a[1]), t, n + 1);
    return a[0] > n ? n : n + 1;
}
WIN_BASE(KERNEL32, GetDriveTypeA)
{
    const char *p = a[0] ? S(a[0]) : win_cartella_virtuale;
    int t = p[0] && p[1] == ':' ? win_tipo_unita(p[0]) : 0;
    return t ? (uint32_t)t : 1;                      /* 1 = l'unità non esiste */
}
WIN_BASE(KERNEL32, GetVolumeInformationA)
{
    /* radice, nome del volume, spazio, numero di serie, lunghezza dei nomi, opzioni, tipo, spazio */
    const char *p = a[0] ? S(a[0]) : win_cartella_virtuale;
    const char *nome = p[0] && p[1] == ':' ? win_nome_volume(p[0]) : NULL;
    if (!nome) { win_ultimo_errore(21); return FALSO; }          /* unità non pronta */
    if (a[1] && a[2]) snprintf(S(a[1]), a[2], "%s", nome);
    if (a[3]) M32(a[3]) = 0x12345678;
    if (a[4]) M32(a[4]) = 255;
    if (a[5]) M32(a[5]) = 0;
    if (a[6] && a[7]) snprintf(S(a[6]), a[7], "%s", win_tipo_unita(p[0]) == 5 ? "CDFS" : "FAT");
    return VERO;
}
WIN_BASE(KERNEL32, GetWindowsDirectoryA) { snprintf(S(a[0]), a[1], "C:\\WINDOWS"); return 10; }
WIN_BASE(KERNEL32, GetSystemDirectoryA)  { snprintf(S(a[0]), a[1], "C:\\WINDOWS\\SYSTEM"); return 17; }
WIN_BASE(KERNEL32, GetTempPathA)         { snprintf(S(a[1]), a[0], "C:\\WINDOWS\\TEMP\\"); return 16; }

WIN_BASE(KERNEL32, CreateFileA)
{
    /* nome, accesso, condivisione, sicurezza, cosa fare se esiste, attributi, modello */
    char vero[1200];
    int scrive = (a[1] & 0x40000000u) != 0, modo;
    uint32_t come = a[4];
    switch (come) {
    case 1: modo = O_CREAT | O_EXCL; break;          /* CREATE_NEW */
    case 2: modo = O_CREAT | O_TRUNC; break;         /* CREATE_ALWAYS */
    case 4: modo = O_CREAT; break;                   /* OPEN_ALWAYS */
    case 5: modo = O_TRUNC; break;                   /* TRUNCATE_EXISTING */
    default: modo = 0; break;                        /* OPEN_EXISTING */
    }
    int crea = scrive || (modo & (O_CREAT | O_TRUNC));
    if (win_percorso(S(a[0]), vero, sizeof vero, crea)) {
        win_log("file %s: %s", S(a[0]), crea ? "scrittura non permessa (manca --scritture)" : "percorso non collegato a una cartella");
        win_ultimo_errore(crea ? 5 : 3);
        return NON_VALIDA;
    }
    int fd = open(vero, modo | O_BINARY | (scrive ? O_RDWR : O_RDONLY), 0666);
    if (fd < 0) { win_ultimo_errore(errno == ENOENT ? 2 : 5); return NON_VALIDA; }
    struct stat st;
    if (!fstat(fd, &st) && S_ISDIR(st.st_mode)) { close(fd); win_ultimo_errore(5); return NON_VALIDA; }
    win_ultimo_errore(0);
    return win_nuova_maniglia(WIN_M_FILE, fd, NULL);
}
WIN_BASE(KERNEL32, ReadFile)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_FILE);
    if (a[3]) M32(a[3]) = 0;
    if (!m) { win_ultimo_errore(6); return FALSO; }
    ssize_t n = read(m->fd, P(a[1]), a[2]);
    if (n < 0) { win_ultimo_errore(5); return FALSO; }
    if (a[3]) M32(a[3]) = (uint32_t)n;
    return VERO;
}
WIN_BASE(KERNEL32, WriteFile)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_FILE);
    if (a[3]) M32(a[3]) = 0;
    if (!m) { win_ultimo_errore(6); return FALSO; }
    ssize_t n = write(m->fd, P(a[1]), a[2]);
    if (n < 0) { win_ultimo_errore(5); return FALSO; }
    if (a[3]) M32(a[3]) = (uint32_t)n;
    return VERO;
}
WIN_BASE(KERNEL32, SetFilePointer)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_FILE);
    if (!m) { win_ultimo_errore(6); return NON_VALIDA; }
    int64_t d = (int32_t)a[1];
    if (a[2]) d = (int64_t)(((uint64_t)M32(a[2]) << 32) | a[1]);
    off_t r = lseek(m->fd, (off_t)d, a[3] == 0 ? SEEK_SET : a[3] == 1 ? SEEK_CUR : SEEK_END);
    if (r < 0) { win_ultimo_errore(131); return NON_VALIDA; }
    if (a[2]) M32(a[2]) = (uint32_t)((uint64_t)r >> 32);
    win_ultimo_errore(0);
    return (uint32_t)r;
}
WIN_BASE(KERNEL32, SetEndOfFile)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_FILE);
    return m && !ftruncate(m->fd, lseek(m->fd, 0, SEEK_CUR));
}
WIN_BASE(KERNEL32, FlushFileBuffers) { return VERO; }
WIN_BASE(KERNEL32, CloseHandle)
{
    win_maniglia *m = win_maniglia_di(a[0], 0);
    if (!m) return VERO;                            /* maniglie finte di thread, eventi... */
    if ((m->tipo == WIN_M_FILE || m->tipo == WIN_M_MAPPA) && m->fd >= 0) close(m->fd);
    win_chiudi_maniglia(a[0]);
    return VERO;
}
WIN_BASE(KERNEL32, DeleteFileA)
{
    char vero[1200];
    if (win_percorso(S(a[0]), vero, sizeof vero, 1) || unlink(vero)) { win_ultimo_errore(2); return FALSO; }
    return VERO;
}
WIN_BASE(KERNEL32, CreateDirectoryA)
{
    char vero[1200];
    if (win_percorso(S(a[0]), vero, sizeof vero, 1)) { win_ultimo_errore(5); return FALSO; }
    if (mkdir(vero, 0777)) { win_ultimo_errore(errno == EEXIST ? 183 : 3); return FALSO; }
    return VERO;
}
WIN_BASE(KERNEL32, CreateFileMappingA)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_FILE);
    if (!m) { win_ultimo_errore(6); return 0; }
    return win_nuova_maniglia(WIN_M_MAPPA, dup(m->fd), NULL);
}
WIN_BASE(KERNEL32, MapViewOfFile)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_MAPPA);
    struct stat st;
    if (!m || fstat(m->fd, &st)) { win_ultimo_errore(6); return 0; }
    uint64_t pos = ((uint64_t)a[2] << 32) | a[3];
    uint32_t n = a[4] ? a[4] : (uint32_t)((uint64_t)st.st_size - pos);
    return G(win_mappa_file(m->fd, pos, n, (a[1] & 2) != 0));
}
WIN_BASE(KERNEL32, UnmapViewOfFile) { win_smappa(P(a[0])); return VERO; }

/* Ricerca di file: FindFirstFileA / FindNextFileA / FindClose. */
typedef struct { char cartella[1200]; char modello[300]; DIR *d; } ricerca;

static int prossimo(ricerca *r, uint32_t p)
{
    for (;;) {
        const char *cartella = r->cartella;
        if (!r->d) return 0;
        struct dirent *e = readdir(r->d);
        if (!e) { closedir(r->d); r->d = NULL; return 0; }
#ifdef _WIN32
        if (!os_corrisponde(r->modello, e->d_name)) continue;
#else
        if (fnmatch(r->modello, e->d_name, FNM_CASEFOLD)) continue;
#endif
        char percorso[1600];
        struct stat st;
        snprintf(percorso, sizeof percorso, "%s/%s", cartella, e->d_name);
        if (stat(percorso, &st)) continue;
        memset(P(p), 0, 320);
        M32(p) = S_ISDIR(st.st_mode) ? 0x10 : 0x20;
        scrivi_filetime(p + 4, st.st_mtime); scrivi_filetime(p + 12, st.st_mtime); scrivi_filetime(p + 20, st.st_mtime);
        M32(p + 28) = (uint32_t)((uint64_t)st.st_size >> 32); M32(p + 32) = (uint32_t)st.st_size;
        snprintf(S(p + 44), 260, "%s", e->d_name);
        return 1;
    }
}
WIN_BASE(KERNEL32, FindFirstFileA)
{
    char ass[600], vero[1200];
    win_percorso_assoluto(S(a[0]), ass, sizeof ass);
    char *barra = strrchr(ass, '\\');
    if (!barra) { win_ultimo_errore(3); return NON_VALIDA; }
    ricerca *r = calloc(1, sizeof *r);
    snprintf(r->modello, sizeof r->modello, "%s", barra + 1);
    if (!strcmp(r->modello, "*.*")) strcpy(r->modello, "*");    /* per Windows *.* vuol dire tutto */
    barra[barra == ass + 2 ? 1 : 0] = 0;
    if (win_percorso(ass, vero, sizeof vero, 0)) { free(r); win_ultimo_errore(3); return NON_VALIDA; }
    snprintf(r->cartella, sizeof r->cartella, "%s", vero);
    r->d = opendir(vero);
    if (!prossimo(r, a[1])) { if (r->d) closedir(r->d); free(r); win_ultimo_errore(2); return NON_VALIDA; }
    return win_nuova_maniglia(WIN_M_RICERCA, -1, r);
}
WIN_BASE(KERNEL32, FindNextFileA)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_RICERCA);
    if (!m || !prossimo(m->dati, a[1])) { win_ultimo_errore(18); return FALSO; }
    return VERO;
}
WIN_BASE(KERNEL32, FindClose)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_RICERCA);
    if (m) { ricerca *r = m->dati; if (r->d) closedir(r->d); free(r); win_chiudi_maniglia(a[0]); }
    return VERO;
}

/* --- registro di sistema: un file di testo --------------------------------------------------- */
/* I valori stanno in memoria e, se c'è --scritture, nel file registro_windows.txt di quella
 * cartella, una riga per valore: CHIAVE\NOME <tab> tipo <tab> byte in esadecimale. Si può
 * modificare a mano. Tutte le chiavi "esistono" (aprirle riesce sempre); un valore mai scritto
 * non c'è (errore 2), così il programma usa i suoi predefiniti. */
typedef struct { char *nome; uint32_t tipo, n; uint8_t *dati; } valore_reg;
static valore_reg *valori_reg;
static int n_valori_reg, registro_letto;

static void percorso_registro(char *out, size_t n)
{
    if (win_opz.scritture) snprintf(out, n, "%s/registro_windows.txt", win_opz.scritture); else out[0] = 0;
}
static valore_reg *cerca_valore(const char *nome, int crea)
{
    for (int k = 0; k < n_valori_reg; k++)
        if (valori_reg[k].nome && !strcasecmp(valori_reg[k].nome, nome)) return &valori_reg[k];
    if (!crea) return NULL;
    valori_reg = realloc(valori_reg, sizeof *valori_reg * (size_t)(n_valori_reg + 1));
    valore_reg *v = &valori_reg[n_valori_reg++];
    v->nome = strdup(nome); v->tipo = 0; v->n = 0; v->dati = NULL;
    return v;
}
static void leggi_registro(void)
{
    char p[1200], riga[70000];
    if (registro_letto++) return;
    percorso_registro(p, sizeof p);
    FILE *f = p[0] ? fopen(p, "r") : NULL;
    if (!f) return;
    while (fgets(riga, sizeof riga, f)) {
        char *t1 = strchr(riga, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (!t2) continue;
        *t1 = 0;
        valore_reg *v = cerca_valore(riga, 1);
        v->tipo = (uint32_t)strtoul(t1 + 1, NULL, 10);
        size_t n = strcspn(t2 + 1, "\r\n") / 2;
        v->dati = realloc(v->dati, n + 1); v->n = (uint32_t)n;
        for (size_t k = 0; k < n; k++) { unsigned b = 0; sscanf(t2 + 1 + 2 * k, "%2x", &b); v->dati[k] = (uint8_t)b; }
    }
    fclose(f);
}
static void scrivi_registro(void)
{
    char p[1200];
    percorso_registro(p, sizeof p);
    FILE *f = p[0] ? fopen(p, "w") : NULL;
    if (!f) return;
    for (int k = 0; k < n_valori_reg; k++) {
        valore_reg *v = &valori_reg[k];
        if (!v->nome) continue;
        fprintf(f, "%s\t%u\t", v->nome, v->tipo);
        for (uint32_t i = 0; i < v->n; i++) fprintf(f, "%02x", v->dati[i]);
        fputc('\n', f);
    }
    fclose(f);
}
static const char *nome_chiave(uint32_t h)
{
    static const char *radici[] = { "HKCR", "HKCU", "HKLM", "HKU" };
    if (h >= 0x80000000u && h <= 0x80000003u) return radici[h - 0x80000000u];
    win_maniglia *m = win_maniglia_di(h, WIN_M_ALTRO);
    return m && m->dati ? (const char *)m->dati : NULL;
}
static uint32_t apri_chiave(uint32_t madre, uint32_t sotto, uint32_t dove)
{
    const char *base = nome_chiave(madre);
    char t[600];
    if (!base || !dove) return 6;
    if (sotto && S(sotto)[0]) snprintf(t, sizeof t, "%s\\%s", base, S(sotto)); else snprintf(t, sizeof t, "%s", base);
    M32(dove) = win_nuova_maniglia(WIN_M_ALTRO, -1, strdup(t));
    return 0;
}
WIN_BASE(ADVAPI32, RegOpenKeyExA)   { return apri_chiave(a[0], a[1], a[4]); }
WIN_BASE(ADVAPI32, RegOpenKeyA)     { return apri_chiave(a[0], a[1], a[2]); }
WIN_BASE(ADVAPI32, RegCreateKeyA)   { return apri_chiave(a[0], a[1], a[2]); }
WIN_BASE(ADVAPI32, RegCreateKeyExA) { if (a[8]) M32(a[8]) = 1; return apri_chiave(a[0], a[1], a[7]); }
WIN_BASE(ADVAPI32, RegCloseKey)
{
    win_maniglia *m = win_maniglia_di(a[0], WIN_M_ALTRO);
    if (m) { free(m->dati); win_chiudi_maniglia(a[0]); }
    return 0;
}
WIN_BASE(ADVAPI32, RegFlushKey)     { return 0; }
WIN_BASE(ADVAPI32, RegQueryValueExA)
{
    /* chiave, nome, 0, tipo, dove mettere i dati, quanti byte (entra lo spazio, esce la lunghezza) */
    const char *chiave = nome_chiave(a[0]);
    char t[700];
    if (!chiave) return 6;
    leggi_registro();
    snprintf(t, sizeof t, "%s\\%s", chiave, a[1] ? S(a[1]) : "");
    valore_reg *v = cerca_valore(t, 0);
    if (!v) return 2;                                 /* il valore non c'è */
    if (a[3]) M32(a[3]) = v->tipo;
    uint32_t spazio = a[5] ? M32(a[5]) : 0;
    if (a[5]) M32(a[5]) = v->n;
    if (!a[4]) return 0;
    if (spazio < v->n) return 234;                    /* serve più spazio */
    memcpy(P(a[4]), v->dati, v->n);
    return 0;
}
WIN_BASE(ADVAPI32, RegSetValueExA)
{
    /* chiave, nome, 0, tipo, dati, quanti byte */
    const char *chiave = nome_chiave(a[0]);
    char t[700];
    if (!chiave || a[5] > 65536) return 6;
    leggi_registro();
    snprintf(t, sizeof t, "%s\\%s", chiave, a[1] ? S(a[1]) : "");
    valore_reg *v = cerca_valore(t, 1);
    v->tipo = a[3]; v->n = a[5];
    v->dati = realloc(v->dati, a[5] + 1);
    memcpy(v->dati, P(a[4]), a[5]);
    scrivi_registro();
    return 0;
}
WIN_BASE(ADVAPI32, RegDeleteKeyA)
{
    /* chiave, sottochiave: via tutti i suoi valori */
    const char *chiave = nome_chiave(a[0]);
    char t[700];
    if (!chiave) return 6;
    leggi_registro();
    size_t n = (size_t)snprintf(t, sizeof t, "%s\\%s\\", chiave, a[1] ? S(a[1]) : "");
    for (int k = 0; k < n_valori_reg; k++)
        if (valori_reg[k].nome && !strncasecmp(valori_reg[k].nome, t, n)) { free(valori_reg[k].nome); valori_reg[k].nome = NULL; }
    scrivi_registro();
    return 0;
}

/* --- thread: uno solo ------------------------------------------------------------------------ */
WIN_BASE(KERNEL32, GetThreadPriority) { return 0; }
WIN_BASE(KERNEL32, SetThreadPriority) { return VERO; }
WIN_BASE(KERNEL32, GetPriorityClass)  { return 0x20; }
WIN_BASE(KERNEL32, SetPriorityClass)  { return VERO; }

/* --- musica da CD: in winfinto_cd.c ---------------------------------------------------------- */

/* --- joystick ------------------------------------------------------------------------------------ */
/* Lo stato lo riempie winfinto_sdl.c (pad e joystick veri, o il pad finto delle prove). Senza SDL
 * nessuno è collegato: risposte "riuscito" farebbero credere al programma di avere un joystick
 * fermo al centro. */
win_pad_stato win_pad[WIN_PAD_MAX];
int win_pad_zona_morta = 15, win_pad_acceleratore, win_pad_spento;
const char *win_pad_finto, *win_volante_finto;
char win_pad_a_parte[WIN_PAD_MAX][40];
win_manopola win_menu_ingressi[WIN_MENU_INGRESSI];

static int a_parte(const win_pad_stato *p)
{
    for (int k = 0; k < WIN_PAD_MAX; k++) if (p->id[0] && !strcmp(p->id, win_pad_a_parte[k])) return 1;
    return 0;
}

double win_pad_elemento(int e)
{
    if (e < 0 || e >= WIN_PAD_ELEMENTI) return 0;
    double v = 0;
    for (int k = 0; k < WIN_PAD_MAX; k++)
        if (win_pad[k].collegato && win_pad[k].elementi[e] > v && !a_parte(&win_pad[k])) v = win_pad[k].elementi[e];
    return v;
}
const char *win_pad_elemento_nome(int e)
{
    static const char *const nomi[WIN_PAD_ELEMENTI] = { "A", "B", "X", "Y", "LB", "RB", "Back", "Start",
        "Left Stick Button", "Right Stick Button", "D-Pad Up", "D-Pad Down", "D-Pad Left", "D-Pad Right", "LT", "RT",
        "Left Stick Left", "Left Stick Right", "Left Stick Up", "Left Stick Down",
        "Right Stick Left", "Right Stick Right", "Right Stick Up", "Right Stick Down" };
    return e >= 0 && e < WIN_PAD_ELEMENTI ? nomi[e] : "-";
}
int win_pad_elemento_analogico(int e) { return e >= 14 && e < WIN_PAD_ELEMENTI; }

/* --- ingressi di un joystick qualsiasi (winfinto.h, win_manopola) --------------------------------- */
#define TASTO_VERO(p, n) ((p)->tasti_veri[(n) / 32] >> ((n) % 32) & 1)
double win_manopola_valore(const win_manopola *i)
{
    double meglio = 0;
    for (int k = 0; k < WIN_PAD_MAX; k++) {
        const win_pad_stato *p = &win_pad[k];
        if (!p->collegato || strcmp(p->id, i->id)) continue;
        double v = 0;
        if (i->tipo == WIN_INGRESSO_ASSE) {
            double corsa = i->a - i->da;
            if (i->numero < 0 || i->numero >= p->n_assi_veri || !p->asse_mosso[i->numero] || fabs(corsa) < 0.02) continue;
            v = (p->assi_veri[i->numero] - i->da) / corsa;
        } else if (i->tipo == WIN_INGRESSO_TASTO) {
            if (i->numero >= 0 && i->numero < p->n_tasti_veri) v = TASTO_VERO(p, i->numero);
        } else if (i->tipo == WIN_INGRESSO_CROCE) v = p->croce_vera >> (i->numero & 3) & 1;
        if (v > meglio) meglio = v;
    }
    return meglio > 1 ? 1 : meglio;
}
void win_manopola_nome(const win_manopola *i, char *dove, size_t n)
{
    static const char *const croce[4] = { "Up", "Down", "Left", "Right" };
    if (i->tipo == WIN_INGRESSO_ASSE) snprintf(dove, n, "Axis %d", i->numero + 1);
    else if (i->tipo == WIN_INGRESSO_TASTO) snprintf(dove, n, "Button %d", i->numero + 1);
    else if (i->tipo == WIN_INGRESSO_CROCE) snprintf(dove, n, "Hat %s", croce[i->numero & 3]);
    else snprintf(dove, n, "-");
}
/* "asse 2 da 1.0000 a -1.0000 di 046d:c24f", "tasto 4 di ...", "croce 0 di ...", "niente"; i numeri senza virgola
 * decimale del sistema: migliaia intere, perché il programma può cambiare la lingua della libreria C */
void win_manopola_scrivi(const win_manopola *i, char *dove, size_t n)
{
    if (i->tipo == WIN_INGRESSO_ASSE)
        snprintf(dove, n, "asse %d da %d a %d di %s", i->numero, (int)lround(i->da * 10000), (int)lround(i->a * 10000), i->id);
    else if (i->tipo == WIN_INGRESSO_TASTO || i->tipo == WIN_INGRESSO_CROCE)
        snprintf(dove, n, "%s %d di %s", i->tipo == WIN_INGRESSO_TASTO ? "tasto" : "croce", i->numero, i->id);
    else snprintf(dove, n, "niente");
}
int win_manopola_leggi(const char *testo, win_manopola *i)
{
    win_manopola r = { 0 };
    int da, a;
    if (sscanf(testo, " asse %d da %d a %d di %39s", &r.numero, &da, &a, r.id) == 4) {
        r.tipo = WIN_INGRESSO_ASSE; r.da = da / 10000.0; r.a = a / 10000.0;
        if (r.numero < 0 || r.numero >= WIN_ASSI_VERI || da == a) return -1;
    } else if (sscanf(testo, " tasto %d di %39s", &r.numero, r.id) == 2) {
        r.tipo = WIN_INGRESSO_TASTO;
        if (r.numero < 0 || r.numero >= WIN_TASTI_VERI) return -1;
    } else if (sscanf(testo, " croce %d di %39s", &r.numero, r.id) == 2) {
        r.tipo = WIN_INGRESSO_CROCE;
        if (r.numero < 0 || r.numero > 3) return -1;
    } else if (strncmp(testo + strspn(testo, " "), "niente", 6)) return -1;
    *i = r;
    return 0;
}

static struct {
    char id[40];
    uint32_t tasti[WIN_TASTI_VERI / 32]; int croce;                 /* premuti dall'inizio: non contano finché non si lasciano */
    float inizio[WIN_ASSI_VERI], lontano[WIN_ASSI_VERI], ultimo[WIN_ASSI_VERI];
    uint32_t fermo_da[WIN_ASSI_VERI];
} cerca[WIN_PAD_MAX];
static void cerca_da_capo(int k)
{
    win_pad_stato *p = &win_pad[k];
    memcpy(cerca[k].id, p->id, sizeof cerca[k].id);
    memcpy(cerca[k].tasti, p->tasti_veri, sizeof cerca[k].tasti);
    cerca[k].croce = p->croce_vera;
    for (int a = 0; a < WIN_ASSI_VERI; a++) {
        cerca[k].inizio[a] = cerca[k].lontano[a] = cerca[k].ultimo[a] = p->assi_veri[a];
        cerca[k].fermo_da[a] = 0;
        p->asse_saltato[a] = 0;
    }
}
void win_manopola_cerca_inizio(void) { for (int k = 0; k < WIN_PAD_MAX; k++) cerca_da_capo(k); }
int win_manopola_cerca(int cosa, double corsa, uint32_t ora, win_manopola *trovato)
{
    double massima = 0;
    for (int k = 0; k < WIN_PAD_MAX; k++) {
        win_pad_stato *p = &win_pad[k];
        if (!p->collegato) continue;
        if (strcmp(p->id, cerca[k].id)) { cerca_da_capo(k); continue; }      /* collegato adesso */
        win_manopola t = { 0 };
        memcpy(t.id, p->id, sizeof t.id);
        for (int w = 0; w < WIN_TASTI_VERI / 32; w++) cerca[k].tasti[w] &= p->tasti_veri[w];
        cerca[k].croce &= p->croce_vera;
        if (cosa & WIN_CERCA_TASTI) {
            for (int b = 0; b < p->n_tasti_veri; b++)
                if (TASTO_VERO(p, b) && !(cerca[k].tasti[b / 32] >> (b % 32) & 1)) {
                    t.tipo = WIN_INGRESSO_TASTO; t.numero = b; *trovato = t;
                    return 1;
                }
            for (int c = 0; c < 4; c++)
                if ((p->croce_vera & ~cerca[k].croce) >> c & 1) { t.tipo = WIN_INGRESSO_CROCE; t.numero = c; *trovato = t; return 1; }
        }
        for (int a = 0; a < p->n_assi_veri && (cosa & WIN_CERCA_ASSI); a++) {
            float v = p->assi_veri[a];
            if (p->asse_saltato[a]) { p->asse_saltato[a] = 0; cerca[k].inizio[a] = cerca[k].lontano[a] = v; }
            if (fabsf(v - cerca[k].inizio[a]) > fabsf(cerca[k].lontano[a] - cerca[k].inizio[a])) cerca[k].lontano[a] = v;
            if (fabsf(v - cerca[k].ultimo[a]) > 0.01f) { cerca[k].ultimo[a] = v; cerca[k].fermo_da[a] = ora; }
            double fatta = fabsf(cerca[k].lontano[a] - cerca[k].inizio[a]);
            if (fatta < corsa || fatta <= massima || fabsf(v - cerca[k].lontano[a]) < 0.75 * fatta || ora - cerca[k].fermo_da[a] < 300) continue;
            massima = fatta;                    /* se se ne muovono più d'uno, quello che è andato più lontano */
            t.tipo = WIN_INGRESSO_ASSE; t.numero = a; t.da = v; t.a = cerca[k].lontano[a];
            *trovato = t;
        }
    }
    return massima > 0;
}

#define JOYERR_PARMS 165
#define JOYERR_UNPLUGGED 167

static win_pad_stato *pad(uint32_t numero, uint32_t *errore)
{
    win_eventi();                                     /* stato appena letto */
    if (numero >= WIN_PAD_MAX) { *errore = JOYERR_PARMS; return NULL; }
    if (!win_pad[numero].collegato) { *errore = JOYERR_UNPLUGGED; return NULL; }
    return &win_pad[numero];
}

WIN_BASE(WINMM, joyGetNumDevs)    { return WIN_PAD_MAX; }
WIN_BASE(WINMM, joyConfigChanged) { return 0; }

/* joyGetDevCapsA(numero, JOYCAPSA *, dimensione) */
WIN_BASE(WINMM, joyGetDevCapsA)
{
    uint32_t errore;
    win_pad_stato *p = pad(a[0], &errore);
    if (!p) return errore;
    if (a[2] < 404) return JOYERR_PARMS;
    uint8_t *c = P(a[1]);
    memset(c, 0, 404);
    M16(a[1]) = 1; M16(a[1] + 2) = 1;                                 /* fabbricante, prodotto */
    snprintf((char *)c + 4, 32, "%s", p->nome);
    for (int k = 0; k < 3; k++) M32(a[1] + 40 + k * 8) = 65535;       /* X, Y, Z: da 0 a 65535 */
    M32(a[1] + 60) = (uint32_t)p->n_pulsanti;
    M32(a[1] + 64) = 10; M32(a[1] + 68) = 1000;                       /* intervalli di lettura in ms */
    for (int k = 0; k < 3; k++) M32(a[1] + 76 + k * 8) = 65535;       /* R, U, V */
    uint32_t possiede = 0;
    if (p->n_assi > 2) possiede |= 1;                                 /* JOYCAPS_HASZ */
    if (p->n_assi > 3) possiede |= 2;                                 /* HASR */
    if (p->n_assi > 4) possiede |= 4;                                 /* HASU */
    if (p->n_assi > 5) possiede |= 8;                                 /* HASV */
    M32(a[1] + 96) = possiede | 0x10 | 0x20;                          /* HASPOV, POV4DIR */
    M32(a[1] + 100) = 6; M32(a[1] + 104) = (uint32_t)p->n_assi;
    M32(a[1] + 108) = 32;
    return 0;
}

/* joyGetPosEx(numero, JOYINFOEX *): dwSize dwFlags X Y Z R U V dwButtons dwButtonNumber dwPOV */
WIN_BASE(WINMM, joyGetPosEx)
{
    uint32_t errore;
    win_pad_stato *p = pad(a[0], &errore);
    if (!p) return errore;
    if (M32(a[1]) < 44) return JOYERR_PARMS;
    for (int k = 0; k < 6; k++) M32(a[1] + 8 + k * 4) = (uint32_t)p->assi[k];
    M32(a[1] + 32) = p->pulsanti;
    M32(a[1] + 36) = (uint32_t)__builtin_popcount(p->pulsanti);
    M32(a[1] + 40) = p->pov < 0 ? 65535u : (uint32_t)p->pov;          /* JOY_POVCENTERED */
    return 0;
}

/* joyGetPos(numero, JOYINFO *): X Y Z e i primi quattro pulsanti */
WIN_BASE(WINMM, joyGetPos)
{
    uint32_t errore;
    win_pad_stato *p = pad(a[0], &errore);
    if (!p) return errore;
    for (int k = 0; k < 3; k++) M32(a[1] + k * 4) = (uint32_t)p->assi[k];
    M32(a[1] + 12) = p->pulsanti & 15;
    return 0;
}

WIN_BASE(WINMM, joyGetThreshold)   { if (a[1]) M32(a[1]) = 0; return a[0] < WIN_PAD_MAX ? 0 : JOYERR_PARMS; }
WIN_BASE(WINMM, joySetThreshold)   { return a[0] < WIN_PAD_MAX ? 0 : JOYERR_PARMS; }
WIN_BASE(WINMM, joySetCapture)     { return 166; }                    /* JOYERR_NOCANDO: niente messaggi */
WIN_BASE(WINMM, joyReleaseCapture) { return 0; }
