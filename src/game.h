// Layar game: host libretro tanpa Qt. Tahap 2: gambar + tombol fisik (belum ada suara).
#include <stdint.h>
#include <string.h>
#include "libretro.h"

static TUint32* gOut; static TInt gStride, gW, gH; static TBool gFlip; static TUint32 gPad; static TBool gXrgb;
static bool EnvCb(unsigned cmd, void* data)
    {
    switch (cmd)
        {
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: gXrgb = *(int*)data == RETRO_PIXEL_FORMAT_XRGB8888; return true;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char**)data = "E:\\PS1\\bios"; return true;
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data = "E:\\PS1\\saves"; return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE:
            {
            retro_variable* v = (retro_variable*)data;
            v->value = NULL;
            if (!strcmp(v->key, "pcsx_rearmed_drc")) v->value = "disabled";
            else if (!strcmp(v->key, "pcsx_rearmed_frameskip_type")) v->value = "fixed_interval";
            else if (!strcmp(v->key, "pcsx_rearmed_frameskip_interval")) v->value = "2";
            return v->value != NULL;
            }
        default: return false;
        }
    }
static void VideoCb(const void* d, unsigned w, unsigned h, size_t pitch)
    {
    if (!d || !gOut || !w || !h) return;
    TInt dw = gW, dh = gW * 3 / 4;              // pas 4:3 di layar
    if (dh > gH) { dh = gH; dw = gH * 4 / 3; }
    TInt ox = (gW - dw) / 2, oy = (gH - dh) / 2, du = (w << 16) / dw;
    for (TInt y = 0; y < dh; y++)
        {
        const TUint8* row = (const TUint8*)d + (y * h / dh) * pitch;
        TInt step = gFlip ? -1 : 1;
        TUint32* p = gOut + (gFlip ? (gH - 1 - oy - y) * gStride + gW - 1 - ox : (oy + y) * gStride + ox);
        TUint32 u = 0;
        for (TInt x = 0; x < dw; x++, p += step, u += du)
            {
            if (gXrgb) { *p = ((const TUint32*)row)[u >> 16]; continue; }
            TUint32 c = ((const TUint16*)row)[u >> 16];
            *p = ((c & 0xF800) << 8) | ((c & 0x07E0) << 5) | ((c & 0x001F) << 3);
            }
        }
    }
static void AudioCb(int16_t, int16_t) {}
static size_t AudioBatchCb(const int16_t*, size_t n) { return n; }
static void PollCb() {}
static int16_t InputCb(unsigned port, unsigned dev, unsigned, unsigned id)
    { return (!port && dev == RETRO_DEVICE_JOYPAD && id < 16) ? (gPad >> id) & 1 : 0; }

class CGame : public CCoeControl
    {
public:
    void ConstructL(const TRect& aRect, const TDesC& aPath, TBool aFlip, TCallBack aDone)
        {
        iDoneCb = aDone; gFlip = aFlip; gPad = 0; gXrgb = EFalse;
        CreateWindowL(); SetRect(aRect);
        iBmp = new (ELeave) CFbsBitmap;
        User::LeaveIfError(iBmp->Create(Size(), EColor16MU));
        gW = Size().iWidth; gH = Size().iHeight;
        gStride = CFbsBitmap::ScanLineLength(gW, EColor16MU) / 4;
        iBmp->LockHeap(); memset(iBmp->DataAddress(), 0, gStride * gH * 4); iBmp->UnlockHeap();
        TBuf8<KMaxFileName + 1> path;
        for (TInt i = 0; i < aPath.Length(); i++) path.Append(aPath[i]);   // nama ASCII
        retro_set_environment(EnvCb); retro_set_video_refresh(VideoCb);
        retro_set_audio_sample(AudioCb); retro_set_audio_sample_batch(AudioBatchCb);
        retro_set_input_poll(PollCb); retro_set_input_state(InputCb);
        retro_init(); iInit = ETrue;
        retro_game_info gi = { (const char*)path.PtrZ(), NULL, 0, NULL };
        if (!retro_load_game(&gi)) User::Leave(KErrCorrupt);
        iLoaded = ETrue;
        ActivateL();
        iIdle = CIdle::NewL(CActive::EPriorityIdle);
        iIdle->Start(TCallBack(Step, this));
        }
    ~CGame()
        {
        delete iIdle;
        if (iLoaded) retro_unload_game();
        if (iInit) retro_deinit();
        gOut = NULL; delete iBmp;
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
        {
        TInt s = aKey.iScanCode;
        if (aType == EEventKeyDown && (s == EStdKeyBackspace || s == EStdKeyDevice0 || s == EStdKeyDevice1))
            { iQuit = ETrue; return EKeyWasConsumed; }
        static const TInt map[][2] = {
            {EStdKeyUpArrow,4},{EStdKeyDownArrow,5},{EStdKeyLeftArrow,6},{EStdKeyRightArrow,7},
            {EStdKeyDevice3,0},{EStdKeyEnter,0},{'L',0},{'Z',0},{'8',0},{'P',8},{'X',8},{'9',8},
            {'K',1},{'A',1},{'7',1},{'O',9},{'S',9},{'5',9},{'U',10},{'Q',10},{'4',10},
            {'J',12},{'1',12},{'I',11},{'W',11},{'6',11},{'M',13},{'2',13},{'3',13},
            {EStdKeySpace,3},{'0',3},{EStdKeyLeftShift,2},{EStdKeyRightShift,2},{EStdKeyHash,2}};
        for (TUint i = 0; i < sizeof(map) / sizeof(map[0]); i++)
            if (map[i][0] == s)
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
    static TInt Step(TAny* aSelf)
        {
        CGame* g = static_cast<CGame*>(aSelf);
        if (g->iQuit) { TCallBack cb = g->iDoneCb; cb.CallBack(); return 0; }   // objek ini dihapus
        g->iBmp->LockHeap(); gOut = g->iBmp->DataAddress();
        retro_run();
        g->iBmp->UnlockHeap();
        User::ResetInactivityTime();
        g->DrawNow();
        g->iCoeEnv->WsSession().Flush();
        return 1;
        }
    void Draw(const TRect&) const { SystemGc().BitBlt(TPoint(0, 0), iBmp); }
    CFbsBitmap* iBmp; CIdle* iIdle; TCallBack iDoneCb; TBool iQuit, iInit, iLoaded;
    };
