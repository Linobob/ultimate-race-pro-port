/* winfinto_win32.c — quello che su Windows sostituisce le parti di Linux del Windows finto
 * (compilato solo per Windows, con mingw-w64: winfinto.py costruisci --windows).
 *
 * Il programma tradotto vive agli indirizzi originali, sotto i 4 GB: un processo Windows a 64 bit
 * ha il suo eseguibile, le DLL e i blocchi di memoria sopra i 4 GB (ASLR ad alta entropia), quindi
 * quelle zone si possono riservare con VirtualAlloc all'indirizzo esatto. Qui anche: errori gravi
 * (al posto dei segnali), la sveglia di --secondi, i file letti "mappati", i nomi con * e ?.
 * (retro-tools, licenza MIT)
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "winfinto_os.h"

void *os_riserva(uint32_t ind, uint32_t dim)
{
    void *p = VirtualAlloc(OS_H(ind), dim, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (p != OS_H(ind)) {
        if (p) VirtualFree(p, 0, MEM_RELEASE);
        return NULL;
    }
    return p;
}

void os_libera(void *p) { VirtualFree(p, 0, MEM_RELEASE); }

/* Prenota (senza memoria vera) e poi impegna dentro la prenotazione. */
void *os_prenota(uint32_t ind, uint32_t dim)
{
    void *p = VirtualAlloc(OS_H(ind), dim, MEM_RESERVE, PAGE_NOACCESS);
    if (p != OS_H(ind)) {
        if (p) VirtualFree(p, 0, MEM_RELEASE);
        return NULL;
    }
    return p;
}

void *os_impegna(uint32_t ind, uint32_t dim)
{
    return VirtualAlloc(OS_H(ind), dim, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
}

void os_disimpegna(void *p, uint32_t dim) { VirtualFree(p, dim, MEM_DECOMMIT); }

/* Un posto libero di dim byte, allineato a 4 GB, per la memoria spostata: si prende e si lascia
 * subito (le zone si prenotano poi una per una, e Windows non le vuole dentro un'altra prenotazione). */
uint64_t os_trova_spazio(uint64_t dim)
{
    for (uint64_t a = 0x200000000ull; a < 0x7f0000000000ull; a += 0x100000000ull) {
        void *p = VirtualAlloc((void *)(uintptr_t)a, (SIZE_T)dim, MEM_RESERVE, PAGE_NOACCESS);
        if (!p) continue;
        VirtualFree(p, 0, MEM_RELEASE);
        if (p == (void *)(uintptr_t)a) return a;
    }
    return 0;
}

int os_zona_libera(uint32_t ind, uint32_t dim)
{
    uint64_t a = ind, fine = (uint64_t)ind + dim;
    while (a < fine) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery(OS_H(a), &m, sizeof m) || m.State != MEM_FREE) return 0;
        a = (uint64_t)(uintptr_t)m.BaseAddress + m.RegionSize - OS_BASE;
    }
    return 1;
}

/* Prenota i pezzi liberi fra ind e ind+dim (a blocchi di 64 KB), uno per uno, e li dice a f. */
void os_prenota_libere(uint32_t ind, uint32_t dim, void (*f)(uint32_t ind, uint32_t dim))
{
    uint64_t a = ind, fine = (uint64_t)ind + dim;
    while (a < fine) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery(OS_H(a), &m, sizeof m)) break;
        uint64_t b = (uint64_t)(uintptr_t)m.BaseAddress + m.RegionSize - OS_BASE;
        if (b > fine) b = fine;
        if (m.State == MEM_FREE) {
            uint64_t i = (a + 0xffff) & ~0xffffull, e = b & ~0xffffull;
            if (e > i && os_prenota((uint32_t)i, (uint32_t)(e - i))) f((uint32_t)i, (uint32_t)(e - i));
        }
        a = b;
    }
}

/* Una copia privata di una parte del file, all'indirizzo voluto: memoria nuova riempita leggendo. */
void *os_mappa_copia(int fd, uint64_t posizione, uint32_t n, uint32_t ind, int prenotata)
{
    void *p = prenotata ? os_impegna(ind, n) : os_riserva(ind, n);
    if (!p) return NULL;
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    OVERLAPPED o;
    memset(&o, 0, sizeof o);
    o.Offset = (DWORD)posizione;
    o.OffsetHigh = (DWORD)(posizione >> 32);
    DWORD letti = 0;
    if (!ReadFile(h, p, n, &letti, &o) && GetLastError() != ERROR_HANDLE_EOF) {
        if (prenotata) os_disimpegna(p, n); else os_libera(p);
        return NULL;
    }
    return p;
}

