// NPSX native S60v3 FP1/FP2 (tanpa Qt) - tahap 1: layar library cover-flow.
// Tata letak dan warna disalin dari coverflow.cpp.
#include <eikstart.h>
#include <eikenv.h>
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>
#include <aknutils.h>
#include <aknnotewrappers.h>
#include <coecntrl.h>
#include <fbs.h>
#include <bitdev.h>
#include <bitstd.h>
#include <f32file.h>
#include <imageconversion.h>

const TUid KUidNpsx = { 0xE6A7C921 };
const TInt KArt = 128;

struct TGame { TFileName iPath; TBuf<80> iTitle; TUint32 iArt[KArt * KArt]; };

class CWaiter : public CActive
    {
public:
    CWaiter() : CActive(EPriorityStandard) { CActiveScheduler::Add(this); }
    ~CWaiter() { Cancel(); }
    TInt Wait() { SetActive(); iWait.Start(); return iStatus.Int(); }
private:
    void RunL() { iWait.AsyncStop(); }
    void DoCancel() {}
    CActiveSchedulerWait iWait;
    };

static TUint32 Mix(TUint32 d, TUint32 s, TInt a)   // a = 0..256
    {
    TUint32 rb = (((s & 0xff00ff) * a + (d & 0xff00ff) * (256 - a)) >> 8) & 0xff00ff;
    TUint32 g  = (((s & 0x00ff00) * a + (d & 0x00ff00) * (256 - a)) >> 8) & 0x00ff00;
    return rb | g;
    }

static CFbsBitmap* NewBitmapLC(const TSize& aSize)
    {
    CFbsBitmap* b = new (ELeave) CFbsBitmap;
    CleanupStack::PushL(b);
    User::LeaveIfError(b->Create(aSize, EColor16MU));
    return b;
    }

// Ambil isi bitmap ke iArt 128x128 (diregang persegi, sama seperti aslinya)
static void Resample(CFbsBitmap& aBmp, TUint32* aOut)
    {
    TSize s = aBmp.SizeInPixels();
    TInt stride = CFbsBitmap::ScanLineLength(s.iWidth, EColor16MU) / 4;
    aBmp.LockHeap();
    const TUint32* src = aBmp.DataAddress();
    for (TInt y = 0; y < KArt; y++)
        for (TInt x = 0; x < KArt; x++)
            aOut[y * KArt + x] = src[(y * s.iHeight / KArt) * stride + x * s.iWidth / KArt];
    aBmp.UnlockHeap();
    }

static void LoadCoverL(RFs& aFs, const TDesC& aFile, TUint32* aOut)
    {
    CImageDecoder* dec = CImageDecoder::FileNewL(aFs, aFile);
    CleanupStack::PushL(dec);
    TSize s = dec->FrameInfo(0).iOverallSizeInPixels;
    TInt n = 0;
    while (n < 3 && (s.iWidth >> (n + 1)) >= KArt && (s.iHeight >> (n + 1)) >= KArt) n++;
    TSize t((s.iWidth + (1 << n) - 1) >> n, (s.iHeight + (1 << n) - 1) >> n);
    CFbsBitmap* bmp = NewBitmapLC(t);
    CWaiter* w = new (ELeave) CWaiter;
    CleanupStack::PushL(w);
    dec->Convert(&w->iStatus, *bmp);
    User::LeaveIfError(w->Wait());
    Resample(*bmp, aOut);
    CleanupStack::PopAndDestroy(3, dec);
    }

