# Menyesuaikan core dengan GCC 3.4.3. Aman dijalankan berulang.
import os, re
os.chdir("vendor/pcsx_rearmed")

def edit(path, fn):
    s = open(path, "rb").read().decode("latin-1")
    t = fn(s)
    if t != s:
        open(path, "wb").write(t.encode("latin-1"))
        print("fix:", path)

# BOM UTF-8 tidak dikenal
for d, _, fs in os.walk("."):
    for f in fs:
        if f.endswith((".c", ".h", ".cpp")):
            edit(os.path.join(d, f), lambda s: s[3:] if s.startswith("\xef\xbb\xbf") else s)

def once(m):   # typedef ganda dilarang di C lama
    name = m.group(3)
    return "%s#ifndef NPSX_T_%s\n#define NPSX_T_%s\n%s%s\n#endif" % ("", name, name, m.group(1), m.group(2))

def guard(names):
    rx = r"^([ \t]*)(typedef [^;\n#]*?\b(%s);)" % names
    return lambda s: s if "NPSX_T_" in s else re.sub(rx, once, s, flags=re.M)

for f in ("deps/libretro-common/include/rthreads/rthreads.h", "frontend/pcsxr-threads.h"):
    edit(f, guard("sthread_t|slock_t|scond_t"))
for d, _, fs in os.walk("deps/libchdr/deps"):
    for f in fs:
        if f == "miniz.h":
            edit(os.path.join(d, f), guard("Byte"))
        if f == "7zTypes.h":
            # Int64 bentrok dengan gcce.h: pakai nama lain di dalam LZMA
            edit(os.path.join(d, f), lambda s: s if "Lz_Int64" in s else
                 "#define Int64 Lz_Int64\n#define UInt64 Lz_UInt64\n" + guard("Byte")(s))

# va_list milik Open C tidak dikenali va_arg: baca lewat tipe bawaan GCC (ukurannya sama, 1 pointer)
def va_fix(s):
    if "NPSX_ARG" in s:
        return s
    s = re.sub(r"va_arg\(\*args,\s*([^()]+?)\)", r"NPSX_ARG(args, \1)", s)
    mac = "#define NPSX_ARG(a, t) ((t)__builtin_va_arg(*(__builtin_va_list*)(a), void*))\n"
    return s.replace("#include <string/rstrtod.h>\n", "#include <string/rstrtod.h>\n" + mac, 1) if "#include <string/rstrtod.h>\n" in s else mac + s
edit("deps/libretro-common/streams/file_stream.c", va_fix)
edit("frontend/../deps/libretro-common/rthreads/rthreads.c", lambda s: s.replace(
     "#ifdef RTHREADS_HAVE_CANCEL", "#if defined(RTHREADS_HAVE_CANCEL) && defined(PTHREAD_CANCEL_ENABLE)"))
# designated initializer tidak ada di g++ lama
edit("plugins/gpu_unai/gpulib_if.cpp", lambda s: re.sub(
     r"PtrUnion (\w+) = \{ \.ptr = ([^}]+?) \};", r"PtrUnion \1; \1.ptr = \2;", s))
# gas lama memakai <> untuk "tidak sama dengan"
edit("plugins/gpu_unai/gpu_arm.S", lambda s: re.sub(r"(?m)^(\s*\.(?:else)?if\b.*?)!=", r"\1<>", s))
