set -euo pipefail
cd "$1"
export GITHUB_WORKSPACE="$1"
python3 - <<'PY'
from pathlib import Path
mk = Path("vendor/pcsx_rearmed/Makefile.libretro")
src = mk.read_text()
patch = Path("patches/symbian-platform.patch.txt").read_text()
block = "\n".join(l for l in patch.splitlines() if not l.lstrip().startswith("#")).strip() + "\n\n"
# N95/N82/E72 = ARM1136 (ARMv6), bukan ARMv6k seperti E6
block = block.replace("armv6k", "armv6").replace("arm1176jzf-s", "arm1136jf-s")
if "else ifeq ($(platform), symbian)" not in src:
    assert "# Xbox 360" in src, "titik sisip tidak ditemukan"
    src = src.replace("# Xbox 360", block + "# Xbox 360", 1)
if "$(OBJDIR)/%.o: %.s\n" not in src:
    src += "\n$(OBJDIR)/%.o: %.s\n\t@mkdir -p $(dir $@)\n\t$(CC) $(CFLAGS) -c -o $@ $<\n"
mk.write_text(src)
PY
python3 patches/dynarec/patch_dynarec.py vendor/pcsx_rearmed
python3 patches/sio/patch_sio.py vendor/pcsx_rearmed
python3 patches/n95/patch_libretro.py vendor/pcsx_rearmed
set -o pipefail
sed -i "s/-Ofast/-O3 -ffast-math/g" vendor/pcsx_rearmed/Makefile vendor/pcsx_rearmed/Makefile.libretro
# salinan gcce.h di compat membuat "../symcpp.h" mengarah ke pengganti kita
mkdir -p patches/compat/gcce
cp "${EPOCROOT%/}/epoc32/include/gcce/gcce.h" patches/compat/gcce/gcce.h
python3 patches/compat/gcc3_fix.py
cd vendor/pcsx_rearmed
make -k -j4 -f Makefile.libretro platform=symbian PARTIAL_LINKING=0 STATIC_LINKING=1 pcsx_rearmed_libretro_symbian.a \
  SYMBIAN_SDK="${EPOCROOT%/}" NPSX_COMPAT="$GITHUB_WORKSPACE/patches/compat" \
  CC=arm-none-symbianelf-gcc CXX=arm-none-symbianelf-g++ \
  AR=arm-none-symbianelf-ar LD=arm-none-symbianelf-ld 2>&1 | tee "$GITHUB_WORKSPACE/core.log"