class CFlow : public CCoeControl
    {
public:
    void ConstructL(const TRect& aRect)
        {
        CreateWindowL();
        iTick = CPeriodic::NewL(CActive::EPriorityStandard);
        CWsScreenDevice* d = iCoeEnv->ScreenDevice();
        TFontSpec f1(_L("Nokia Sans S60"), 19);
        User::LeaveIfError(d->GetNearestFontToDesignHeightInPixels(iSmall, f1));
        TFontSpec f2(_L("Nokia Sans S60"), 27);
        f2.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
        User::LeaveIfError(d->GetNearestFontToDesignHeightInPixels(iBig, f2));
        SetRect(aRect);
        ActivateL();
        }
    ~CFlow()
        {
        delete iTick; delete iGc; delete iDev; delete iBack;
        iGames.ResetAndDestroy();
        if (iSmall) iCoeEnv->ScreenDevice()->ReleaseFont(iSmall);
        if (iBig) iCoeEnv->ScreenDevice()->ReleaseFont(iBig);
        }
    void ScanL()
        {
        RFs& fs = iCoeEnv->FsSession();
        _LIT(KE, "E:\\PS1\\"); _LIT(KF, "F:\\PS1\\"); _LIT(KC, "C:\\Data\\PS1\\");
        ScanDirL(fs, KE); ScanDirL(fs, KF); ScanDirL(fs, KC);
        Render();
        }
    void SizeChanged()
        {
        delete iGc; iGc = NULL; delete iDev; iDev = NULL; delete iBack; iBack = NULL;
        iBack = new CFbsBitmap;
        if (!iBack || iBack->Create(Size(), EColor16MU) != KErrNone) { delete iBack; iBack = NULL; return; }
        TRAPD(err, iDev = CFbsBitmapDevice::NewL(iBack));
        if (err != KErrNone || iDev->CreateContext(iGc) != KErrNone) return;
        Render();
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
        {
        if (aType != EEventKey) return EKeyWasNotConsumed;
        TInt n = iGames.Count();
        switch (aKey.iCode)
            {
            case EKeyLeftArrow:  Go(iTarget - 1); break;
            case EKeyRightArrow: Go(iTarget + 1); break;
            case EKeyDevice3: case EKeyEnter:
                if (n)
                    {
                    CAknInformationNote* note = new (ELeave) CAknInformationNote;
                    note->ExecuteLD(_L("Layar game belum diporting"));
                    }
                break;
            case EKeyBackspace: case EKeyEscape: case EKeyDevice1:
                User::Exit(0); break;
            case '*':   // Auto -> Potret -> Landscape
                {
                iOrient = (iOrient + 1) % 3;
                static_cast<CAknAppUi*>(CEikonEnv::Static()->EikAppUi())->SetOrientationL(
                    iOrient == 1 ? CAknAppUiBase::EAppUiOrientationPortrait :
                    iOrient == 2 ? CAknAppUiBase::EAppUiOrientationLandscape :
                                   CAknAppUiBase::EAppUiOrientationUnspecified);
                break;
                }
            default: return EKeyWasNotConsumed;
            }
        return EKeyWasConsumed;
        }
private:
    void ScanDirL(RFs& aFs, const TDesC& aDir)
        {
        CDir* list = NULL;
        if (aFs.GetDir(aDir, KEntryAttNormal, ESortByName, list) != KErrNone) return;
        CleanupStack::PushL(list);
        for (TInt i = 0; i < list->Count(); i++)
            {
            const TDesC& name = (*list)[i].iName;
            TParsePtrC p(name);
            TPtrC ext = p.Ext();
            if (ext.CompareF(_L(".cue")) && ext.CompareF(_L(".iso")) && ext.CompareF(_L(".img")) &&
                ext.CompareF(_L(".chd")) && ext.CompareF(_L(".pbp")) && ext.CompareF(_L(".bin"))) continue;
            TFileName base(aDir); base.Append(p.Name());
            if (!ext.CompareF(_L(".bin")))
                {
                TFileName cue(base); cue.Append(_L(".cue"));
                TEntry e;
                if (aFs.Entry(cue, e) == KErrNone) continue;
                }
            TGame* g = new (ELeave) TGame;
            CleanupStack::PushL(g);
            g->iPath = aDir; g->iPath.Append(name);
            g->iTitle = p.Name().Left(80);
            TBool ok = EFalse;
            const TText* const exts[] = { _S(".jpg"), _S(".png"), _S(".jpeg") };
            for (TInt k = 0; k < 3 && !ok; k++)
                {
                TFileName c(base); c.Append(TPtrC(exts[k]));
                TRAPD(err, LoadCoverL(aFs, c, g->iArt));
                ok = (err == KErrNone);
                }
            if (!ok) PlaceholderL(*g);
            iGames.AppendL(g);
            CleanupStack::Pop(g);
            }
        CleanupStack::PopAndDestroy(list);
        }
    void PlaceholderL(TGame& aGame)
        {
        CFbsBitmap* b = NewBitmapLC(TSize(KArt, KArt));
        CFbsBitmapDevice* d = CFbsBitmapDevice::NewL(b);
        CleanupStack::PushL(d);
        CFbsBitGc* gc = NULL;
        User::LeaveIfError(d->CreateContext(gc));
        gc->SetBrushStyle(CGraphicsContext::ESolidBrush);
        gc->SetBrushColor(TRgb(30, 60, 90));
        gc->Clear();
        gc->UseFont(iSmall);
        gc->SetPenColor(KRgbWhite);
        gc->DrawText(aGame.iTitle, TRect(4, 0, KArt - 4, KArt), KArt / 2 + 6, CGraphicsContext::ECenter);
        gc->DiscardFont();
        delete gc;
        Resample(*b, aGame.iArt);
        CleanupStack::PopAndDestroy(2, b);
        }
    void Go(TReal aTo)
        {
        iTarget = Max(0.0, Min(aTo, TReal(iGames.Count() - 1)));
        if (!iTick->IsActive()) iTick->Start(33000, 33000, TCallBack(Tick, this));
        }
    static TInt Tick(TAny* aSelf)
        {
        CFlow& s = *static_cast<CFlow*>(aSelf);
        TReal d = s.iTarget - s.iPos;
        if (Abs(d) < 0.01) { s.iPos = s.iTarget; s.iTick->Cancel(); }
        else s.iPos += d * 0.3;
        s.Render();
        return 1;
        }
    // Kotak berskala dengan alpha. aArt==NULL: warna polos. aMirror: pantulan 18% bawah.
    void Blit(const TRect& aR, const TUint32* aArt, TUint32 aColor, TInt aAlpha, TBool aMirror)
        {
        TSize s = iBack->SizeInPixels();
        TInt stride = CFbsBitmap::ScanLineLength(s.iWidth, EColor16MU) / 4;
        TInt w = aR.Width(), h = aR.Height();
        if (w <= 0 || h <= 0) return;
        iBack->LockHeap();
        TUint32* dst = iBack->DataAddress();
        for (TInt y = Max(0, aR.iTl.iY); y < Min(s.iHeight, aR.iBr.iY); y++)
            {
            TInt v = (y - aR.iTl.iY) * KArt / h;
            if (aMirror) v = KArt - 1 - v * 18 / 100;
            for (TInt x = Max(0, aR.iTl.iX); x < Min(s.iWidth, aR.iBr.iX); x++)
                {
                TUint32 c = aArt ? aArt[v * KArt + (x - aR.iTl.iX) * KArt / w] : aColor;
                TUint32& p = dst[y * stride + x];
                p = Mix(p, c, aAlpha);
                }
            }
        iBack->UnlockHeap();
        }
    void Text(const CFont* aFont, const TDesC& aText, TInt aTop, TInt aHeight, TRgb aColor)
        {
        TInt w = Size().iWidth - 32;
        TBuf<81> t(aText);
        TInt fit = aFont->TextCount(t, w);
        if (fit < t.Length() && fit > 1) { t.SetLength(fit - 1); t.Append(TChar(0x2026)); }
        iGc->UseFont(aFont);
        iGc->SetPenColor(aColor);
        iGc->DrawText(t, TRect(16, aTop, 16 + w, aTop + aHeight),
                      (aHeight + aFont->AscentInPixels()) / 2, CGraphicsContext::ECenter);
        iGc->DiscardFont();
        }
    void Render()
        {
        if (!iBack || !iGc) return;
        TInt W = Size().iWidth, H = Size().iHeight, n = iGames.Count();
        iGc->SetBrushStyle(CGraphicsContext::ESolidBrush);
        iGc->SetBrushColor(KRgbBlack);
        iGc->Clear();

        // Tombol keluar di pojok kanan bawah
        TRect er(TPoint(W - 72, H - 62), TSize(64, 54));
        Blit(er, NULL, 0xffffff, 28, EFalse);
        iGc->SetBrushStyle(CGraphicsContext::ENullBrush);
        iGc->SetPenColor(TRgb(110, 110, 110));
        iGc->DrawRoundRect(er, TSize(10, 10));
        TPoint c = er.Center();
        iGc->SetPenColor(KRgbWhite);
        iGc->SetPenSize(TSize(3, 3));
        iGc->DrawLine(c + TPoint(-11, 11), c + TPoint(11, -11));
        iGc->DrawLine(c + TPoint(-1, -11), c + TPoint(11, -11));
        iGc->DrawLine(c + TPoint(11, -11), c + TPoint(11, 1));
        iGc->SetPenSize(TSize(1, 1));

        if (!n)
            {
            Text(iSmall, _L("Tidak ada game."), H / 2 - 24, 24, KRgbWhite);
            Text(iSmall, _L("Taruh game di E:\\PS1\\"), H / 2, 24, KRgbWhite);
            }
        else
            {
            TInt idx = Max(0, Min(TInt(iTarget + 0.5), n - 1));
            TInt mid = Max(0, Min(TInt(iPos + 0.5), n - 1));
            Text(iSmall, _L("NPSX"), 12, 24, TRgb(220, 220, 220));
            Text(iBig, iGames[idx]->iTitle, 38, 36, KRgbWhite);
            TInt cs = Min(H * 67 / 100, W / 2);
            TInt cx = W / 2, cy = Max(H * 54 / 100, 80 + cs / 2);
            // urutan gambar: kiri jauh, kanan jauh, lalu tengah
            for (TInt i = Max(0, mid - 3); i < mid; i++) Cover(i, cs, cx, cy);
            for (TInt j = Min(n - 1, mid + 3); j >= mid; j--) Cover(j, cs, cx, cy);
            }

        TReal ratio = n > 1 ? iPos / (n - 1) : 0.5;
        TRect pill(TPoint((W - 160) / 2 + TInt(108 * ratio), H - 16), TSize(52, 9));
        Blit(pill, NULL, 0x6e87a0, 140, EFalse);
        iGc->SetPenColor(TRgb(99, 110, 121));
        iGc->DrawRoundRect(pill, TSize(4, 4));
        DrawNow();
        }
    void Cover(TInt i, TInt cs, TInt cx, TInt cy)
        {
        TReal off = i - iPos, a = Abs(off);
        TReal op = 1.0 - 0.36 * a;
        if (op <= 0.01) return;
        TInt w = TInt(cs * (0.34 + 0.66 / (1.0 + 0.65 * a)));
        TInt dx = TInt(cs * 0.41 * a / (1.0 + 0.16 * a));
        TInt x = cx + (off < 0 ? -dx : dx);
        TRect r(TPoint(x - w / 2, cy - w / 2), TSize(w, w));
        Blit(r, iGames[i]->iArt, 0, TInt(op * 256), EFalse);
        if (a <= 2.3)
            {
            TRect rr(TPoint(r.iTl.iX, r.iBr.iY + 2), TSize(w, w * 18 / 100));
            Blit(rr, iGames[i]->iArt, 0, TInt(Max(0.04, 0.24 - 0.08 * a) * op * 256), ETrue);
            }
        }
    void Draw(const TRect&) const
        {
        if (iBack) SystemGc().BitBlt(TPoint(0, 0), iBack);
        }
    CFbsBitmap* iBack; CFbsBitmapDevice* iDev; CFbsBitGc* iGc;
    CFont* iSmall; CFont* iBig; CPeriodic* iTick;
    RPointerArray<TGame> iGames;
    TReal iPos, iTarget; TInt iOrient;
    };

class CNpsxUi : public CAknAppUi
    {
public:
    void ConstructL()
        {
        BaseConstructL(EAknEnableSkin);
        iFlow = new (ELeave) CFlow;
        iFlow->SetMopParent(this);
        iFlow->ConstructL(Screen());
        AddToStackL(iFlow);
        iFlow->ScanL();
        }
    ~CNpsxUi() { if (iFlow) { RemoveFromStack(iFlow); delete iFlow; } }
    void HandleResourceChangeL(TInt aType)
        {
        CAknAppUi::HandleResourceChangeL(aType);
        if (aType == KEikDynamicLayoutVariantSwitch && iFlow) iFlow->SetRect(Screen());
        }
    void HandleCommandL(TInt aCommand) { if (aCommand == EEikCmdExit) Exit(); }
private:
    static TRect Screen()
        {
        TRect r;
        AknLayoutUtils::LayoutMetricsRect(AknLayoutUtils::EScreen, r);
        return r;
        }
    CFlow* iFlow;
    };

class CNpsxDoc : public CAknDocument
    {
public:
    CNpsxDoc(CEikApplication& a) : CAknDocument(a) {}
    CEikAppUi* CreateAppUiL() { return new (ELeave) CNpsxUi; }
    };
class CNpsxApp : public CAknApplication
    {
    TUid AppDllUid() const { return KUidNpsx; }
    CApaDocument* CreateDocumentL() { return new (ELeave) CNpsxDoc(*this); }
    };
static CApaApplication* NewApp() { return new CNpsxApp; }
GLDEF_C TInt E32Main() { return EikStart::RunApplication(NewApp); }
