// Open C S60v3 tidak punya fseeko/ftello: teruskan ke fseek/ftell (file < 2 GB)
#include <stdio.h>
#include <sys/types.h>
extern "C" int fseeko(FILE* f, off_t pos, int whence) { return fseek(f, (long)pos, whence); }
extern "C" off_t ftello(FILE* f) { return (off_t)ftell(f); }

// N95 (FP1): fungsi memori & string dibuat sendiri agar TIDAK diimpor dari DLL sistem.
// Simbol di sini menang atas import library saat link.
typedef __SIZE_TYPE__ nsize;
typedef unsigned char u8;

static void* n_copy(void* d, const void* s, nsize n)
    {
    u8* p = (u8*)d; const u8* q = (const u8*)s;
    if ((((unsigned long)p | (unsigned long)q) & 3) == 0)
        for (; n >= 4; n -= 4, p += 4, q += 4) *(unsigned*)p = *(const unsigned*)q;
    while (n--) *p++ = *q++;
    return d;
    }
static void* n_set(void* d, int c, nsize n)
    {
    u8* p = (u8*)d;
    unsigned v = (u8)c; v |= v << 8; v |= v << 16;
    while (n && ((unsigned long)p & 3)) { *p++ = (u8)c; n--; }
    for (; n >= 4; n -= 4, p += 4) *(unsigned*)p = v;
    while (n--) *p++ = (u8)c;
    return d;
    }
static void* n_move(void* d, const void* s, nsize n)
    {
    u8* p = (u8*)d; const u8* q = (const u8*)s;
    if (p <= q || p >= q + n) return n_copy(d, s, n);
    while (n--) p[n] = q[n];
    return d;
    }

extern "C" {
void* memcpy(void* d, const void* s, nsize n) { return n_copy(d, s, n); }
void* memmove(void* d, const void* s, nsize n) { return n_move(d, s, n); }
void* memset(void* d, int c, nsize n) { return n_set(d, c, n); }
int memcmp(const void* a, const void* b, nsize n)
    {
    const u8* p = (const u8*)a; const u8* q = (const u8*)b;
    for (; n; n--, p++, q++) if (*p != *q) return *p - *q;
    return 0;
    }
nsize strlen(const char* s) { const char* p = s; while (*p) p++; return p - s; }
char* strcpy(char* d, const char* s) { char* p = d; while ((*p++ = *s++) != 0) {} return d; }
char* strncpy(char* d, const char* s, nsize n)
    {
    nsize i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
    }
int strcmp(const char* a, const char* b)
    {
    while (*a && *a == *b) { a++; b++; }
    return (u8)*a - (u8)*b;
    }
int strncmp(const char* a, const char* b, nsize n)
    {
    for (; n; n--, a++, b++)
        {
        if (*a != *b) return (u8)*a - (u8)*b;
        if (!*a) break;
        }
    return 0;
    }

// bentuk ARM EABI (urutan argumen memset berbeda)
void __aeabi_memcpy(void* d, const void* s, nsize n) { n_copy(d, s, n); }
void __aeabi_memcpy4(void* d, const void* s, nsize n) { n_copy(d, s, n); }
void __aeabi_memcpy8(void* d, const void* s, nsize n) { n_copy(d, s, n); }
void __aeabi_memmove(void* d, const void* s, nsize n) { n_move(d, s, n); }
void __aeabi_memmove4(void* d, const void* s, nsize n) { n_move(d, s, n); }
void __aeabi_memmove8(void* d, const void* s, nsize n) { n_move(d, s, n); }
void __aeabi_memset(void* d, nsize n, int c) { n_set(d, c, n); }
void __aeabi_memset4(void* d, nsize n, int c) { n_set(d, c, n); }
void __aeabi_memset8(void* d, nsize n, int c) { n_set(d, c, n); }
void __aeabi_memclr(void* d, nsize n) { n_set(d, 0, n); }
void __aeabi_memclr4(void* d, nsize n) { n_set(d, 0, n); }
void __aeabi_memclr8(void* d, nsize n) { n_set(d, 0, n); }
}
