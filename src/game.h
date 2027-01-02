#include <remconcoreapitarget.h>
#include <remconcoreapitargetobserver.h>
#include <remconinterfaceselector.h>
#include <hal.h>
// Layar game: host libretro tanpa Qt. Tahap 2: gambar + tombol fisik (belum ada suara).
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "libretro.h"
#include "blit565.h"

extern "C" void npsx_trace(const char* aMsg)   // dipanggil dari core
    { Log(TPtrC8((const TUint8*)aMsg)); }

static TUint32* gOut; static TInt gStride, gW, gH; static TInt gSkip = 0; static TBool gChanged; static TBool gFlip; static TInt gFull;   /* aspek: 0 = 4:3, 1 = layar penuh, 2 = 1:1, 3 = 6:5, 4 = Portrait Native Crop */  static TUint32 gPad; static TBool gXrgb; static TBool gDrc; static TBool gReverb; static TBool gInterp; static TBool gNoLight, gNoBlend; static TBool gShowBios;   static TBool gIlace;   // interlace: hanya baris genap digambar
// orientasi: 0 Auto, 1 Potret, 2 Landscape, 3 Landscape terbalik, 4 Potret terbalik
static TInt gOrient = 0; static TBool gOrientKey = ETrue; static TInt gClock = 0;
static TBool gAutoSkip = EFalse, gFps = ETrue; static TInt gDrawn, gSeq;
static TInt gUser[16];   // tombol pengganti per id libretro, 0 = bawaan
static const TInt KBtn[14] = { 4,5,6,7, 0,8,1,9, 10,12,11,13, 2,3 };
// baris 0 = English, baris 1 = Bahasa Indonesia
static const char* const KBtnName[2][14] = {
    { "Up","Down","Left","Right","X","O","Square","Triangle","L1","L2","R1","R2","Select","Start" },
    { "Atas","Bawah","Kiri","Kanan","X","O","Kotak","Segitiga","L1","L2","R1","R2","Select","Start" } };
static const char* const KDefPad[2][14] = {
    { "Up","Down","Left","Right","Center","4","5","1","7","0","9","8","Call","Left SK" },
    { "Atas","Bawah","Kiri","Kanan","Tengah","4","5","1","7","0","9","8","Call","SK Kiri" } };
static const char* const KDefQw[2][14] = {
    { "Up/T","Down/B","Left/F","Right/H","Center","Q/P","A/I","W/O","S/K","Z/,","D/L","X/.","Call/E/Enter","LSK/Space" },
    { "Atas/T","Bawah/B","Kiri/F","Kanan/H","Tengah","Q/P","A/I","W/O","S/K","Z/,","D/L","X/.","Call/E/Enter","SK Kiri/Spasi" } };
// Turbo & Hold: [0-4] tombol fisik turbo, [5-9] tombol fisik hold, [10-19] tombol game (indeks KBtn)
static TInt gTH[20]; static TInt gHeldT, gLatch; static TUint gTick;
static void ThFile(TBool aSave)
    {
    RFs& fs = CEikonEnv::Static()->FsSession(); RFile f;
    TPtr8 p(reinterpret_cast<TUint8*>(gTH), sizeof(gTH), sizeof(gTH));
    _LIT(K, "E:\\PS1\\turbo.cfg");
    if (aSave) { fs.MkDirAll(K); if (f.Replace(fs, K, EFileWrite) == KErrNone) { f.Write(p); f.Close(); } return; }
    static const TInt def[5] = { 4, 5, 6, 7, 10 };   // X, O, Kotak, Segitiga, R1
    TBool ok = EFalse;
    if (f.Open(fs, K, EFileRead) == KErrNone)
        { ok = f.Read(p) == KErrNone && p.Length() == sizeof(gTH); f.Close(); }
    for (TInt i = 0; i < 20; i++)
        if (!ok || (i >= 10 && (gTH[i] < 0 || gTH[i] > 13))) gTH[i] = i < 10 ? 0 : def[i % 5];
    }
static TBool ThUses(TInt aKey)
    { for (TInt i = 0; i < 10; i++) if (gTH[i] && gTH[i] == aKey) return ETrue; return EFalse; }
static TInt ThMask()   // tombol PSX tambahan pada frame ini
    {
    TInt m = 0;
    for (TInt i = 0; i < 10; i++)
        {
        TBool on = i < 5 ? ((gHeldT >> i) & 1) && !(gTick & 4) : (gLatch >> (i - 5)) & 1;   // turbo: 4 frame tekan, 4 lepas
        if (!on) continue;
        TInt id = KBtn[gTH[10 + i]];
        if (gFlip && id >= 4 && id <= 7) id ^= 1;
        m |= 1 << id;
        }
    return m;
    }
static TBool IsQwerty()
    {
    // gUser[15]: 0 Auto, 1 N95, 2 E72. gUser[14]: pernah ada tombol huruf (berarti QWERTY)
    return gUser[15] ? gUser[15] == 2 : (gUser[14] & 1);
    }
#define gLang ((gUser[14] >> 1) & 1)   // 0 = English (bawaan), 1 = Bahasa Indonesia
#define TX(aId, aEn) (gLang ? TPtrC(_L(aId)) : TPtrC(_L(aEn)))
static void KeyFile(TBool aSave)
    {
    RFs& fs = CEikonEnv::Static()->FsSession(); RFile f;
    TPtr8 p(reinterpret_cast<TUint8*>(gUser), sizeof(gUser), sizeof(gUser));
    _LIT(K, "E:\\PS1\\keys.cfg");
    if (aSave) { fs.MkDirAll(K); if (f.Replace(fs, K, EFileWrite) == KErrNone) { f.Write(p); f.Close(); } }
    else if (f.Open(fs, K, EFileRead) == KErrNone)
        { if (f.Read(p) != KErrNone || p.Length() != sizeof(gUser)) Mem::FillZ(gUser, sizeof(gUser)); f.Close(); }
    }
static void ApplyOrient()
    {
    gFlip = gOrient >= 3;
    CAknAppUi* ui = static_cast<CAknAppUi*>(CEikonEnv::Static()->EikAppUi());
    TRAP_IGNORE(ui->SetOrientationL(
        (gOrient == 1 || gOrient == 4) ? CAknAppUiBase::EAppUiOrientationPortrait :
        (gOrient == 2 || gOrient == 3) ? CAknAppUiBase::EAppUiOrientationLandscape :
                                         CAknAppUiBase::EAppUiOrientationUnspecified));
    }

static bool EnvCb(unsigned cmd, void* data)
    {
    switch (cmd)
        {
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: gXrgb = *(int*)data == RETRO_PIXEL_FORMAT_XRGB8888; return true;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char**)data = "E:\\PS1\\bios"; return true;
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data = "E:\\PS1\\saves"; return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool*)data = true; return true;   // frame yang di-skip datang sebagai NULL
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool*)data = gChanged; gChanged = EFalse; return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE:
            {
            retro_variable* v = (retro_variable*)data;
            v->value = NULL;
            if (!strcmp(v->key, "pcsx_rearmed_show_bios_bootlogo")) v->value = gShowBios ? "enabled" : "disabled";
            else if (!strcmp(v->key, "pcsx_rearmed_drc")) v->value = gDrc ? "enabled" : "disabled";
            else if (!strcmp(v->key, "pcsx_rearmed_frameskip_type")) v->value = "fixed_interval";
            else if (!strcmp(v->key, "pcsx_rearmed_frameskip_interval")) { static const char* const n[] = { "0", "1", "2", "3", "4" }; v->value = n[gSkip]; }
            if (!strcmp(v->key, "pcsx_rearmed_psxclock"))
                { static const char* const c[] = { "auto", "30", "40", "50", "70" }; v->value = (!gDrc && gClock == 0) ? "30" : c[gClock]; }   // interpreter + Auto: 30% agar tidak terlalu lambat
            // interpreter: lewati hitungan stall dan icache (hanya menambah beban)
            if (!strcmp(v->key, "pcsx_rearmed_nostalls")) v->value = gDrc ? "disabled" : "enabled";
            if (!strcmp(v->key, "pcsx_rearmed_icache_emulation") && !gDrc) v->value = "disabled";
            if (!strcmp(v->key, "pcsx_rearmed_gpu_unai_skipline")) v->value = gIlace ? "enabled" : "disabled";
            if (!strcmp(v->key, "pcsx_rearmed_gpu_unai_lighting")) v->value = gNoLight ? "disabled" : "enabled";
            if (!strcmp(v->key, "pcsx_rearmed_gpu_unai_blending")) v->value = gNoBlend ? "disabled" : "enabled";
            if (!strcmp(v->key, "pcsx_rearmed_spu_reverb")) v->value = gReverb ? "enabled" : "disabled";
            if (!strcmp(v->key, "pcsx_rearmed_spu_interpolation")) v->value = gInterp ? "simple" : "off";
            return v->value != NULL;
            }
        default: return false;
        }
    }
