// Stub unwinder untuk core PCSX-ReARMed (statis).
// libsupc++.a (eh_personality.o) ikut ter-link karena core punya objek C++, tetapi simbol
// _Unwind_* tidak tersedia di import library Symbian pada link GCCE. Core dikompilasi tanpa
// penggunaan exception secara nyata, jadi fungsi ini tidak pernah dipanggil saat runtime.
extern "C" {

typedef unsigned int unwind_ptr_t;
struct NpsxUnwindContext;
struct NpsxUnwindException;

unwind_ptr_t _Unwind_GetDataRelBase(NpsxUnwindContext*)  { return 0; }
unwind_ptr_t _Unwind_GetTextRelBase(NpsxUnwindContext*)  { return 0; }
unwind_ptr_t _Unwind_GetRegionStart(NpsxUnwindContext*)  { return 0; }
void*        _Unwind_GetLanguageSpecificData(NpsxUnwindContext*) { return 0; }
int          __gnu_unwind_frame(NpsxUnwindException*, NpsxUnwindContext*) { return 9; } // _URC_FAILURE

}

// Open C S60v3 tidak punya fseeko/ftello: teruskan ke fseek/ftell (file < 2 GB)
#include <stdio.h>
#include <sys/types.h>
extern "C" int fseeko(FILE* f, off_t pos, int whence) { return fseek(f, (long)pos, whence); }
extern "C" off_t ftello(FILE* f) { return (off_t)ftell(f); }
