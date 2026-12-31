#!/usr/bin/env python3
"""N95 (FP1): hindari opendir saat mencari BIOS, lewati pendaftaran opsi core
(frontend NPSX tidak memakainya), dan catat langkah ke npsx.log. Idempotent."""
import sys
from pathlib import Path

p = Path(sys.argv[1]) / "frontend" / "libretro.c"
s = p.read_bytes().decode("latin-1")
done = "NPSX_N95" in s
nl = "\r\n" if "\r\n" in s else "\n"
s = s.replace("\r\n", "\n")

def rep(old, new):
    global s
    if done:
        return
    if s.count(old) != 1:
        raise SystemExit("libretro.c: pola harus ada tepat sekali:\n" + old)
    s = s.replace(old, new)

def T(msg):
    return 'npsx_trace("core: %s");\n' % msg

# 1) lewati seluruh daftar BIOS bawaan core (mental di N95 ada di bagian ini)
rep("static bool bios_list_update(const char *dir)\n{\n   size_t old_count = bios_list.count;\n   size_t i;\n",
    "static bool bios_list_update(const char *dir)\n{\n   size_t old_count = bios_list.count;\n   size_t i;\n"
    "#ifdef __SYMBIAN32__\n   return false;   /* NPSX_N95 */\n#endif\n")
#    sebagai gantinya: pakai file BIOS bernama umum bila ada, selain itu HLE
rep("   prepare_bios(mode);\n",
    "   prepare_bios(mode);\n"
    "#ifdef __SYMBIAN32__\n"
    "   {\n"
    "      static const char *const n[] = { \"scph1001.bin\", \"scph5501.bin\", \"scph7001.bin\",\n"
    "         \"scph101.bin\", \"scph5500.bin\", \"scph5502.bin\" };\n"
    "      size_t k, r;\n"
    "      for (k = 0; k < sizeof(n) / sizeof(n[0]); k++) {\n"
    "         FILE *f;\n"
    "         snprintf(path, sizeof(path), \"E:\\\\PS1\\\\bios\\\\%s\", n[k]);\n"
    "         f = fopen(path, \"rb\");\n"
    "         if (!f) continue;\n"
    "         fclose(f);\n"
    "         for (r = 0; r < sizeof(Config.Bios) / sizeof(Config.Bios[0]); r++)\n"
    "            snprintf(Config.Bios[r], sizeof(Config.Bios[r]), \"%s\", n[k]);\n"
    "         npsx_trace(n[k]);\n"
    "         break;\n"
    "      }\n"
    "   }\n"
    "#endif\n")
# 2) opsi core tidak dipakai
rep("static void register_core_options(void)\n{\n   bool option_categories = false;\n",
    "static void register_core_options(void)\n{\n   bool option_categories = false;\n"
    "#ifdef __SYMBIAN32__\n   return;   /* NPSX_N95 */\n#endif\n")
# 3) jejak
rep("static bool bios_list_update(const char *dir);\n",
    "extern void npsx_trace(const char *msg);\nstatic bool bios_list_update(const char *dir);\n")
rep("   environ_cb = cb;\n\n", "   environ_cb = cb;\n   " + T("set_environment") + "\n")
rep("   environ_cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*)ports);\n",
    "   environ_cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*)ports);\n   " + T("controller ok"))
rep("      bios_list_update(dir);\n\n   register_core_options();\n",
    "      bios_list_update(dir);\n   " + T("bios ok") + "\n   register_core_options();\n")
rep("   ret = emu_core_preinit();\n", "   " + T("preinit") + "   ret = emu_core_preinit();\n")
rep("   init_memcards();\n", "   " + T("memcard") + "   init_memcards();\n")
rep("   ret |= emu_core_init();\n", "   " + T("emu_core_init") + "   ret |= emu_core_init();\n")
rep("   loadPSXBios();\n", "   " + T("load bios") + "   loadPSXBios();\n   " + T("bios dimuat"))
rep('   if (log_cb)\n      log_cb(RETRO_LOG_INFO, "%s", msg);\n}\n',
    '   if (log_cb)\n      log_cb(RETRO_LOG_INFO, "%s", msg);\n'
    '#ifdef __SYMBIAN32__\n   { static int n; if (n < 300) { n++; npsx_trace(msg); } }\n#endif\n}\n')