/* Un file intero in sola lettura, dove capita (per la musica). */
const uint8_t *os_mappa_lettura(const char *percorso, size_t *n)
{
    HANDLE f = CreateFileA(percorso, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER dim;
    if (!GetFileSizeEx(f, &dim) || dim.QuadPart <= 0) { CloseHandle(f); return NULL; }
    HANDLE m = CreateFileMappingA(f, NULL, PAGE_READONLY, 0, 0, NULL);
    CloseHandle(f);
    if (!m) return NULL;
    void *p = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(m);
    if (!p) return NULL;
    *n = (size_t)dim.QuadPart;
    return p;
}

/* --- errori gravi e sveglia ------------------------------------------------------------------ */
static void (*chi_avvisare)(const char *cosa, uintptr_t indirizzo);

static LONG WINAPI eccezione(EXCEPTION_POINTERS *e)
{
    static volatile LONG dentro;
    if (InterlockedIncrement(&dentro) > 1) ExitProcess(4);
    DWORD c = e->ExceptionRecord->ExceptionCode;
    uintptr_t ind = (uintptr_t)e->ExceptionRecord->ExceptionAddress;
    const char *cosa = "eccezione";
    if (c == EXCEPTION_ACCESS_VIOLATION || c == EXCEPTION_IN_PAGE_ERROR) {
        cosa = "accesso a memoria non valida";
        if (e->ExceptionRecord->NumberParameters >= 2) ind = (uintptr_t)e->ExceptionRecord->ExceptionInformation[1];
    } else if (c == EXCEPTION_INT_DIVIDE_BY_ZERO || c == EXCEPTION_INT_OVERFLOW || c == EXCEPTION_FLT_DIVIDE_BY_ZERO)
        cosa = "errore aritmetico";
    else if (c == EXCEPTION_ILLEGAL_INSTRUCTION) cosa = "istruzione non valida";
    else if (c == EXCEPTION_STACK_OVERFLOW) cosa = "pila esaurita";
    if (chi_avvisare) chi_avvisare(cosa, ind);
    return EXCEPTION_EXECUTE_HANDLER;
}

void os_guardiano(void (*f)(const char *cosa, uintptr_t indirizzo))
{
    chi_avvisare = f;
    SetUnhandledExceptionFilter(eccezione);
    ULONG riserva = 64 * 1024;
    SetThreadStackGuarantee(&riserva);           /* spazio per il messaggio anche a pila finita */
}

static int sveglia_secondi;
static void (*sveglia_f)(void);
static unsigned __stdcall sveglia(void *u)
{
    (void)u;
    Sleep((DWORD)sveglia_secondi * 1000);
    sveglia_f();
    return 0;
}

void os_sveglia(int secondi, void (*f)(void))
{
    sveglia_secondi = secondi; sveglia_f = f;
    _beginthreadex(NULL, 0, sveglia, NULL, 0, NULL);
}

/* --- chi occupa una zona di memoria: per capire perché la zona del programma non si prenota ---- */
void os_descrivi_memoria(uint32_t ind, uint32_t dim, char *testo, size_t n)
{
    typedef DWORD (WINAPI *nome_mappato_t)(HANDLE, LPVOID, LPWSTR, DWORD);
    nome_mappato_t nome_mappato = (nome_mappato_t)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32GetMappedFileNameW");
    uint64_t a = ind, fine = (uint64_t)ind + dim;
    int righe = 0;
    char locale;
    size_t k = 0;
    testo[0] = 0;
    while (a < fine && k + 200 < n) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery(OS_H(a), &m, sizeof m)) break;
        uint64_t b = (uint64_t)(uintptr_t)m.BaseAddress + m.RegionSize - OS_BASE;
        if (m.State != MEM_FREE) {
            if (righe++ == 8) { k += snprintf(testo + k, n - k, "\n  ..."); break; }
            wchar_t w[MAX_PATH] = L"";
            char nome[MAX_PATH * 3] = "";
            uint64_t ab = (uint64_t)(uintptr_t)m.AllocationBase;
            if (m.Type == MEM_IMAGE) GetModuleFileNameW((HMODULE)m.AllocationBase, w, MAX_PATH);
            else if (m.Type == MEM_MAPPED && nome_mappato) nome_mappato(GetCurrentProcess(), m.BaseAddress, w, MAX_PATH);
            w[MAX_PATH - 1] = 0;
            if (w[0]) WideCharToMultiByte(CP_UTF8, 0, w, -1, nome, sizeof nome, NULL, NULL);
            const char *cosa = m.Type == MEM_IMAGE ? "programma o libreria" : m.Type == MEM_MAPPED ? "file mappato" : "memoria privata";
            if ((uintptr_t)&locale >= (uintptr_t)m.BaseAddress && (uintptr_t)&locale - OS_BASE < b) cosa = "pila del programma";
            else if (m.AllocationBase && m.AllocationBase == (void *)GetProcessHeap()) cosa = "memoria dinamica di Windows (heap)";
            k += snprintf(testo + k, n - k, "\n  0x%llx-0x%llx %s, %s (blocco da 0x%llx)%s%s",
                          (unsigned long long)((uintptr_t)m.BaseAddress - OS_BASE), (unsigned long long)b, cosa,
                          m.State == MEM_COMMIT ? "in uso" : "riservata", (unsigned long long)ab, nome[0] ? ": " : "", nome);
        }
        a = b;
    }
}