// pengukur beban (ms), ditulis ke npsx.log tiap +-5 detik
static TUint32 gTRun, gTVideo, gTAudio, gTDraw;
struct TMeter
    {
    TMeter(TUint32& aSum) : iSum(aSum), iStart(User::NTickCount()) {}
    ~TMeter() { iSum += User::NTickCount() - iStart; }
    TUint32& iSum; TUint32 iStart;
    };
// porsi waktu GPU (dipanggil dari core di sekitar penggambaran)
static TUint32 gGpuFrom, gGpuSum, gWinFrom;
extern "C" void npsx_gpu_begin() { gGpuFrom = User::FastCounter(); }
extern "C" void npsx_gpu_end() { gGpuSum += User::FastCounter() - gGpuFrom; }
// contoh 16x16 titik: apakah frame (hampir) seluruhnya gelap? sisa sprite kecil diabaikan
static TBool IsBlack(const void* d, unsigned w, unsigned h, size_t pitch)
    {
    TInt lit = 0;
    for (unsigned j = 0; j < 16; j++)
        {
        const TUint8* row = (const TUint8*)d + (((2 * j + 1) * h / 32) & ~(gIlace ? 1u : 0u)) * pitch;
        for (unsigned i = 0; i < 16; i++)
            {
            unsigned x = (2 * i + 1) * w / 32;
            TUint32 c = gXrgb ? (((const TUint32*)row)[x] & 0x00E0E0E0) : (((const TUint16*)row)[x] & 0xE71C);   // tiap warna < 32
            if (c && ++lit > 20) return EFalse;   // >8% titik terang = frame biasa
            }
        }
    return ETrue;
    }
// jejak crash: 1 huruf = bagian yang sedang berjalan, dibaca saat aplikasi dibuka lagi
_LIT(KJejak, "C:\\Data\\npsx_jejak.txt");
static RFs gMfs; static RFile gMf; static TBool gMOpen;
extern "C" void npsx_mark(int aStage)
    {
    if (!gMOpen)
        {
        if (gMfs.Connect() != KErrNone) return;
        if (gMf.Replace(gMfs, KJejak, EFileWrite) != KErrNone) { gMfs.Close(); return; }
        gMOpen = ETrue;
        }
    TBuf8<4> b;
    if (aStage & 0x10000) b.Format(_L8("D%03x"), aStage & 0xFFF);
    else if (aStage & 0x100) b.Format(_L8("G%02x "), aStage & 0xFF);   // G + jenis perintah GPU
    else b.Format(_L8("%c   "), aStage);
    gMf.Write(0, b);
    }
static void LaporJejak()
    {
    RFs fs; if (fs.Connect() != KErrNone) return;
    RFile f;
    if (f.Open(fs, KJejak, EFileRead) == KErrNone)
        {
        TBuf8<4> b;
        if (f.Read(b) == KErrNone && b.Length() > 0)
            {
            TBuf8<64> l; l.Format(_L8("jejak terakhir sesi lalu: %S"), &b); Log(l);
            }
        f.Close(); fs.Delete(KJejak);
        }
    fs.Close();
    }
extern "C" volatile int npsx_gpu_busy;
static volatile TInt gStage;   // 0 layar/lain, 1 emulasi, 2 konversi video
static void CrashHandler(TExcType aType)   // ganti KERN-EXEC 3 dengan nama bagian yang crash
    {
    if (npsx_gpu_busy) User::Panic(_L("NPSX-GPU"), aType);
    if (gStage == 2) User::Panic(_L("NPSX-VIDEO"), aType);
    if (gStage == 1) User::Panic(_L("NPSX-EMU"), aType);
    User::Panic(_L("NPSX-LAIN"), aType);
    }
static const void* gHd; static unsigned gHw, gHh; static size_t gHp;   // frame yang sedang ditahan
static TInt gHold; static TBool gBlackShown;   // tahan kedip hitam sesaat (+-1 detik)
static TInt gOx, gOy;   // tepi gambar terakhir di layar
static void VideoCb(const void* d, unsigned w, unsigned h, size_t pitch)
    {
    if (!gOut) return;
    if (!d)
        {
        if (gHold <= 0 || --gHold > 0) return;
        gBlackShown = ETrue;   // gelapnya lama: tampilkan frame aslinya (tulisan tetap ada)
        d = gHd; w = gHw; h = gHh; pitch = gHp;
        }
    if (!w || !h) return;
    if (!IsBlack(d, w, h, pitch)) { gHold = 0; gBlackShown = EFalse; }
    else if (!gBlackShown)
        {
        if (gHold == 0) gHold = 46;
        gHd = d; gHw = w; gHh = h; gHp = pitch;
        if (--gHold > 0) return;
        gBlackShown = ETrue;
        }
    gDrawn++; gSeq++;
    gStage = 2;
    TMeter meter(gTVideo);
    TInt dw = gW, dh = gW * 3 / 4;              // pas 4:3 di layar
    if (dh > gH) { dh = gH; dw = gH * 4 / 3; }
    if (gFull == 1) { dw = gW; dh = gH; }
    if (gFull == 2) dw = dh = Min(240, Min(gW, gH));   // 1:1
    if (gFull == 3) { dw = Min(240, gW); dh = Min(dw * 5 / 6, gH); }   // 6:5 (240x200)
    TInt sx = 0, sy0 = 0;
    TInt du = (w << 16) / dw;
    TUint32 dv = (h << 16) / dh;
    if (gFull == 4)   // Portrait Native Crop: 1:1 pixel, potong tengah sumber tanpa scaling
        {
        dw = Min((TInt)w, gW); dh = Min((TInt)h, gH);
        sx = ((TInt)w - dw) / 2; sy0 = ((TInt)h - dh) / 2;
        du = 1 << 16; dv = 1 << 16;
        }
    else if (gFull == 5)   // Portrait Crop Lebar: potong tengah 85% lebar sumber, mengisi penuh lebar 240
        {
        dw = Min(240, gW); dh = Min(dw * 15 / 17, gH);   // 240x211, proporsi tetap 4:3
        TInt sw = w * 17 / 20;                           // 320 -> 272 (buang 24 piksel tiap sisi)
        sx = ((TInt)w - sw) / 2;
        du = (sw << 16) / dw; dv = (h << 16) / dh;
        }
    TInt ox = (gW - dw) / 2, oy = (gH - dh) / 2;
    gOx = ox; gOy = oy;
    static TInt lastW, lastH;   // ukuran gambar berubah: hapus sisa frame lama di bingkai
    if (dw != lastW || dh != lastH) { Mem::FillZ(gOut, gStride * gH * 4); lastW = dw; lastH = dh; }
    const TInt step = gFlip ? -1 : 1;
    TUint32 v = 0; TInt last = -1; TUint32* prev = NULL;
    for (TInt y = 0; y < dh; y++, v += dv)
        {
        TInt sy = sy0 + (v >> 16);
        if (gIlace) sy &= ~1;   // baris ganjil tidak digambar: pakai baris genap agar tidak bergaris
        TUint32* p = gOut + (gFlip ? (gH - 1 - oy - y) * gStride + gW - 1 - ox : (oy + y) * gStride + ox);
        TUint32* low = gFlip ? p - (dw - 1) : p;   // alamat terendah baris ini
        if (sy == last) { Mem::Copy(low, prev, dw * 4); prev = low; continue; }   // baris kembar: salin saja
        last = sy; prev = low;
        const TUint8* row = (const TUint8*)d + sy * pitch;
        TUint32 u = sx << 16;
        if (gXrgb)
            {
            const TUint32* in = (const TUint32*)row;
            for (TInt x = 0; x < dw; x++, p += step, u += du) *p = in[u >> 16];
            }
        else
            {
            const TUint16* in = (const TUint16*)row;
            if (!gFlip) npsx_row565(p, in, u, du, dw);   // jalur cepat Assembly
            else for (TInt x = 0; x < dw; x++, p += step, u += du)
                {
                TUint32 c = in[u >> 16];
                *p = ((c & 0xF800) << 8) | ((c & 0x07E0) << 5) | ((c & 0x001F) << 3);
                }
            }
        }
    gStage = 1;
    }
extern "C" {
int npsx_audio_open(int rate); void npsx_audio_close();
void npsx_audio_write(const void* data, int bytes); void npsx_audio_set_stretch(int on);
}
static TInt gVol = 10; static TBool gStretch = ETrue; static TInt gGain = 256;   // gain 8.8
static void AudioCb(int16_t, int16_t) {}
// volume + limiter sama seperti NPSX E6: puncak tidak pernah dipotong
static size_t AudioBatchCb(const int16_t* d, size_t frames)
    {
    static int16_t out[2048];
    TMeter meter(gTAudio);
    for (size_t done = 0; done < frames; )
        {
        TInt part = Min(TInt(frames - done), 1024), samples = part * 2, peak = 1;
        const int16_t* in = d + done * 2;
        for (TInt i = 0; i < samples; i++) peak = Max(peak, Abs(TInt(in[i])));
        TInt target = Min((32500 * 256) / peak, gVol * 256 / 100);
        gGain = target < gGain ? target : gGain + (target - gGain + 15) / 16;
        for (TInt i = 0; i < samples; i++) out[i] = int16_t((in[i] * gGain) >> 8);
        npsx_audio_write(out, samples * 2);
        done += part;
        }
    return frames;
    }