if not done: p.write_bytes(s.replace("\n", nl).encode("latin-1"))
print("libretro.c ditambal (N95)")

# jejak dynarec di emu_if.c
q = Path(sys.argv[1]) / "libpcsxcore" / "new_dynarec" / "emu_if.c"
e = q.read_bytes().decode("latin-1").replace("\r\n", "\n")
if "npsx_trace" not in e:
    def rq(old, new):
        global e
        if e.count(old) != 1:
            raise SystemExit("emu_if.c: pola harus ada tepat sekali:\n" + old)
        e = e.replace(old, new)
    rq("\tnew_dyna_pcsx_mem_init();\n",
       "\tnpsx_trace(\"drc: mem_init\");\n\tnew_dyna_pcsx_mem_init();\n\tnpsx_trace(\"drc: mem_init ok\");\n")
    rq("static void ari64_execute_until(psxRegisters *regs)\n{\n",
       "static void ari64_execute_until(psxRegisters *regs)\n{\n\tstatic int npsx_n;\n")
    rq("\tnew_dyna_start(drc_local);\n",
       "\tif (npsx_n < 3) npsx_trace(\"drc: masuk kode\");\n\tnew_dyna_start(drc_local);\n"
       "\tif (npsx_n < 3) { npsx_n++; npsx_trace(\"drc: keluar kode\"); }\n")
    rq("\tcase R3000ACPU_NOTIFY_AFTER_LOAD:\n\t\tari64_on_ext_change(data == NULL, 0);\n\t\tpsxInt.Notify(note, data);\n",
       "\tcase R3000ACPU_NOTIFY_AFTER_LOAD:\n\t\tnpsx_trace(\"drc: after_load\");\n\t\tari64_on_ext_change(data == NULL, 0);\n"
       "\t\tpsxInt.Notify(note, data);\n\t\tnpsx_trace(\"drc: after_load ok\");\n")
    e = "extern void npsx_trace(const char *msg);\n" + e
    q.write_bytes(e.encode("latin-1"))
    print("emu_if.c ditambal (jejak)")

# jejak lebih rapat saat masuk dynarec
def trace_c(name, pairs):
    f = Path(sys.argv[1]) / "libpcsxcore" / "new_dynarec" / name
    t = f.read_bytes().decode("latin-1").replace("\r\n", "\n")
    if "NPSX_T2" in t:
        return
    for rx, add in pairs:
        t, n = re.subn(rx, lambda m: m.group(0) + add, t, count=1, flags=re.M)
        if n != 1:
            print("peringatan: jejak dilewati di", name, rx)
    f.write_bytes((t + "\n/* NPSX_T2 */\n").encode("latin-1"))

import re
def once(msg):
    return "\n  { static int k; if (k < 3) { k++; SysPrintf(\"%s\\n\"); } }" % msg
trace_c("emu_if.c", [(r"void \*drc_local = \(char \*\)regs - LO_psxRegs;(?=\n\n\tassert)",
    "\n\tif (npsx_n < 1) SysPrintf(\"drc: pc=%08x ht=%p lo=%d\\n\", regs->pc,\n"
    "\t\t*(void **)((char *)drc_local + LO_hash_table_ptr), (int)LO_psxRegs);")])
trace_c("new_dynarec.c", [
    (r"^[^\n;]*\bndrc_get_addr_ht\s*\([^;{]*\)\s*\{", once("drc: get_addr_ht")),
    (r"^[^\n;]*\bget_addr\s*\([^;{]*\)\s*\{", once("drc: get_addr"))])
