// Open C S60v3 tidak punya fseeko/ftello: teruskan ke fseek/ftell (file < 2 GB)
#include <stdio.h>
#include <sys/types.h>
extern "C" int fseeko(FILE* f, off_t pos, int whence) { return fseek(f, (long)pos, whence); }
extern "C" off_t ftello(FILE* f) { return (off_t)ftell(f); }