static void PollCb() { gTick++; }
static int16_t InputCb(unsigned port, unsigned dev, unsigned, unsigned id)
    { return (!port && dev == RETRO_DEVICE_JOYPAD && id < 16) ? ((gPad | ThMask()) >> id) & 1 : 0; }

// tombol Volume & Media datang lewat RemCon; diteruskan sebagai "tombol" berkode 1000+
enum { KVolUp = 1000, KVolDown, KPlay, KStop, KNext, KPrev, KFfwd, KRew };
static const char* const KMediaName[8] = { "Vol +", "Vol -", "Play", "Stop", "Next", "Prev", "FFwd", "Rew" };
class CMediaKeys : public CBase, public MRemConCoreApiTargetObserver
    {
public:
    static CMediaKeys* NewL(CCoeControl* aView)
        {
        CMediaKeys* m = new (ELeave) CMediaKeys(aView); CleanupStack::PushL(m);
        m->iTimer = CPeriodic::NewL(CActive::EPriorityStandard);
        m->iSelector = CRemConInterfaceSelector::NewL();
        CRemConCoreApiTarget::NewL(*m->iSelector, *m);   // milik selector
        m->iSelector->OpenTargetL();
        CleanupStack::Pop(m); return m;
        }
    ~CMediaKeys() { if (iTimer) iTimer->Cancel(); delete iTimer; delete iSelector; }
    void MrccatoCommand(TRemConCoreApiOperationId aOp, TRemConCoreApiButtonAction aAct)
        {
        TBuf8<40> l; l.Format(_L8("remcon: op %d aksi %d"), TInt(aOp), TInt(aAct)); Log(l);
        TInt k;
        switch (aOp)
            {
            case ERemConCoreApiVolumeUp: k = KVolUp; break;
            case ERemConCoreApiVolumeDown: k = KVolDown; break;
            case ERemConCoreApiPausePlayFunction: case ERemConCoreApiPlay: case ERemConCoreApiPause: k = KPlay; break;
            case ERemConCoreApiStop: k = KStop; break;
            case ERemConCoreApiForward: k = KNext; break;
            case ERemConCoreApiBackward: k = KPrev; break;
            case ERemConCoreApiFastForward: k = KFfwd; break;
            case ERemConCoreApiRewind: k = KRew; break;
            default: return;
            }
        if (aAct == ERemConCoreApiButtonRelease) { Send(k, EEventKeyUp); return; }
        Up();
        Send(k, EEventKeyDown);
        iHeld = k;
        if (aAct == ERemConCoreApiButtonClick) iTimer->Start(100000, 100000, TCallBack(Tick, this));
        }
private:
    CMediaKeys(CCoeControl* aView) : iView(aView) {}
    void Send(TInt aCode, TEventCode aType)
        {
        TKeyEvent e; e.iCode = 0; e.iScanCode = aCode; e.iModifiers = 0; e.iRepeats = 0;
        TRAP_IGNORE(iView->OfferKeyEventL(e, aType));
        }
    static TInt Tick(TAny* p) { static_cast<CMediaKeys*>(p)->Up(); return 0; }
    void Up() { iTimer->Cancel(); if (iHeld) { Send(iHeld, EEventKeyUp); iHeld = 0; } }
    CCoeControl* iView; CRemConInterfaceSelector* iSelector; CPeriodic* iTimer; TInt iHeld;
    };

// pengaturan menu disimpan agar tidak kembali ke bawaan (orientasi tidak ikut)
static void CfgFile(TBool aSave)
    {
    TInt32 c[12] = { 2, gDrc, gClock, gSkip, gAutoSkip, gFps, gFull, gVol, gStretch, gReverb, gInterp, (gIlace ? 1 : 0) | (gNoLight ? 2 : 0) | (gNoBlend ? 4 : 0) | (gShowBios ? 8 : 0) };
    RFs& fs = CEikonEnv::Static()->FsSession(); RFile f;
    TPtr8 p(reinterpret_cast<TUint8*>(c), sizeof(c), sizeof(c));
    _LIT(K, "E:\\PS1\\npsx.cfg");
    if (aSave) { fs.MkDirAll(K); if (f.Replace(fs, K, EFileWrite) == KErrNone) { f.Write(p); f.Close(); } return; }
    if (f.Open(fs, K, EFileRead) != KErrNone) return;
    TBool ok = f.Read(p) == KErrNone && p.Length() == sizeof(c) && (c[0] == 1 || c[0] == 2);
    f.Close();
    if (!ok) return;
    gDrc = c[1] != 0; gClock = Max(0, Min(4, TInt(c[2]))); gSkip = Max(0, Min(4, TInt(c[3])));
    gAutoSkip = c[4] != 0; gFps = c[5] != 0; gFull = Max(0, Min(5, TInt(c[6]))); gVol = Max(0, Min(400, TInt(c[7])));
    gStretch = c[8] != 0; gReverb = c[9] != 0; gInterp = c[10] != 0; gIlace = (c[11] & 1) != 0; gNoLight = (c[11] & 2) != 0; gNoBlend = (c[11] & 4) != 0; gShowBios = (c[11] & 8) != 0;
    if (c[0] == 1) { gSkip = 0; gAutoSkip = EFalse; }   // cfg lama: matikan frameskip (penyebab kedip)
    }