/* --- finestra d'errore: un programma senza console non ha dove scrivere i suoi errori ---------- */
void os_avviso(const char *titolo, const char *testo)
{
    wchar_t t[256], m[4096];
    if (!MultiByteToWideChar(CP_UTF8, 0, titolo, -1, t, 256)) t[0] = 0;
    if (!MultiByteToWideChar(CP_UTF8, 0, testo, -1, m, 4096)) wcscpy(m, L"(messaggio non leggibile)");
    t[255] = m[4095] = 0;
    MessageBoxW(NULL, m, t, MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
}

/* --- librerie (modo libreria) ----------------------------------------------------------------- */
void *os_libreria_apri(const char *percorso, char *errore, size_t n)
{
    wchar_t p[1024];
    if (!MultiByteToWideChar(CP_UTF8, 0, percorso, -1, p, 1024)) { snprintf(errore, n, "percorso non valido"); return NULL; }
    for (wchar_t *c = p; *c; c++) if (*c == L'/') *c = L'\\';
    HMODULE l = LoadLibraryExW(p, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!l) snprintf(errore, n, "errore di Windows %lu", (unsigned long)GetLastError());
    return (void *)l;
}
void *os_libreria_simbolo(void *l, const char *nome) { return (void *)GetProcAddress((HMODULE)l, nome); }

int os_percorso_programma(char *out, size_t n)
{
    wchar_t p[1024];
    DWORD k = GetModuleFileNameW(NULL, p, 1024);
    if (!k || k >= 1024) return -1;
    return WideCharToMultiByte(CP_UTF8, 0, p, -1, out, (int)n, NULL, NULL) ? 0 : -1;
}

/* Avvia un programma senza finestra della console e ne dà l'uscita (anche gli errori) da leggere. */
static HANDLE processo_comando;
FILE *os_comando(const char *const *argv)
{
    wchar_t riga[8192];
    size_t l = 0;
    for (int i = 0; argv[i]; i++) {
        wchar_t a[2048];
        if (!MultiByteToWideChar(CP_UTF8, 0, argv[i], -1, a, 2048)) return NULL;
        if (i == 0) for (wchar_t *c = a; *c; c++) if (*c == L'/') *c = L'\\';
        if (l + 4 >= 8192) return NULL;
        if (i) riga[l++] = L' ';
        riga[l++] = L'"';
        int rovesce = 0;
        for (wchar_t *c = a; *c; c++) {          /* regole di CommandLineToArgvW */
            if (l + 2 * rovesce + 4 >= 8192) return NULL;
            if (*c == L'\\') { rovesce++; riga[l++] = *c; continue; }
            if (*c == L'"') { for (int k = 0; k < rovesce + 1; k++) riga[l++] = L'\\'; }
            rovesce = 0;
            riga[l++] = *c;
        }
        for (int k = 0; k < rovesce; k++) riga[l++] = L'\\';
        riga[l++] = L'"';
    }
    riga[l] = 0;
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE leggi, scrivi;
    if (!CreatePipe(&leggi, &scrivi, &sa, 0)) return NULL;
    SetHandleInformation(leggi, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = scrivi;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi;
    BOOL ok = CreateProcessW(NULL, riga, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(scrivi);
    if (!ok) { CloseHandle(leggi); return NULL; }
    CloseHandle(pi.hThread);
    processo_comando = pi.hProcess;
    int fd = _open_osfhandle((intptr_t)leggi, _O_RDONLY | _O_TEXT);
    return fd < 0 ? NULL : _fdopen(fd, "r");
}

int os_comando_fine(FILE *f)
{
    fclose(f);
    if (!processo_comando) return -1;
    DWORD r = (DWORD)-1;
    WaitForSingleObject(processo_comando, INFINITE);
    GetExitCodeProcess(processo_comando, &r);
    CloseHandle(processo_comando);
    processo_comando = NULL;
    return (int)r;
}

/* --- confronto con * e ? senza badare alle maiuscole (come FindFirstFile) ---------------------- */
int os_corrisponde(const char *m, const char *s)
{
    if (!*m) return !*s;
    if (*m == '*') {
        while (m[1] == '*') m++;
        if (!m[1]) return 1;
        for (; *s; s++) if (os_corrisponde(m + 1, s)) return 1;
        return os_corrisponde(m + 1, s);
    }
    if (!*s) return 0;
    if (*m == '?' || tolower((unsigned char)*m) == tolower((unsigned char)*s)) return os_corrisponde(m + 1, s + 1);
    return 0;
}

/* --- ingresso: con -mwindows il CRT chiama WinMain; noi andiamo al main di winfinto.c ---------- */
int main(int argc, char **argv);
int WINAPI WinMain(HINSTANCE i, HINSTANCE p, LPSTR riga, int mostra)
{
    (void)i; (void)p; (void)riga; (void)mostra;
    _fmode = _O_BINARY;
    return main(__argc, __argv);
}

#endif
