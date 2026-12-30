/* Header yang di-force-include ke semua kompilasi C/C++.
   File assembler (.S) juga memakai CFLAGS, jadi bagian C harus dilewati di sana. */
#ifndef __SIZEOF_POINTER__
#define __SIZEOF_POINTER__ 4
#endif
#ifndef __ASSEMBLER__
#include <gcce/gcce.h>
/* GCC 3.4.3 tidak punya makro ini; tanpa ini core mengira CPU big-endian */
#ifndef __BYTE_ORDER__
#define __ORDER_LITTLE_ENDIAN__ 1234
#define __ORDER_BIG_ENDIAN__ 4321
#define __BYTE_ORDER__ 1234
#endif
#if __GNUC__ < 4
static __inline__ unsigned short __builtin_bswap16(unsigned short v)
{ return (unsigned short)((v >> 8) | (v << 8)); }
static __inline__ unsigned int __builtin_bswap32(unsigned int v)
{ return (v >> 24) | ((v >> 8) & 0xff00u) | ((v << 8) & 0xff0000u) | (v << 24); }
#endif
#endif
