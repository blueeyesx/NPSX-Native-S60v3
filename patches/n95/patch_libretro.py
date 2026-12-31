#!/usr/bin/env python3
"""N95 (FP1): hindari opendir saat mencari BIOS, lewati pendaftaran opsi core
(frontend NPSX tidak memakainya), dan catat langkah ke npsx.log. Idempotent."""
import sys
from pathlib import Path

p = Path(sys.argv[1]) / "frontend" / "libretro.c"
s = p.read_bytes().decode("latin-1")
if "NPSX_N95" in s:
    sys.exit(0)
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")

def rep(old, new):
    global s
    if s.count(old) != 1:
        raise SystemExit("libretro.c: pola harus ada tepat sekali:\n" + old)
    s = s.replace(old, new)

def T(msg):
    return 'npsx_trace("core: %s");\n' % msg

# 1) pakai cabang "cek nama BIOS umum" (tanpa opendir/readdir)
rep("static void bios_list_scan(const char *dirpath)\n{\n#if defined(VITA)\n",
    "static void bios_list_scan(const char *dirpath)\n{\n#if defined(VITA) || defined(__SYMBIAN32__)\n")
# 2) opsi core tidak dipakai
rep("static void register_core_options(void)\n{\n   bool option_categories = false;\n",
    "static void register_core_options(void)\n{\n   bool option_categories = false;\n"
    "#ifdef __SYMBIAN32__\n   return;   /* NPSX_N95 */\n#endif\n")
# 3) jejak
rep("static bool bios_list_update(const char *dir);\n",
    "extern void npsx_trace(const char *msg);\nstatic bool bios_list_update(const char *dir);\n")
rep("   environ_cb = cb;\n\n", "   environ_cb = cb;\n   " + T("set_environment") + "\n")
rep("      bios_list_update(dir);\n\n   register_core_options();\n",
    "      bios_list_update(dir);\n   " + T("bios ok") + "\n   register_core_options();\n")
rep("   ret = emu_core_preinit();\n", "   " + T("preinit") + "   ret = emu_core_preinit();\n")
rep("   init_memcards();\n", "   " + T("memcard") + "   init_memcards();\n")
rep("   ret |= emu_core_init();\n", "   " + T("emu_core_init") + "   ret |= emu_core_init();\n")
rep("   loadPSXBios();\n", "   " + T("load bios") + "   loadPSXBios();\n   " + T("bios dimuat"))
p.write_bytes(s.replace("\n", nl).encode("latin-1"))
print("libretro.c ditambal (N95)")