class CGame : public CCoeControl
    {
public:
    TBool ConstructL(const TRect& aRect, const TDesC& aPath, TBool aFlip, TCallBack aDone)
        {
        Log(_L8("game: mulai")); iFrames = 0;
        KeyFile(EFalse); ThFile(EFalse); gHeldT = gLatch = 0; iPick = -1; iSkipKey = 0; CfgFile(EFalse); iShownFps = 0; iCount = 0; gDrawn = 0; iFpsW = 0; iStatMs = User::NTickCount(); iVolW = 0;
        iDoneCb = aDone; gFlip = aFlip; gPad = 0; gXrgb = EFalse;
        CreateWindowL(); Window().SetBackgroundColor();   // tanpa hapus latar = tidak kedip
        Log(_L8("game: window ok")); SetRect(aRect); Log(_L8("game: rect ok"));
        iBmp = new (ELeave) CFbsBitmap;
        User::LeaveIfError(iBmp->Create(Size(), EColor16MU));
        Log(_L8("game: bitmap ok"));
        gW = Size().iWidth; gH = Size().iHeight;
        gStride = CFbsBitmap::ScanLineLength(gW, EColor16MU) / 4;
        iBmp->LockHeap(); Mem::FillZ(iBmp->DataAddress(), gStride * gH * 4); iBmp->UnlockHeap();
        Log(_L8("game: bersih ok"));
        iSlot = 1;
        iMenuBmp = new (ELeave) CFbsBitmap;
        User::LeaveIfError(iMenuBmp->Create(Size(), EColor16MU));
        Log(_L8("game: bitmap menu ok"));
        iMenuDev = CFbsBitmapDevice::NewL(iMenuBmp);
        Log(_L8("game: device ok"));
        User::LeaveIfError(iMenuDev->CreateContext(iMenuGc));
        Log(_L8("game: context ok"));
        TFontSpec spec(_L("Nokia Sans S60"), 14);
        spec.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
        User::LeaveIfError(iCoeEnv->ScreenDevice()->GetNearestFontInPixels(iFont, spec));
        TFontSpec small(_L("Nokia Sans S60"), 12);
        User::LeaveIfError(iCoeEnv->ScreenDevice()->GetNearestFontInPixels(iTiny, small));
        Log(_L8("game: layar siap"));
        CaptureKeys();
        TBuf8<KMaxFileName + 1> path;
        for (TInt i = 0; i < aPath.Length(); i++) path.Append(aPath[i]);   // nama ASCII
        retro_set_environment(EnvCb); retro_set_video_refresh(VideoCb);
        retro_set_audio_sample(AudioCb); retro_set_audio_sample_batch(AudioBatchCb);
        retro_set_input_poll(PollCb); retro_set_input_state(InputCb);
        Log(_L8("game: retro_init"));
        retro_init(); iInit = ETrue;
        Log(_L8("game: init ok"));
        TInt slash = aPath.LocateReverse('\\');
        TPtrC nm(aPath.Mid(slash + 1));
        TInt dot = nm.LocateReverse('.');
        if (dot > 0) nm.Set(nm.Left(dot));
        iName.Copy(nm.Left(80));
        Log(_L8("game: load_game"));
        retro_game_info gi = { (const char*)path.PtrZ(), NULL, 0, NULL };
        if (!retro_load_game(&gi)) return EFalse;   // tanpa leave
        iLoaded = ETrue;
        Log(_L8("game: load ok"));
        retro_system_av_info av;
        retro_get_system_av_info(&av);
        iFrameUs = TInt(1000000.0 / (av.timing.fps > 1 ? av.timing.fps : 60.0));
        iDueUs = 0; iLastMs = User::NTickCount();
        npsx_audio_set_stretch(gStretch);
        Log(_L8("game: audio"));
        npsx_audio_open(TInt(av.timing.sample_rate));
        Log(_L8("game: audio ok"));
        ActivateL();
        iIdle = CIdle::NewL(CActive::EPriorityIdle);
        iIdle->Start(TCallBack(Step, this));
        return ETrue;
        }
    ~CGame()
        {
        for (TInt c = 0; c < iCaps; c++) iCoeEnv->RootWin().CancelCaptureKeyUpAndDowns(iCap[c]);
        delete iIdle;
        CfgFile(ETrue);
        npsx_audio_close();
        if (iLoaded) retro_unload_game();
        if (iInit) retro_deinit();
        gOut = NULL; delete iBmp;
        delete iMenuGc; delete iMenuDev; delete iMenuBmp;
        if (iFont) iCoeEnv->ScreenDevice()->ReleaseFont(iFont);
        if (iTiny) iCoeEnv->ScreenDevice()->ReleaseFont(iTiny);
        }
    void SizeChanged()   // layar diputar: buat ulang buffer sesuai ukuran baru
        {
        if (!iFont || !iBmp || !iMenuBmp) return;   // belum selesai dibuat
        TSize s = Size();
        if (s.iWidth == gW && s.iHeight == gH) return;
        delete iMenuGc; iMenuGc = NULL; delete iMenuDev; iMenuDev = NULL;
        if (iBmp->Resize(s) != KErrNone || iMenuBmp->Resize(s) != KErrNone) { iQuit = ETrue; return; }
        TRAPD(err, iMenuDev = CFbsBitmapDevice::NewL(iMenuBmp));
        if (err != KErrNone || iMenuDev->CreateContext(iMenuGc) != KErrNone) { iQuit = ETrue; return; }
        gW = s.iWidth; gH = s.iHeight; iFpsW = 0; iVolW = 0;
        gStride = CFbsBitmap::ScanLineLength(gW, EColor16MU) / 4;
        iBmp->LockHeap(); Mem::FillZ(iBmp->DataAddress(), gStride * gH * 4); iBmp->UnlockHeap();
        if (iMenu) RenderMenu();
        }
    void CaptureKeys()   // perlu izin SwEvent (HP di-hack): rebut tombol media/Galeri dari sistem
        {
        // Application0 (tombol Menu), Device0-3 dan Call/End sengaja tidak direbut
        static const TInt range[][2] = { { EStdKeyApplication1, EStdKeyApplicationF }, { EStdKeyDevice4, EStdKeyDeviceF },
                                         { EStdKeyApplication10, EStdKeyApplication10 + 15 } };
        TInt err = KErrNone;
        iCaps = 0;
        for (TInt r = 0; r < 3; r++)
            for (TInt k = range[r][0]; k <= range[r][1] && iCaps < 64; k++)
                {
                TInt32 h = iCoeEnv->RootWin().CaptureKeyUpAndDowns(k, 0, 0, 100);
                if (h >= 0) iCap[iCaps++] = h; else err = h;
                }
        TBuf8<48> l; l.Format(_L8("rebut tombol: %d berhasil, err %d"), iCaps, err); Log(l);
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
        {
        TInt s = aKey.iScanCode;
        if (iSkipKey && s == iSkipKey)   // tombol yang baru dipasang: abaikan sampai dilepas
            { if (aType == EEventKeyUp) iSkipKey = 0; if (aType != EEventKeyDown) return EKeyWasConsumed; }
        if (aType == EEventKeyDown && s < 1000 && (iMenu || iWait))   // tidak menulis file saat main
            { TBuf8<32> l; l.Format(_L8("tombol: kode %d"), s); Log(l); }   // untuk mencari kode tombol media
        if (aType == EEventKeyDown && s >= 'A' && s <= 'Z' && !(gUser[14] & 1))
            { gUser[14] |= 1; KeyFile(ETrue); }   // keypad angka tidak pernah mengirim huruf
        TBool mapped = EFalse;
        for (TInt m = 0; m < 14; m++) if (gUser[m] == s) mapped = ETrue;
        if (ThUses(s)) mapped = ETrue;
        // softkey kanan membuka menu, kecuali sudah dipakai sebagai tombol game
        TBool menuKey = s == EStdKeyBackspace || (s == EStdKeyDevice1 && (iMenu || !mapped));
        if (iWait)   // menunggu tombol baru untuk mapping
            {
            if (aType == EEventKeyDown)
                {
                iWait = EFalse;
                TBool cancel = s == EStdKeyBackspace;   // softkey kanan boleh dipetakan
                Log(_L8("mapping: tombol diterima"));
                iSkipKey = s;
                if (!cancel && iBtn >= 100)   // slot turbo/hold
                    {
                    TInt slot = iBtn - 100;
                    if (gTH[slot] == s) { gTH[slot] = 0; iNote.Copy(TX("Slot dikosongkan", "Slot cleared")); }
                    else
                        {
                        for (TInt k = 0; k < 10; k++) if (gTH[k] == s) gTH[k] = 0;
                        gTH[slot] = s; iPick = slot;
                        iNote.Copy(TX("< > pilih tombol game, OK", "< > pick game button, OK"));
                        }
                    ThFile(ETrue);
                    }
                else if (!cancel)
                    {
                    for (TInt k = 0; k < 14; k++) if (gUser[k] == s) gUser[k] = 0;
                    for (TInt k = 0; k < 10; k++) if (gTH[k] == s) gTH[k] = 0;
                    gUser[KBtn[iBtn]] = s; KeyFile(ETrue); ThFile(ETrue);
                    iNote.Copy(TX("Tombol disimpan", "Key saved"));
                    }
                else iNote.Copy(TX("Dibatalkan", "Cancelled"));
                RenderMenu(); DrawNow();
                }
            return EKeyWasConsumed;
            }
        if ((s == KVolUp || s == KVolDown) && !mapped)   // bawaan: atur volume
            {
            if (aType == EEventKeyDown)
                {
                gVol = s == KVolUp ? Min(400, (gVol / 10 + 1) * 10) : Max(0, (gVol - 1) / 10 * 10);
                iToast = ETrue; iToastMs = User::NTickCount(); iRemake = ETrue;
                if (iMenu) { iNote.Format(_L("Volume: %d%%"), gVol); RenderMenu(); DrawNow(); }
                }
            return EKeyWasConsumed;
            }
        if (gOrientKey && !ThUses(s) && (s == '*' || s == EStdKeyNkpAsterisk))
            {
            if (aType == EEventKeyDown)
                {
                SetOrient((gOrient + 1) % 5);
                if (iMenu) RenderMenu();
                DrawNow();
                }
            return EKeyWasConsumed;
            }
        if (iMenu)
            {
            if (gFlip)   // layar terbalik: arah ikut dibalik
                {
                if (s == EStdKeyUpArrow) s = EStdKeyDownArrow;
                else if (s == EStdKeyDownArrow) s = EStdKeyUpArrow;
                else if (s == EStdKeyLeftArrow) s = EStdKeyRightArrow;
                else if (s == EStdKeyRightArrow) s = EStdKeyLeftArrow;
                }
            TBool ok = s == EStdKeyDevice3 || s == EStdKeyEnter;
            // navigasi memakai EEventKey supaya berulang selama ditahan
            TBool arrow = s == EStdKeyUpArrow || s == EStdKeyDownArrow || s == EStdKeyLeftArrow || s == EStdKeyRightArrow;
            if (arrow ? aType == EEventKey : aType == EEventKeyDown)
                {
                iNote.Zero();
                TInt n = Count();
                if (iPick >= 0)   // memilih tombol game untuk slot turbo/hold
                    {
                    TInt& t = gTH[10 + iPick];
                    if (s == EStdKeyLeftArrow) t = (t + 13) % 14;
                    else if (s == EStdKeyRightArrow) t = (t + 1) % 14;
                    if (menuKey) { iPick = -1; ThFile(ETrue); }
                    else { iNote.Copy(TX("< > pilih tombol game, OK", "< > pick game button, OK")); if (ok) iArmed = ETrue; }
                    }
                else if (iPage == 3 && iSel == 0 && s == EStdKeyRightArrow) iSel = 17;
                else if (iPage == 3 && iSel == 17 && s == EStdKeyLeftArrow) iSel = 0;
                else if (iPage == 3 && iSel == 17 && s == EStdKeyDownArrow) iSel = 9;
                else if (iPage == 3 && iSel == 9 && s == EStdKeyUpArrow) iSel = 17;
                else if (iPage == 3 && iSel == 17 && s == EStdKeyRightArrow) {}
                else if (iPage == 4 && (s == EStdKeyLeftArrow || s == EStdKeyRightArrow)) { if (iSel < 10) iSel = (iSel + 5) % 10; }
                else if (s == EStdKeyUpArrow) iSel = (iSel + n - 1) % n;
                else if (s == EStdKeyDownArrow) iSel = (iSel + 1) % n;
                else if (iPage == 3 && (s == EStdKeyLeftArrow || s == EStdKeyRightArrow)) { if (iSel == 0) Change(-1); else iSel = (iSel + 7) % 16 + 1; }
                else if (s == EStdKeyLeftArrow) Change(-1);
                else if (s == EStdKeyRightArrow) Change(1);
                else if (menuKey) Back();
                else if (ok) iArmed = ETrue;
                }
            // aksi saat tombol dilepas, supaya tidak tembus ke layar library
            else if (aType == EEventKeyUp && iArmed && ok)
                {
                iArmed = EFalse;
                Activate();
                }
            else return EKeyWasConsumed;
            if (iMenu) RenderMenu();
            DrawNow();
            return EKeyWasConsumed;
            }
        if (menuKey)
            {
            if (aType == EEventKeyDown) { Log(_L8("menu: buka")); iMenu = ETrue; iPage = 0; iSel = 0; iArmed = EFalse; iNote.Zero(); gPad = 0; gHeldT = gLatch = 0; iPick = -1; RenderMenu(); DrawNow(); Log(_L8("menu: tampil")); }
            return EKeyWasConsumed;
            }
        for (TInt h = 0; h < 10; h++)
            if (gTH[h] && gTH[h] == s)
                {
                if (h < 5)
                    { if (aType == EEventKeyDown) gHeldT |= 1 << h; else if (aType == EEventKeyUp) gHeldT &= ~(1 << h); }
                else if (aType == EEventKeyDown) gLatch ^= 1 << (h - 5);   // tekan = tahan, tekan lagi = lepas
                return EKeyWasConsumed;
                }
        for (TInt u = 0; u < 14; u++)
            if (gUser[u] && gUser[u] == s)
                {
                TInt id = u;
                if (gFlip && id >= 4 && id <= 7) id ^= 1;
                if (aType == EEventKeyDown) gPad |= 1 << id;
                else if (aType == EEventKeyUp) gPad &= ~(1 << id);
                return EKeyWasConsumed;
                }
        // {kode tombol, id libretro}
        static const TInt pad[][2] = {
            {EStdKeyUpArrow,4},{EStdKeyDownArrow,5},{EStdKeyLeftArrow,6},{EStdKeyRightArrow,7},{EStdKeyDevice3,0},
            {'4',8},{'5',1},{'1',9},{'7',10},{'0',12},{'9',11},{'8',13},{EStdKeyDevice0,3},{EStdKeyYes,2}};
        static const TInt qw[][2] = {
            {EStdKeyUpArrow,4},{'T',4},{'2',4},{EStdKeyDownArrow,5},{'B',5},{'8',5},
            {EStdKeyLeftArrow,6},{'F',6},{'4',6},{EStdKeyRightArrow,7},{'H',7},{'6',7},{EStdKeyDevice3,0},
            {'Q',8},{'P',8},{'A',1},{'I',1},{'W',9},{'O',9},{'S',10},{'K',10},
            {'Z',12},{EStdKeyComma,12},{',',12},{'D',11},{'L',11},{'X',13},{EStdKeyFullStop,13},{'.',13},
            {EStdKeyDevice0,3},{EStdKeySpace,3},{EStdKeyYes,2},{'E',2},{EStdKeyEnter,2}};
        const TBool q = IsQwerty();
        const TInt (*map)[2] = q ? qw : pad;
        const TUint count = q ? sizeof(qw) / sizeof(qw[0]) : sizeof(pad) / sizeof(pad[0]);
        for (TUint i = 0; i < count; i++)
            if (map[i][0] == s && !gUser[map[i][1]])
                {
                TInt id = map[i][1];
                if (gFlip && id >= 4 && id <= 7) id ^= 1;   // layar terbalik: arah ikut dibalik
                if (aType == EEventKeyDown) gPad |= 1 << id;
                else if (aType == EEventKeyUp) gPad &= ~(1 << id);
                return EKeyWasConsumed;
                }
        return EKeyWasConsumed;
        }
private:
    enum { EResume, ESave, ELoad, ESlot, EVideo, EAudio, EExit, ESkip, EAspect, EDrc, EClock, EOrient, EOrientKey, EVolPreset, EVol, EStretch, EBack, EMap, EMapSel, EMapSet, EMapReset, EAutoSkip, EFpsShow, EReverb, EInterp, EModel, ELang, EInterlace, ELight, EBlend, EShowBios, ETurbo };
    TInt Count() const { return iPage == 0 ? 9 : iPage == 1 ? 13 : iPage == 2 ? 6 : iPage == 3 ? 18 : 11; }
    TInt IdAt(TInt i) const
        {
        static const TInt p0[] = { EResume, ESave, ELoad, ESlot, EVideo, EAudio, EMap, ELang, EExit };
        static const TInt p1[] = { ESkip, EAutoSkip, EFpsShow, EAspect, EDrc, EClock, EOrient, EOrientKey, EInterlace, ELight, EBlend, EShowBios, EBack };
        static const TInt p2[] = { EVolPreset, EVol, EStretch, EReverb, EInterp, EBack };
        if (iPage == 4) return i < 10 ? 200 + i : TInt(EBack);
        if (iPage == 3 && i == 17) return ETurbo;
        if (iPage == 3) return i == 0 ? TInt(EModel) : i < 15 ? 99 + i : i == 15 ? TInt(EMapReset) : TInt(EBack);
        return iPage == 0 ? p0[i] : iPage == 1 ? p1[i] : p2[i];
        }
    TInt Id() const { return IdAt(iSel); }
    void Resume()
        {
        iMenu = EFalse; iFpsW = 0; iVolW = 0; CfgFile(ETrue);
        iCount = 0; gDrawn = 0; iStatMs = User::NTickCount();
        iBmp->LockHeap(); Mem::FillZ(iBmp->DataAddress(), gStride * gH * 4); iBmp->UnlockHeap();
        if (!iIdle->IsActive()) iIdle->Start(TCallBack(Step, this));
        }
    void Back()
        {
        if (iPage == 4) { iPage = 3; iSel = 17; }
        else if (iPage) { iSel = iPage == 1 ? 4 : iPage == 2 ? 5 : 6; iPage = 0; }
        else Resume();
        }
    void SetOrient(TInt aNew)
        {
        TBool old = gFlip;
        gOrient = aNew; gPad = 0;
        if (old != (gOrient >= 3))   // gambar terakhir ikut diputar 180
            { iBmp->LockHeap(); Mirror(iBmp->DataAddress()); iBmp->UnlockHeap(); }
        ApplyOrient();
        }
    void Change(TInt aDir)
        {
        TInt id = Id();
        if (id == ESlot) iSlot = (iSlot - 1 + aDir + 5) % 5 + 1;
        else if (id == ESkip) { gSkip = (gSkip + aDir + 5) % 5; gChanged = ETrue; }
        else if (id == EAutoSkip) { gAutoSkip = !gAutoSkip; if (!gAutoSkip) gChanged = ETrue; }
        else if (id == EFpsShow) gFps = !gFps;
        else if (id == EModel) { gUser[15] = (gUser[15] + aDir + 3) % 3; KeyFile(ETrue); }
        else if (id == ELang) { gUser[14] ^= 2; KeyFile(ETrue); }
        else if (id == EReverb) { gReverb = !gReverb; gChanged = ETrue; }
        else if (id == EInterp) { gInterp = !gInterp; gChanged = ETrue; }
        else if (id == EAspect) gFull = (gFull + aDir + 6) % 6;
        else if (id == EShowBios) gShowBios = !gShowBios;   // berlaku saat game dibuka lagi
        else if (id == EInterlace) { gIlace = !gIlace; gChanged = ETrue; }
        else if (id == ELight) { gNoLight = !gNoLight; gChanged = ETrue; }
        else if (id == EBlend) { gNoBlend = !gNoBlend; gChanged = ETrue; }
        else if (id == EDrc) { gDrc = !gDrc; gChanged = ETrue; Log(gDrc ? _L8("dynarec: ON") : _L8("dynarec: OFF")); }
        else if (id == EClock) { gClock = (gClock + aDir + 5) % 5; gChanged = ETrue; }
        else if (id == EOrient) SetOrient((gOrient + aDir + 5) % 5);
        else if (id == EOrientKey) gOrientKey = !gOrientKey;
        else if (id == EStretch) { gStretch = !gStretch; npsx_audio_set_stretch(gStretch); }
        else if (id == EVolPreset)   // Kecil 10% - Sedang 25% - Tinggi 50%
            {
            if (aDir > 0) gVol = gVol < 10 ? 10 : gVol < 25 ? 25 : gVol < 50 ? 50 : 10;
            else gVol = gVol > 50 ? 50 : gVol > 25 ? 25 : gVol > 10 ? 10 : 50;
            }
        else if (id == EVol)
            {
            if (aDir > 0) gVol = gVol >= 400 ? 0 : gVol < 10 ? gVol + 1 : (gVol / 5 + 1) * 5;
            else gVol = gVol <= 0 ? 400 : gVol <= 10 ? gVol - 1 : ((gVol + 4) / 5 - 1) * 5;
            }
        }
    void Activate()
        {
        if (iPick >= 0) { iPick = -1; ThFile(ETrue); iNote.Copy(TX("Tombol disimpan", "Key saved")); return; }
        if (Id() >= 100) { iBtn = Id() - 100; iWait = ETrue; iNote.Copy(TX("Tekan tombol baru...", "Press the new key...")); return; }
        switch (Id())
            {
            case EResume: Resume(); break;
            case ESave: iNote.Copy(State(ETrue) ? TX("State disimpan", "State saved") : TX("Gagal menyimpan", "Save failed")); break;
            case ELoad: iNote.Copy(State(EFalse) ? TX("State dimuat", "State loaded") : TX("Gagal memuat", "Load failed")); break;
            case EVideo: iPage = 1; iSel = 0; break;
            case EAudio: iPage = 2; iSel = 0; break;
            case EExit: iQuit = ETrue; Resume(); break;
            case EBack: Back(); break;
            case EMap: iPage = 3; iSel = 0; break;
            case ETurbo: iPage = 4; iSel = 0; break;
            case EMapReset: Mem::FillZ(gUser, 14 * sizeof(TInt)); KeyFile(ETrue); iNote.Copy(TX("Tombol bawaan", "Default keys")); break;
            default: Change(1); break;
            }
        }
    TBool HasState() const
        {
        TFileName p(_L("E:\\PS1\\saves\\"));
        p.Append(iName); p.AppendFormat(_L(".st%d"), iSlot);
        TUint att;
        return iCoeEnv->FsSession().Att(p, att) == KErrNone;
        }
    void KeyName(TInt k, TDes& aText) const
        {
        if (k >= KVolUp && k <= KRew) { TBuf<8> m; m.Copy(TPtrC8((const TUint8*)KMediaName[k - KVolUp])); aText.Append(m); }
        else if (k == EStdKeyDevice1) aText.Append(TX("SK Kanan", "Right SK"));
        else if (k > 32 && k < 127) aText.Append(TChar(k));
        else aText.AppendFormat(TX("kode %d", "code %d"), k);
        }
    void Label(TInt aId, TDes& aText) const
        {
        if (aId >= 200)
            {
            TInt h = aId - 200;
            aText.Format(h < 5 ? _L("T%d ") : _L("H%d "), h % 5 + 1);
            TBuf<16> n; n.Copy(TPtrC8((const TUint8*)KBtnName[gLang][gTH[10 + h]])); aText.Append(n); aText.Append(_L(": "));
            if (gTH[h]) KeyName(gTH[h], aText); else aText.Append(TChar('-'));
            return;
            }
        if (aId >= 100)
            {
            TInt b = aId - 100, k = gUser[KBtn[b]];
            TBuf<24> n, d; n.Copy(TPtrC8((const TUint8*)KBtnName[gLang][b])); d.Copy(TPtrC8((const TUint8*)(IsQwerty() ? KDefQw[gLang][b] : KDefPad[gLang][b])));
            aText.Format(_L("%S: "), &n);
            if (k >= KVolUp && k <= KRew) { TBuf<8> m; m.Copy(TPtrC8((const TUint8*)KMediaName[k - KVolUp])); aText.Append(m); }
            else if (k == EStdKeyDevice1) aText.Append(TX("SK Kanan", "Right SK"));
            else if (!k) aText.Append(d);
            else if (k > 32 && k < 127) aText.Append(TChar(k));
            else aText.AppendFormat(TX("kode %d", "code %d"), k);
            return;
            }
        switch (aId)
            {
            case EResume: aText.Copy(TX("Lanjutkan game", "Resume game")); break;
            case ESave: aText.Format(TX("Simpan state (slot %d)", "Save state (slot %d)"), iSlot); break;
            case ELoad: aText.Format(TX("Muat state (slot %d)", "Load state (slot %d)"), iSlot);
                        if (!HasState()) aText.Append(TX(" - kosong", " - empty"));
                        break;
            case ESlot: aText.Format(TX("Slot state: %d", "State slot: %d"), iSlot); break;
            case EVideo: aText.Copy(_L("Video  >")); break;
            case EAudio: aText.Copy(_L("Audio  >")); break;
            case EVolPreset: aText.Copy(TX("Tingkat suara: ", "Sound level: "));
                aText.Append(gVol == 0 ? TX("Mati", "Off") : gVol == 10 ? TX("Kecil", "Low") : gVol == 25 ? TX("Sedang", "Medium") :
                             gVol == 50 ? TX("Tinggi", "High") : _L("Manual"));
                break;
            case EVol: aText.Format(_L("Volume: %d%%"), gVol); break;
            case EStretch: aText.Copy(gStretch ? _L("Time-stretch: ON") : _L("Time-stretch: OFF")); break;
            case EExit: aText.Copy(TX("Keluar ke daftar game", "Exit to game list")); break;
            case ESkip: if (gSkip) aText.Format(_L("Frameskip: %d"), gSkip);
                        else aText.Copy(TX("Frameskip: Mati", "Frameskip: Off"));
                        break;
            case EDrc: aText.Copy(gDrc ? _L("Dynarec: ON") : _L("Dynarec: OFF")); break;
            case EClock: { static const TInt c[] = { 0, 30, 40, 50, 70 };
                if (gClock) aText.Format(_L("CPU Clock PSX: %d%%"), c[gClock]);
                else aText.Copy(_L("CPU Clock PSX: Auto")); } break;
            case EOrient: aText.Copy(TX("Orientasi: ", "Orientation: "));
                aText.Append(gOrient == 0 ? _L("Auto") : gOrient == 1 ? TX("Potrait", "Portrait") : gOrient == 2 ? _L("Landscape") :
                             gOrient == 3 ? TX("Landscape terbalik", "Landscape flipped") : TX("Potrait terbalik", "Portrait flipped"));
                break;
            case EOrientKey: aText.Copy(gOrientKey ? TX("Tombol Orientasi *: ON", "Orientation key *: ON") : TX("Tombol Orientasi *: OFF", "Orientation key *: OFF")); break;
            case EMap: aText.Copy(TX("Mapping Tombol  >", "Key mapping  >")); break;
            case EModel: aText.Copy(gUser[15] ? _L("Model: ") : _L("Model: Auto "));
                aText.Append(IsQwerty() ? _L("E72") : _L("N95")); break;
            case ETurbo: aText.Copy(_L("Turbo & Hold >")); break;
            case ELang: aText.Copy(TX("Bahasa: Bahasa Indonesia", "Language: English")); break;
            case EMapReset: aText.Copy(TX("Kembalikan default", "Restore defaults")); break;
            case EAutoSkip: aText.Copy(gAutoSkip ? _L("Frameskip Auto: ON") : _L("Frameskip Auto: OFF")); break;
            case EInterlace: aText.Copy(gIlace ? _L("Interlace: ON") : _L("Interlace: OFF")); break;
            case ELight: aText.Copy(gNoLight ? TX("Pencahayaan 3D: OFF", "3D lighting: OFF") : TX("Pencahayaan 3D: ON", "3D lighting: ON")); break;
            case EBlend: aText.Copy(gNoBlend ? TX("Transparansi: OFF", "Transparency: OFF") : TX("Transparansi: ON", "Transparency: ON")); break;
            case EReverb: aText.Copy(gReverb ? _L("Reverb: ON") : _L("Reverb: OFF")); break;
            case EInterp: aText.Copy(gInterp ? TX("Interpolasi suara: ON", "Sound interpolation: ON") : TX("Interpolasi suara: OFF", "Sound interpolation: OFF")); break;
            case EFpsShow: aText.Copy(gFps ? TX("Tampilkan FPS: ON", "Show FPS: ON") : TX("Tampilkan FPS: OFF", "Show FPS: OFF")); break;
            case EShowBios: aText.Copy(gShowBios ? TX("Tampilkan BIOS: ON", "Show BIOS: ON") : TX("Tampilkan BIOS: OFF", "Show BIOS: OFF")); break;
            case EAspect: aText.Copy(gFull == 5 ? TX("Aspect Ratio: Potrait Crop Lebar", "Aspect Ratio: Portrait Wide Crop") : gFull == 4 ? TPtrC(_L("Aspect Ratio: Portrait Native Crop (1:1)")) : gFull == 3 ? TPtrC(_L("Aspect Ratio: 6:5 (240x200)")) : gFull == 1 ? TX("Aspect Ratio: Layar penuh", "Aspect Ratio: Full screen")
                                      : gFull == 2 ? TX("Aspect Ratio: 1:1 (240x240)", "Aspect Ratio: 1:1 (240x240)") : TX("Aspect Ratio: 4:3", "Aspect Ratio: 4:3")); break;
            default: aText.Copy(TX("<  Kembali", "<  Back")); break;
            }
        }
    void Mirror(TUint32* aBits)   // putar 180 derajat di tempat
        {
        for (TInt i = 0, j = gStride * gH - 1; i < j; i++, j--)
            { TUint32 t = aBits[i]; aBits[i] = aBits[j]; aBits[j] = t; }
        }
    // ---- gaya NGBA: kotak membulat anti-alias + skala mengikuti sisi pendek layar ----
    TInt SC(TInt v) const { return Max(1, v * Min(gW, gH) / 480); }
    static TUint32 Blend(TUint32 d, TUint32 s, TInt a)   // a = 0..256
        {
        return ((((s & 0xff00ff) * a + (d & 0xff00ff) * (256 - a)) >> 8) & 0xff00ff) |
               ((((s & 0x00ff00) * a + (d & 0x00ff00) * (256 - a)) >> 8) & 0x00ff00);
        }
    // aBits harus sudah dikunci. Hitungan pecahan hanya di keempat sudut.
    void Box(TUint32* aBits, const TRect& aR, TInt aRad, TUint32 aFill, TInt aFillA, TUint32 aEdge, TInt aEdgeA)
        {
        for (TInt y = Max(0, aR.iTl.iY); y < Min(gH, aR.iBr.iY); y++)
            {
            TInt ey = Min(y - aR.iTl.iY, aR.iBr.iY - 1 - y);
            for (TInt x = Max(0, aR.iTl.iX); x < Min(gW, aR.iBr.iX); x++)
                {
                TInt ex = Min(x - aR.iTl.iX, aR.iBr.iX - 1 - x);
                TInt cov = 256; TBool edge = ex == 0 || ey == 0;
                if (ex < aRad && ey < aRad)
                    {
                    TReal dx = aRad - ex - 0.5, dy = aRad - ey - 0.5, len;
                    Math::Sqrt(len, dx * dx + dy * dy);
                    TReal c = aRad - len + 0.5;
                    if (c <= 0) continue;
                    if (c < 1) cov = TInt(c * 256);
                    edge = len > aRad - 1;
                    }
                TUint32& p = aBits[y * gStride + x];
                p = edge && aEdgeA ? Blend(p, aEdge, aEdgeA * cov >> 8) : Blend(p, aFill, aFillA * cov >> 8);
                }
            }
        }
    TRect ItemRect(TInt i, TInt x, TInt y0, TInt pw, TInt colW, TInt rowh) const
        {
        if (iPage == 4 && i < 10)   // turbo di kiri, hold di kanan
            {
            TInt half = (pw - 8) / 2, cx = x + 4 + (i / 5) * half, cy = y0 + (i % 5) * rowh;
            return TRect(cx, cy, cx + half - 3, cy + rowh - 3);
            }
        if (iPage == 4) return TRect(x + 4, y0 + 5 * rowh, x + pw - 4, y0 + 6 * rowh - 3);
        if (iPage == 3 && (i == 0 || i == 17))
            {
            TInt l = (pw - 8) * 45 / 100, cx = x + 4 + (i ? l : 0);
            return TRect(cx, y0, cx + (i ? pw - 8 - l : l) - 3, y0 + rowh - 3);
            }
        if (iPage != 3)
            return TRect(x + 4, y0 + i * rowh, x + pw - 4, y0 + i * rowh + rowh - 3);
        TInt left = (pw - 8) * 45 / 100, cx = x + 4 + (i > 8 ? left : 0), cy = y0 + ((i - 1) % 8 + 1) * rowh;
        colW = i > 8 ? pw - 8 - left : left;
        return TRect(cx, cy, cx + colW - 3, cy + rowh - 3);
        }
    void RenderMenu()
        {
        TInt n = Count(), cols = iPage >= 3 ? 2 : 1, rows = iPage == 3 ? 9 : iPage == 4 ? 6 : n;
        TInt rowh = Min(gH / (rows + 2), Max(SC(46), 22));
        TInt total = rowh * rows, pw = gW * (iPage >= 3 ? 97 : 90) / 100, x = (gW - pw) / 2;
        TInt y0 = Max(SC(34) + 2, (gH - total - SC(78)) / 2 + SC(34));
        TInt colW = (pw - 8) / cols;
        if (iPage >= 3 && !iNote.Length()) iNote.Copy(TX("Pilih aksi, lalu tekan OK", "Pick an action, press OK"));
        TRect note;
        if (iNote.Length())
            {
            TInt w = Min(iFont->TextWidthInPixels(iNote) + 24, gW - 4);
            TInt ny = gH - Max(SC(42), 22);
            note = TRect((gW - w) / 2, ny, (gW + w) / 2, ny + 20);
            }
        iBmp->LockHeap();
        const TUint32* src = iBmp->DataAddress();
        TUint32* dst = iMenuBmp->DataAddress();
        TInt count = gStride * gH;
        for (TInt i = 0; i < count; i++)
            dst[i] = Blend(src[gFlip ? count - 1 - i : i] & 0xffffff, 0, 170);
        Box(dst, TRect(x, y0 - SC(34), x + pw, y0 + total + SC(10)), 6, 0x1C1E26, 256, 0x787882, 256);
        for (TInt i = 0; i < n; i++)
            {
            TBool sel = i == iSel, wait = iWait && IdAt(i) - 100 == iBtn;
            Box(dst, ItemRect(i, x, y0, pw, colW, rowh), 5,
                wait ? 0x965A28 : sel ? 0x3C5AAA : 0x2C2E3A, 256, sel ? 0xFFFFFF : 0x46485A, 256);
            }
        if (iNote.Length()) Box(dst, note, 6, iPage >= 3 ? 0x14161E : 0x246E3E, 244, 0xFFFFFF, 210);
        iBmp->UnlockHeap();
        CFbsBitGc& gc = *iMenuGc;      // teks digambar setelah kunci bitmap dilepas
        gc.UseFont(iFont);
        // tanpa kuas: DrawText berkotak tidak boleh mengisi latarnya (sisa kuas hitam dari MakeFps)
        gc.SetBrushStyle(CGraphicsContext::ENullBrush);
        gc.SetPenStyle(CGraphicsContext::ESolidPen);
        TInt asc = iFont->AscentInPixels();
        gc.SetPenColor(TRgb(200, 210, 255));
        const TDesC& title = iPage == 0 ? _L("Menu") : iPage == 1 ? _L("Video") : iPage == 2 ? _L("Audio") : iPage == 4 ? _L("Turbo  |  Hold") : TX("Atur tombol fisik", "Physical keys");
        gc.DrawText(title, TRect(x, y0 - SC(34) + 1, x + pw, y0 - 1), (SC(34) - 2 + asc) / 2 - 1, CGraphicsContext::ECenter);
        gc.SetPenColor(KRgbWhite);
        CFont* f = iPage >= 3 ? iTiny : iFont;   // dua kolom: huruf lebih kecil
        gc.UseFont(f);
        for (TInt i = 0; i < n; i++)
            {
            TBuf<48> t; Label(IdAt(i), t);
            TRect in(ItemRect(i, x, y0, pw, colW, rowh));
            in.iTl.iX += cols > 1 ? 4 : 10; in.iBr.iX -= 1;
            gc.DrawText(t, in, (in.Height() + f->AscentInPixels()) / 2 - 1, CGraphicsContext::ELeft);
            }
        gc.UseFont(iFont);
        if (iNote.Length()) gc.DrawText(iNote, note, (note.Height() + asc) / 2 - 1, CGraphicsContext::ECenter);
        gc.DiscardFont();
        if (gFlip) { iMenuBmp->LockHeap(); Mirror(iMenuBmp->DataAddress()); iMenuBmp->UnlockHeap(); }
        }
    TBool State(TBool aSave)
        {
        iCoeEnv->FsSession().MkDirAll(_L("E:\\PS1\\saves\\"));
        TBuf8<128> path(_L8("E:\\PS1\\saves\\"));
        for (TInt i = 0; i < iName.Length(); i++) path.Append(iName[i]);
        path.AppendFormat(_L8(".st%d"), iSlot);
        size_t n = retro_serialize_size();
        void* buf = User::Alloc(n);
        FILE* f = buf ? fopen((const char*)path.PtrZ(), aSave ? "wb" : "rb") : NULL;
        TBool ok = EFalse;
        if (f)
            {
            if (aSave) ok = retro_serialize(buf, n) && fwrite(buf, 1, n, f) == n;
            else { size_t got = fread(buf, 1, n, f); ok = got && retro_unserialize(buf, got); }
            fclose(f);
            }
        User::Free(buf);
        return ok;
        }
    void MakeFps()   // teks putih di atas hitam = peta ketebalan huruf (bitmap menu tak terpakai saat main)
        {   // baris 0-19: FPS, baris 20-39: volume
        CFbsBitGc& gc = *iMenuGc;
        gc.UseFont(iFont);
        gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
        gc.SetBrushColor(KRgbBlack); gc.SetPenStyle(CGraphicsContext::ENullPen);
        gc.DrawRect(TRect(0, 0, gW, 40));
        gc.SetPenStyle(CGraphicsContext::ESolidPen); gc.SetPenColor(KRgbWhite);
        TInt base = (20 + iFont->AscentInPixels()) / 2 - 1;
        TBuf<40> t;
        iFpsW = 0; iVolW = 0;
        if (gFps)
            {
            t.Format(TX("FPS %d  (gambar %d)", "FPS %d  (drawn %d)"), iShownFps, iShownDrawn);
            iFpsW = Min(iFont->TextWidthInPixels(t) + 12, gW - 8);
            gc.DrawText(t, TPoint(6, base));
            }
        if (iToast)
            {
            t.Format(_L("Vol %d%%"), gVol);
            iVolW = Min(iFont->TextWidthInPixels(t) + 12, gW - 8);
            gc.DrawText(t, TPoint(6, 20 + base));
            }
        gc.DiscardFont();
        }
    // iBmp sudah dikunci (gOut): latar hitam tembus pandang, huruf hijau
    void DrawTag(TInt aRow, TInt aX, TInt aW)   // aX = posisi kiri dilihat pemain
        {
        if (!aW) return;
        const TUint32* src = iMenuBmp->DataAddress() + aRow * gStride;
        TInt x0 = gFlip ? gW - aX - aW : aX, y0 = gFlip ? gH - 26 : 6;
        Box(gOut, TRect(x0, y0, x0 + aW, y0 + 20), 5, 0, 150, 0, 0);
        for (TInt y = 0; y < 20; y++)
            for (TInt x = 0; x < aW; x++)
                {
                TInt cov = (src[y * gStride + x] >> 8) & 0xff;
                if (!cov) continue;
                TInt dx = aX + x, dy = 6 + y;
                if (gFlip) { dx = gW - 1 - dx; dy = gH - 1 - dy; }
                TUint32& p = gOut[dy * gStride + dx];
                p = Blend(p, 0x78FF78, cov + (cov >> 7));
                }
        }
    void DrawFps()
        {
        // FPS di bidang hitam: bersihkan dulu agar tidak dobel (hanya bagian di luar gambar)
        TInt cw = 0;
        if (gOy >= 26) cw = Min(gW - 12, 220);   // bidang hitam atas/bawah
        else if (gOx > 6) cw = gOx - 6;          // bidang hitam kiri/kanan
        if (cw > 0)
            {
            TUint32* c = iBmp->DataAddress() + gStride * (gFlip ? gH - 26 : 6) + (gFlip ? gW - 6 - cw : 6);
            for (TInt y = 0; y < 20; y++, c += gStride) Mem::FillZ(c, cw * 4);
            }
        DrawTag(0, 6, iFpsW);                              // FPS: kiri atas
        if (iToast) DrawTag(20, gW - 6 - iVolW, iVolW);    // volume: kanan atas
        }
    void ClearVol()   // hapus kotak volume yang tertinggal di bidang hitam
        {
        if (!iVolW) return;
        iBmp->LockHeap();
        TUint32* p = iBmp->DataAddress() + gStride * (gFlip ? gH - 26 : 6) + (gFlip ? 6 : gW - 6 - iVolW);
        for (TInt y = 0; y < 20; y++, p += gStride) Mem::FillZ(p, iVolW * 4);
        iBmp->UnlockHeap();
        iVolW = 0;
        }
    static TInt Step(TAny* aSelf)
        {
        CGame* g = static_cast<CGame*>(aSelf);
        if (g->iQuit) { TCallBack cb = g->iDoneCb; cb.CallBack(); return 0; }
        if (g->iMenu) return 0;   // objek ini dihapus
        // jaga kecepatan asli PSX: tunggu bila emulasi terlalu cepat
        TUint32 now = User::NTickCount();
        g->iDueUs -= TInt(now - g->iLastMs) * 1000;
        g->iLastMs = now;
        if (g->iDueUs < -100000) g->iDueUs = 0;   // tertinggal jauh (menu/lambat): jangan dikejar
        if (g->iDueUs > 1000) User::After(g->iDueUs);
        g->iDueUs += g->iFrameUs;
        g->iBmp->LockHeap(); gOut = g->iBmp->DataAddress();
        TBool trace = g->iFrames < 3;   // hanya 3 frame pertama
        if (trace) Log(_L8("frame: run"));
        User::SetExceptionHandler(CrashHandler, 0xffffffff);
        { TMeter meter(gTRun); gStage = 1; retro_run(); gStage = 0; }
        if (trace) { Log(_L8("frame: ok")); g->iFrames++; }
        g->iCount++;
        TUint32 span = User::NTickCount() - g->iStatMs;   // tick S60v3 = 1 ms
        if (span >= 1000)
            {
            g->iShownFps = TInt((g->iCount * 1000 + span / 2) / span);
            g->iShownDrawn = TInt((gDrawn * 1000 + span / 2) / span);
            {
            static TUint32 ms, frames, drawn;
            ms += span; frames += g->iCount; drawn += gDrawn;
            if (ms >= 5000)
                {
                if (ms < 7000)   // lewati jendela yang terpotong menu
                    {
                    TInt emu = Max(0, TInt(gTRun) - TInt(gTVideo) - TInt(gTAudio));
                    TBuf8<160> l;
                    l.Format(_L8("perf: fps %d gambar %d skip %d drc %d | ms/detik: emu+gpu %d video %d suara %d layar %d"),
                        TInt(frames * 1000 / ms), TInt(drawn * 1000 / ms), gSkip, TInt(gDrc),
                        TInt(emu * 1000 / TInt(ms)), TInt(gTVideo * 1000 / ms), TInt(gTAudio * 1000 / ms), TInt(gTDraw * 1000 / ms));
                    Log(l);
                    const TUint32 win = User::FastCounter() - gWinFrom;
                    l.Format(_L8("gpu: %d%% | interlace %d cahaya %d transparansi %d clock %d"),
                        TInt(win >= 100 ? gGpuSum / (win / 100) : 0), TInt(gIlace), TInt(!gNoLight), TInt(!gNoBlend), gClock);
                    Log(l);
                    }
                gGpuSum = 0; gWinFrom = User::FastCounter();
                ms = frames = drawn = 0; gTRun = gTVideo = gTAudio = gTDraw = 0;
                }
            }
            g->iCount = 0; gDrawn = 0; g->iStatMs += span;
            g->iRemake = ETrue;
            if (gAutoSkip)   // di bawah 90% kecepatan asli: lewati lebih banyak frame
                {
                TInt target = 1000000 / g->iFrameUs, old = gSkip;
                if (g->iShownFps * 10 < target * 9) gSkip = Min(2, gSkip + 1);   // lebih dari 2 terlalu patah-patah
                else if (g->iShownFps * 100 >= target * 98) gSkip = Max(0, gSkip - 1);
                if (gSkip != old) gChanged = ETrue;
                }
            }
        g->iBmp->UnlockHeap();
        TBool fresh = gSeq != g->iLastDrawn; g->iLastDrawn = gSeq;
        TBool cleared = EFalse;
        if (g->iToast && User::NTickCount() - g->iToastMs > 1500)
            {
            g->iToast = EFalse; g->iRemake = ETrue;
            g->ClearVol(); cleared = ETrue;
            }
        if ((gFps || g->iToast) && fresh)
            {
            // menggambar teks harus di luar LockHeap
            if (g->iRemake) { g->iRemake = EFalse; g->MakeFps(); }
            g->iBmp->LockHeap(); gOut = g->iBmp->DataAddress();
            g->DrawFps();
            g->iBmp->UnlockHeap();
            }
        User::ResetInactivityTime();
        if (fresh || cleared)   // frame yang di-skip tidak perlu digambar ulang ke layar
            {
            TMeter meter(gTDraw);
            g->DrawNow();
            g->iCoeEnv->WsSession().Flush();
            g->iCoeEnv->WsSession().ResourceCount();   // panggilan sinkron: tunggu window server sebelum bitmap ditimpa
            }
        return 1;
        }
    void Draw(const TRect&) const
        {
        SystemGc().BitBlt(TPoint(0, 0), iMenu ? iMenuBmp : iBmp);
        }
    CFbsBitmap* iBmp; CIdle* iIdle; TCallBack iDoneCb; TBool iQuit, iInit, iLoaded, iMenu, iArmed; TInt iSel, iPage, iSlot, iFrameUs, iDueUs; TUint32 iLastMs;
    CFbsBitmap* iMenuBmp; CFbsBitmapDevice* iMenuDev; CFbsBitGc* iMenuGc; CFont* iFont; CFont* iTiny;
    TBuf<80> iName; TBuf<40> iNote; TInt iFrames; TBool iWait; TInt iBtn, iCount, iShownFps, iShownDrawn, iFpsW, iVolW; TBool iRemake; TInt iPick, iSkipKey; TBool iToast; TUint32 iToastMs; TInt32 iCap[64]; TInt iCaps; TInt iLastDrawn; TUint32 iStatMs;
    };
