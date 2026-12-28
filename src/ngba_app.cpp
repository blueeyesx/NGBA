// NGBA - aplikasi Symbian native (S60 3rd Edition FP1/FP2), tanpa Qt.
#include <stdio.h>
#include "ngba_app.h"
#include <aknnotedialog.h>
#include <eikstart.h>
#include <eikenv.h>
#include <eikappui.h>
#include <e32keys.h>
#include <e32std.h>
#include <coemain.h>
#include <w32std.h>
#include <remconcoreapitarget.h>
#include <remconcoreapitargetobserver.h>
#include <remconinterfaceselector.h>
#include <imageconversion.h>
#include <stdlib.h>
#include <string.h>

// ---------------- log otomatis ----------------
// E:\GBA\log\ngba.log (cadangan C:\Data\NGBA\log\ bila E: tidak bisa ditulis). Log sesi lalu: ngba_lama.log.
static RFs gLogFs;
static RFile gLogFile;
static TBool gLogOpen = EFalse;
static TBool gLogOn = ETrue;          // ETrue sampai pengaturan dibaca
extern "C" void ngba_log_enable(int on) { gLogOn = on ? ETrue : EFalse; }
static void WriteLog(const TDesC8& aLine, TBool aReset = EFalse) {
    if (!gLogOn) return;
    if (!gLogOpen) {
        if (gLogFs.Connect() != KErrNone) return;
        for (TInt d = 0; d < 2 && !gLogOpen; ++d) {
            TFileName dir; if (d == 0) dir.Copy(_L("E:\\GBA\\log\\")); else dir.Copy(_L("C:\\Data\\NGBA\\log\\"));
            gLogFs.MkDirAll(dir);
            TFileName file(dir); file.Append(_L("ngba.log"));
            if (aReset) { TFileName old(dir); old.Append(_L("ngba_lama.log")); gLogFs.Delete(old); gLogFs.Rename(file, old); }
            TInt err = gLogFile.Open(gLogFs, file, EFileWrite | EFileShareReadersOrWriters);
            if (err != KErrNone) err = gLogFile.Create(gLogFs, file, EFileWrite | EFileShareReadersOrWriters);
            if (err != KErrNone) continue;
            TInt pos = 0; gLogFile.Seek(ESeekEnd, pos);
            gLogOpen = ETrue;
        }
        if (!gLogOpen) { gLogFs.Close(); return; }
    }
    gLogFile.Write(aLine); _LIT8(KEol, "\r\n"); gLogFile.Write(KEol);
}
static void LogPath(const char* aTag, const TDesC& aPath, TInt aA = 0, TInt aB = 0, TInt aC = 0) {
    TBuf8<360> l; l.Copy(TPtrC8((const TUint8*)aTag));
    TBuf8<260> p; p.Copy(aPath.Left(260)); l.Append(p);
    _LIT8(KNum, " [%d %d %d]"); l.AppendFormat(KNum, aA, aB, aC);
    WriteLog(l);
}

extern "C" void ngba_trace(const char* s) { WriteLog(TPtrC8((const TUint8*)s)); }

// Dynarec gpSP: sediakan memori kode (RChunk yang boleh dieksekusi), sisanya diurus core.
static void JitSyncCache(void* a, void* b) { User::IMB_Range(a, b); }
static RChunk gJit;
static TBool gJitOpen = EFalse;
extern "C" unsigned ngba_jit_size(void);
extern "C" void ngba_set_jit_cache(int mb);
extern "C" void ngba_jit_attach(void* base, void (*sync)(void*, void*));
extern "C" void ngba_jit_detach(void);
// Chunk dibuat sekali per sesi lalu dipakai ulang: ukurannya tidak pernah diganti saat aplikasi berjalan.
static TInt gJitMb = 0;
extern "C" void ngba_jit_stop(void) { ngba_jit_detach(); }
extern "C" int ngba_jit_start(void) {
    if (!gJitOpen) {
        TInt size = (TInt)ngba_jit_size();
        if (gJit.CreateLocalCode(size, size) != KErrNone) {   // memori kurang: coba 2 MB
            ngba_set_jit_cache(2); size = (TInt)ngba_jit_size();
            if (gJit.CreateLocalCode(size, size) != KErrNone) return 0;
        }
        gJitOpen = ETrue; gJitMb = size >> 20;
    }
    ngba_set_jit_cache(gJitMb);
    ngba_jit_attach(gJit.Base(), JitSyncCache);
    return 1;
}

// ---------------- log startup (diagnosa) ----------------
// Menulis ke C:\Data\NGBA\boot.txt. Tidak butuh cleanup stack, aman dipanggil dari E32Main.
static void BootLog(const char* aStep, TBool aReset = EFalse) {
    WriteLog(TPtrC8((const TUint8*)aStep), aReset);
    if (!gLogOn) return;
    RFs fs; if (fs.Connect() != KErrNone) return;
    _LIT(KDir, "C:\\Data\\NGBA\\");
    _LIT(KFile, "C:\\Data\\NGBA\\boot.txt");
    fs.MkDirAll(KDir);
    RFile f;
    TInt err = aReset ? KErrNotFound : f.Open(fs, KFile, EFileWrite);
    if (err != KErrNone) err = f.Replace(fs, KFile, EFileWrite);
    if (err == KErrNone) {
        TInt pos = 0; f.Seek(ESeekEnd, pos);
        f.Write(TPtrC8((const TUint8*)aStep));
        _LIT8(KEol, "\r\n"); f.Write(KEol);
        f.Flush(); f.Close();
    }
    fs.Close();
}

// ---------------- timer ----------------
class CTicker : public CTimer {
public:
    static CTicker* NewL(CNgbaView* aView) { CTicker* t = new (ELeave) CTicker(aView); CleanupStack::PushL(t); t->ConstructL(); CleanupStack::Pop(t); return t; }
    void Schedule(TInt aMs) { Cancel(); if (aMs > 0) HighRes(TTimeIntervalMicroSeconds32(aMs * 1000)); }
private:
    CTicker(CNgbaView* aView) : CTimer(CActive::EPriorityLow), iView(aView) { CActiveScheduler::Add(this); }
    void RunL() { iView->OnTick(); }
    CNgbaView* iView;
};

// ---------------- CNgbaView ----------------
CNgbaView* CNgbaView::NewL(const TRect& aRect) {
    CNgbaView* v = new (ELeave) CNgbaView(); CleanupStack::PushL(v); v->ConstructL(aRect); CleanupStack::Pop(v); return v;
}

void CNgbaView::ConstructL(const TRect& aRect) {
    iUs = 0; iLastTick = User::NTickCount(); iNFonts = 0; iDirty = ETrue; iStarted = EFalse; iBmp = 0; iDev = 0; iGc = 0; iUi = 0; iTicker = 0;
    User::LeaveIfError(iFs.Connect());
    CreateWindowL();
    SetExtentToWholeScreen();
    iTicker = CTicker::NewL(this);
    iUi = new NgbaUi(this);
    SetRect(aRect);
    ActivateL();
}

CNgbaView::~CNgbaView() {
    iGpu.Release();
    delete iScr;
    delete iTicker;
    ReleaseFonts();
    delete iGc; delete iDev; delete iBmp;
    delete iUi;
    iFs.Close();
}

void CNgbaView::Start() {
    iStarted = ETrue;
    BootLog(iUi ? "5 Init mulai" : "5 iUi NULL");
    iUi->Init();
    BootLog("8 Init selesai");
    iUi->Resize(Size().iWidth, Size().iHeight); Invalidate();
    BootLog("9 Start selesai");
}
void CNgbaView::Shutdown() { if (iStarted) { iStarted = EFalse; iUi->Shutdown(); } }

void CNgbaView::ReleaseFonts() {
    for (TInt i = 0; i < iNFonts; ++i) if (iDev && iFonts[i].font) iDev->ReleaseFont(iFonts[i].font);
    iNFonts = 0;
}

void CNgbaView::RebuildBitmap() {
    TSize sz = Size(); if (sz.iWidth < 16 || sz.iHeight < 16) return;
    ReleaseFonts();
    delete iGc; iGc = 0; delete iDev; iDev = 0; delete iBmp; iBmp = 0;
    iBmp = new CFbsBitmap; if (!iBmp) return;
    if (iBmp->Create(sz, EColor64K) != KErrNone) { delete iBmp; iBmp = 0; return; }
    TRAPD(err, iDev = CFbsBitmapDevice::NewL(iBmp));
    if (err != KErrNone) return;
    if (iDev->CreateContext(iGc) != KErrNone) { iGc = 0; }
}

void CNgbaView::SizeChanged() {
    iGpu.Release();
    RebuildBitmap();
    if (iStarted && iUi) iUi->Resize(Size().iWidth, Size().iHeight);
    iDirty = ETrue;
}

void CNgbaView::RenderIfDirty() {
    if (!iDirty || !iBmp || !iUi || !iStarted) return;
    iDirty = EFalse;
    iBmp->LockHeap();
    Canvas c; c.px = (unsigned short*)iBmp->DataAddress(); c.w = iBmp->SizeInPixels().iWidth; c.h = iBmp->SizeInPixels().iHeight;
    c.stride = CFbsBitmap::ScanLineLength(c.w, EColor64K) / 2;
    iUi->Render(c);
    if (iUi->Flip()) {                                  // orientasi terbalik: putar 180 derajat di tempat
        unsigned short* px = (unsigned short*)iBmp->DataAddress();
        for (int y = 0; y < c.h / 2 + 1; ++y) {
            int y2 = c.h - 1 - y; unsigned short* a = px + y * c.stride; unsigned short* b = px + y2 * c.stride;
            int cnt = (y == y2) ? c.w / 2 : c.w;
            if (y > y2) break;
            for (int x = 0; x < cnt; ++x) { unsigned short t = a[x]; a[x] = b[c.w - 1 - x]; b[c.w - 1 - x] = t; }
        }
    }
    iBmp->UnlockHeap();
}

// Bitmap 16 bit harus dikonversi window server ke format layar (N95: 32 bit) di setiap gambar.
// Di sini konversinya bisa dilakukan sendiri; kedua cara diukur di awal lalu dipakai yang tercepat.
void CNgbaView::BlitGame(CWindowGc& gc) {
    const TDisplayMode mode = Window().DisplayMode();
    const TBool can = mode == EColor16MU || mode == EColor16MA;
    const int which = !can ? 0 : (iBlitN < 30 ? 0 : (iBlitN < 60 ? 1 : (iBlitUs[1] < iBlitUs[0] ? 1 : 0)));
    const long long t0 = NowUs();
    const TSize sz = iBmp->SizeInPixels();
    if (which == 1) {
        if (iScr && iScr->SizeInPixels() != sz) { delete iScr; iScr = 0; }
        if (!iScr) {
            iScr = new CFbsBitmap;
            if (iScr && iScr->Create(sz, mode) != KErrNone) { delete iScr; iScr = 0; }
        }
    }
    if (which == 1 && iScr) {
        static TUint32 hi[256], lo[256]; static TBool ready = EFalse;
        if (!ready) {
            for (int v = 0; v < 256; ++v) {
                const int r = v >> 3, gh = v & 7, gl = v >> 5, b = v & 31;
                hi[v] = 0xFF000000u | (((r << 3) | (r >> 2)) << 16) | (((gh << 5) | (gh >> 1)) << 8);
                lo[v] = ((gl << 2) << 8) | ((b << 3) | (b >> 2));
            }
            ready = ETrue;
        }
        const int srcStride = CFbsBitmap::ScanLineLength(sz.iWidth, EColor64K) / 2;
        const int dstStride = CFbsBitmap::ScanLineLength(sz.iWidth, mode) / 4;
        iScr->LockHeap();
        const unsigned short* s = (const unsigned short*)iBmp->DataAddress();
        TUint32* d = (TUint32*)iScr->DataAddress();
        for (int y = 0; y < sz.iHeight; ++y, s += srcStride, d += dstStride)
            for (int x = 0; x < sz.iWidth; ++x) { const unsigned c = s[x]; d[x] = hi[c >> 8] | lo[c & 255]; }
        iScr->UnlockHeap();
        gc.BitBlt(TPoint(0, 0), iScr);
    } else {
        gc.BitBlt(TPoint(0, 0), iBmp);
    }
    iCoeEnv->WsSession().Flush();
    if (can && iBlitN < 60) {
        if (iBlitN % 30 >= 5) iBlitUs[which] += NowUs() - t0;     // 5 gambar pertama tidak dihitung
        if (++iBlitN == 60) {
            char m[96];
            sprintf(m, "Blit: 16 bit %d us, format layar %d us", (int)(iBlitUs[0] / 25), (int)(iBlitUs[1] / 25));
            Log(m);
        }
    }
}

// true bila sudah ditampilkan lewat OpenGL ES; selain itu surface dilepas dan jalur CPU dipakai.
TBool CNgbaView::GpuShow() {
    if (!iStarted || !iUi || !iBmp) return EFalse;
    iBmp->LockHeap();
    Canvas c; c.px = (unsigned short*)iBmp->DataAddress();
    const TSize sz = iBmp->SizeInPixels();
    c.stride = CFbsBitmap::ScanLineLength(sz.iWidth, EColor64K) / 2;
    c.w = sz.iWidth < 256 ? sz.iWidth : 256; c.h = sz.iHeight < 64 ? sz.iHeight : 64;
    GpuInfo g;
    TBool ok = iUi->GpuFrame(g, c);
    const TBool wanted = ok;
    if (ok) ok = iGpu.Show(Window(), g, c, *this);
    iBmp->UnlockHeap();
    if (!ok) { iGpu.Release(); iDirty = ETrue; if (wanted) { Log("GPU gagal"); iUi->GpuFailed(); } }
    return ok;
}

void CNgbaView::Draw(const TRect&) const {
    CNgbaView* self = const_cast<CNgbaView*>(this);
    if (self->GpuShow()) return;
    static TBool first = ETrue;
    if (first) BootLog("10 Draw pertama");
    self->RenderIfDirty();
    if (first) { first = EFalse; BootLog(iBmp ? "11 Render selesai" : "11 bitmap NULL"); }
    CWindowGc& gc = SystemGc();
    if (iBmp && iGamePresent) self->BlitGame(gc);
    else if (iBmp) gc.BitBlt(TPoint(0, 0), iBmp); else { gc.SetBrushColor(KRgbBlack); gc.Clear(); }
}

// ---------------- IPlatform ----------------
void CNgbaView::Invalidate() { iDirty = ETrue; if (iStarted) DrawDeferred(); }
// Gambar langsung (tidak lewat antrean redraw), supaya tiap frame tampil tepat waktu.
void CNgbaView::Present() {
    if (!iStarted) return;
    if (GpuShow()) return;
    iDirty = ETrue;
    iGamePresent = ETrue;
    DrawNow();
    iGamePresent = EFalse;
}
void CNgbaView::SetTimer(int ms) { if (iTicker) iTicker->Schedule(ms); }
long long CNgbaView::NowUs() {                        // jam monoton resolusi 1 ms
    TUint32 t = User::NTickCount();
    iUs += (long long)(TUint32)(t - iLastTick) * 1000;
    iLastTick = t;
    return iUs;
}
void CNgbaView::OnTick() { if (iStarted) iUi->Tick(); }
void CNgbaView::Quit() { static_cast<CAknAppUi*>(iEikonEnv->EikAppUi())->Exit(); }

void CNgbaView::SetOrientation(int mode) { static_cast<CNgbaAppUi*>(iEikonEnv->EikAppUi())->SetOrientationMode(mode); }

CFont* CNgbaView::GetFont(int px, bool bold) {
    for (TInt i = 0; i < iNFonts; ++i) if (iFonts[i].px == px && iFonts[i].bold == (TBool)bold) return iFonts[i].font;
    if (!iDev || iNFonts >= 12) return 0;
    TFontSpec spec(_L("Nokia Sans S60"), px);
    spec.iFontStyle.SetStrokeWeight(bold ? EStrokeWeightBold : EStrokeWeightNormal);
    CFont* f = 0;
    if (iDev->GetNearestFontInPixels(f, spec) != KErrNone || !f) return 0;
    iFonts[iNFonts].px = px; iFonts[iNFonts].bold = bold; iFonts[iNFonts].font = f; ++iNFonts;
    return f;
}

static void ToDes(const char* s, TDes& d) { d.Zero(); for (; *s && d.Length() < d.MaxLength(); ++s) d.Append((TChar)(unsigned char)*s); }

int CNgbaView::TextWidth(const char* s, int px, bool bold) {
    CFont* f = GetFont(px, bold); if (!f) return (int)strlen(s) * px / 2;
    TBuf<160> t; ToDes(s, t); return f->TextWidthInPixels(t);
}

void CNgbaView::DrawText(Canvas& c, int x, int y, int w, int h, int align, const char* s, int px, bool bold, unsigned rgb) {
    CFont* f = GetFont(px, bold); if (!f || !iGc || !iBmp) return;
    TBuf<160> t; ToDes(s, t);
    iBmp->UnlockHeap();                                 // gc butuh akses bitmap sendiri
    iGc->UseFont(f);
    iGc->SetPenColor(TRgb((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255));
    iGc->SetBrushStyle(CGraphicsContext::ENullBrush);
    TRect r(x, y, x + w, y + h);
    TInt base = (align & AL_VCENTER) ? (h - f->HeightInPixels()) / 2 + f->AscentInPixels() : f->AscentInPixels();
    CGraphicsContext::TTextAlign ta = (align & AL_HCENTER) ? CGraphicsContext::ECenter : ((align & AL_RIGHT) ? CGraphicsContext::ERight : CGraphicsContext::ELeft);
    iGc->DrawText(t, r, base, ta);
    iGc->DiscardFont();
    iBmp->LockHeap();
    c.px = (unsigned short*)iBmp->DataAddress();
}

_LIT(KSettingsDir, "C:\\Data\\NGBA\\");

int CNgbaView::LoadBlob(const char* name, char* buf, int cap) {
    TFileName path(KSettingsDir); TBuf<64> n; ToDes(name, n); path.Append(n);
    RFile f; if (f.Open(iFs, path, EFileRead) != KErrNone) return -1;
    TPtr8 p((TUint8*)buf, 0, cap); TInt err = f.Read(p); f.Close();
    return err == KErrNone ? p.Length() : -1;
}

void CNgbaView::SaveBlob(const char* name, const char* data, int len) {
    iFs.MkDirAll(KSettingsDir);
    TFileName path(KSettingsDir); TBuf<64> n; ToDes(name, n); path.Append(n);
    RFile f; if (f.Replace(iFs, path, EFileWrite) != KErrNone) return;
    f.Write(TPtrC8((const TUint8*)data, len)); f.Close();
}

void CNgbaView::MakeDirs(const char* path) {
    TFileName p; ToDes(path, p);
    for (TInt i = 0; i < p.Length(); ++i) if (p[i] == '/') p[i] = '\\';
    if (p.Length() && p[p.Length() - 1] != '\\') p.Append('\\');
    iFs.MkDirAll(p);
}

void CNgbaView::Log(const char* msg) { WriteLog(TPtrC8((const TUint8*)msg)); }

// ---- daftar game + sampul ----
static bool EndsWithNoCase(const TDesC& a, const TDesC& ext) { TInt la = a.Length(), le = ext.Length(); return la > le && a.Right(le).CompareF(ext) == 0; }

static TBool ReadCover(RFs& fs, const TDesC& aFile, const TUint32* aKey, Game& g) {
    RFile f; if (f.Open(fs, aFile, EFileRead) != KErrNone) return EFalse;
    TBuf8<24> head; TBool ok = EFalse;
    if (f.Read(head, 24) == KErrNone && head.Length() == 24) {
        TUint32 h[6]; Mem::Copy(h, head.Ptr(), 24);
        const TInt w = (TInt)h[4], ht = (TInt)h[5];
        if (h[0] == aKey[0] && h[1] == aKey[1] && h[2] == aKey[2] && h[3] == aKey[3] && w > 0 && w <= 192 && ht > 0 && ht <= 192) {
            unsigned short* px = (unsigned short*)malloc((size_t)w * ht * 2);
            if (px) {
                TPtr8 p((TUint8*)px, 0, w * ht * 2);
                if (f.Read(p, w * ht * 2) == KErrNone && p.Length() == w * ht * 2) { g.cover.px = px; g.cover.w = w; g.cover.h = ht; ok = ETrue; }
                else free(px);
            }
        }
    }
    f.Close();
    return ok;
}
static void WriteCover(RFs& fs, const TDesC& aFile, const TUint32* aKey, const Game& g) {
    fs.MkDirAll(aFile);
    RFile f; if (f.Replace(fs, aFile, EFileWrite) != KErrNone) return;
    TUint32 h[6] = { aKey[0], aKey[1], aKey[2], aKey[3], (TUint32)g.cover.w, (TUint32)g.cover.h };
    f.Write(TPtrC8((const TUint8*)h, 24));
    f.Write(TPtrC8((const TUint8*)g.cover.px, g.cover.w * g.cover.h * 2));
    f.Close();
}

void CNgbaView::LoadCover(const TDesC& aDir, const TDesC& aBase, Game& g) {
    static const TText* exts[5] = { (const TText*)L".png", (const TText*)L".jpg", (const TText*)L".jpeg", (const TText*)L".bmp", (const TText*)L".gif" };
    static const TText* subs[3] = { (const TText*)L"", (const TText*)L"covers\\", (const TText*)L"cover\\" };
    TPtrC dirs[2]; TInt nd = 1; dirs[0].Set(aDir);
    if (aDir.Length() > 5 && aDir.Right(5).CompareF(_L("roms\\")) == 0) { dirs[1].Set(aDir.Left(aDir.Length() - 5)); nd = 2; }   // sampul di folder induk
    for (TInt d = 0; d < nd; ++d) for (TInt sd = 0; sd < 3; ++sd) for (TInt e = 0; e < 5; ++e) {
        TFileName path(dirs[d]); TPtrC sb(subs[sd]); TPtrC ex(exts[e]);
        if (path.Length() + sb.Length() + aBase.Length() + ex.Length() > path.MaxLength()) continue;
        path.Append(sb); path.Append(aBase); path.Append(ex);
        TEntry en; if (iFs.Entry(path, en) != KErrNone) continue;
        TFileName cache(_L("E:\\GBA\\cache\\")); cache.Append(aBase.Left(100)); cache.Append(_L(".cvr"));
        TUint32 key[4] = { 0x43565231, (TUint32)en.iSize, I64LOW(en.iModified.Int64()), I64HIGH(en.iModified.Int64()) };
        if (ReadCover(iFs, cache, key, g)) return;
        if (DecodeCover(path, g)) { WriteCover(iFs, cache, key, g); return; }
    }
    LogPath("Sampul tidak tampil untuk: ", aBase);
}

bool CNgbaView::DecodeCover(const TDesC& aPath, Game& g) {
    CImageDecoder* dec = 0; TRAPD(err, dec = CImageDecoder::FileNewL(iFs, aPath, CImageDecoder::EOptionAlwaysThread));   // thread terpisah: WaitForRequest di bawah tidak boleh memblokir decoder
    if (err != KErrNone || !dec) { LogPath("Gagal buka gambar: ", aPath, err); return false; }
    TSize full = dec->FrameInfo().iOverallSizeInPixels;
    TInt big = full.iWidth > full.iHeight ? full.iWidth : full.iHeight;
    if (full.iWidth <= 0 || full.iHeight <= 0 || big > 4096) { LogPath("Ukuran tidak didukung: ", aPath, full.iWidth, full.iHeight); delete dec; return false; }
    // Gambar besar: minta decoder mengecilkan 1/2, 1/4, 1/8. Kalau ditolak, coba ukuran asli.
    TInt f = 1; while (f < 8 && big / f > 640) f *= 2;
    CFbsBitmap* bm = 0; TInt res = KErrNoMemory; TSize sz;
    for (TInt attempt = 0; attempt < 2; ++attempt) {
        if (attempt == 1) { if (f == 1 || big > 2048) break; f = 1; }
        sz.SetSize((full.iWidth + f - 1) / f, (full.iHeight + f - 1) / f);
        delete bm; bm = new CFbsBitmap;
        if (!bm || bm->Create(sz, EColor64K) != KErrNone) { res = KErrNoMemory; continue; }
        TRequestStatus st; dec->Convert(&st, *bm, 0); User::WaitForRequest(st); res = st.Int();
        if (res == KErrNone) break;
    }
    if (res == KErrNone) {
        TInt mx = sz.iWidth > sz.iHeight ? sz.iWidth : sz.iHeight; TInt dw = sz.iWidth, dh = sz.iHeight;
        if (mx > 192) { dw = sz.iWidth * 192 / mx; dh = sz.iHeight * 192 / mx; if (dw < 1) dw = 1; if (dh < 1) dh = 1; }
        unsigned short* px = (unsigned short*)malloc((size_t)dw * dh * 2);
        HBufC8* line = HBufC8::New(sz.iWidth * 2 + 4);
        if (px && line) {
            TPtr8 lp(line->Des());
            for (TInt y = 0; y < dh; ++y) {
                TInt sy = y * sz.iHeight / dh; bm->GetScanLine(lp, TPoint(0, sy), sz.iWidth, EColor64K);
                const unsigned short* sp = (const unsigned short*)lp.Ptr();
                for (TInt x = 0; x < dw; ++x) px[y * dw + x] = sp[x * sz.iWidth / dw];
            }
            g.cover.px = px; g.cover.w = dw; g.cover.h = dh;
        } else { free(px); res = KErrNoMemory; }
        delete line;
    }
    delete bm; delete dec;
    if (res != KErrNone) { LogPath("Gagal decode [kode lebar tinggi]: ", aPath, res, full.iWidth, full.iHeight); return false; }
    LogPath("Sampul OK: ", aPath, full.iWidth, full.iHeight);
    return true;
}

void CNgbaView::AddDir(const TDesC& aDir, Game* out, int& n, int max) {
    CDir* dir = 0; if (iFs.GetDir(aDir, KEntryAttNormal, ESortByName, dir) != KErrNone || !dir) return;
    for (TInt i = 0; i < dir->Count() && n < max; ++i) {
        const TEntry& e = (*dir)[i];
        if (!(EndsWithNoCase(e.iName, _L(".gba")) || EndsWithNoCase(e.iName, _L(".agb")))) continue;
        if (e.iSize < 0xC0 || e.iSize > 0x2000000) continue;
        Game& g = out[n]; memset(&g, 0, sizeof(g));
        TFileName full(aDir); full.Append(e.iName);
        TBuf8<260> p8; p8.Copy(full); TInt len = p8.Length() < 259 ? p8.Length() : 259; memcpy(g.path, p8.Ptr(), len); g.path[len] = 0;
        TInt dot = e.iName.LocateReverse('.'); TPtrC base = e.iName.Left(dot > 0 ? dot : e.iName.Length());
        TBuf8<64> t8; t8.Copy(base.Left(63)); for (TInt k = 0; k < t8.Length(); ++k) if (t8[k] == '_') t8[k] = ' ';
        memcpy(g.title, t8.Ptr(), t8.Length()); g.title[t8.Length()] = 0;
        LogPath("Game: ", full, e.iSize);
        LoadCover(aDir, base, g);
        ++n;
    }
    delete dir;
}

static int CmpNoCase(const char* a, const char* b) {
    for (;; ++a, ++b) { int ca = (unsigned char)*a, cb = (unsigned char)*b; if (ca >= 'A' && ca <= 'Z') ca += 32; if (cb >= 'A' && cb <= 'Z') cb += 32; if (ca != cb) return ca - cb; if (!ca) return 0; }
}

static void SortGames(Game* g, int n) {           // urut judul (tidak peka huruf besar/kecil), sisip sederhana
    for (int i = 1; i < n; ++i) { Game t = g[i]; int j = i - 1;
        while (j >= 0 && CmpNoCase(g[j].title, t.title) > 0) { g[j + 1] = g[j]; --j; } g[j + 1] = t; }
}

int CNgbaView::ScanGames(Game* out, int max) {
    BootLog("6 ScanGames mulai");
    int n = 0;
    AddDir(_L("E:\\GBA\\"), out, n, max); AddDir(_L("E:\\GBA\\roms\\"), out, n, max);
    AddDir(_L("F:\\GBA\\"), out, n, max); AddDir(_L("F:\\GBA\\roms\\"), out, n, max);
    AddDir(_L("C:\\Data\\GBA\\"), out, n, max);
    SortGames(out, n);
    BootLog("7 ScanGames selesai");
    return n;
}

// ---------------- tombol ----------------
int CNgbaView::TranslateScan(TInt s) {
    if ((s >= '0' && s <= '9') || (s >= 'A' && s <= 'Z')) return s;
    if (s == '*') return KC_STAR;
    switch (s) {
    case EStdKeyUpArrow: return KC_UP;       case EStdKeyDownArrow: return KC_DOWN;
    case EStdKeyLeftArrow: return KC_LEFT;   case EStdKeyRightArrow: return KC_RIGHT;
    case EStdKeyDevice3: return KC_SELECT;   case EStdKeyEnter: return KC_ENTER;
    case EStdKeyDevice0: return KC_SOFTL;    case EStdKeyDevice1: return KC_SOFTR;
    case EStdKeyBackspace: return KC_BACK;   case EStdKeyEscape: return KC_ESC;
    case EStdKeySpace: return KC_SPACE;      case EStdKeyNkpAsterisk: return KC_STAR;
    case EStdKeyHash: return KC_HASH;        case EStdKeyTab: return KC_TAB;
    case EStdKeyLeftShift: case EStdKeyRightShift: return KC_SHIFT;
    case EStdKeyMenu: return KC_MENU;
    case EStdKeyYes: return KC_CALL;
    case EStdKeyNo: case EStdKeyApplication0: return KC_NONE;   // tombol merah & menu milik sistem
    case 182: return KC_PLAY;   case 183: return KC_STOP;      // tombol musik N95 8GB (kode dari MagicKey)
    case 184: return KC_NEXT;   case 185: return KC_PREV;
    case EStdKeyF21: return KC_PLAY;   case EStdKeyF22: return KC_STOP;
    case EStdKeyF23: return KC_NEXT;   case EStdKeyF24: return KC_PREV;
    }
    return s > 0 ? KC_RAW + s : KC_NONE;
}

void CNgbaView::HandleScan(TInt aScan, TBool aDown, TBool aRepeat) {
    if (!iStarted) return;
    int k = TranslateScan(aScan);
    if (aDown && !aRepeat) { TBuf8<64> l; l.Format(_L8("Tombol: scan %d -> %d"), aScan, k); WriteLog(l); }
    if (k == KC_NONE) return;
    iUi->Key(k, aDown, aRepeat);
}

void CNgbaView::MediaKey(int aKey, TBool aDown) { if (iStarted) iUi->Key(aKey, aDown, EFalse); }

// ---------------- tombol Media & Volume (lewat RemCon, bukan key event) ----------------
class CMediaKeys : public CBase, public MRemConCoreApiTargetObserver {
public:
    static CMediaKeys* NewL(CNgbaView* aView) {
        CMediaKeys* s = new (ELeave) CMediaKeys(aView); CleanupStack::PushL(s);
        s->iRelease = CPeriodic::NewL(CActive::EPriorityStandard);
        s->iSelector = CRemConInterfaceSelector::NewL();
        CRemConCoreApiTarget::NewL(*s->iSelector, *s);     // dimiliki oleh selector
        s->iSelector->OpenTargetL();
        CleanupStack::Pop(s); return s;
    }
    ~CMediaKeys() { if (iRelease) iRelease->Cancel(); delete iRelease; delete iSelector; }
    void MrccatoCommand(TRemConCoreApiOperationId aOp, TRemConCoreApiButtonAction aAct) {
        {   TBuf8<64> l; l.Format(_L8("Tombol media: op %d aksi %d"), (TInt)aOp, (TInt)aAct); WriteLog(l); }
        int k = 0;
        switch (aOp) {
        case ERemConCoreApiVolumeUp: k = KC_VOLUP; break;
        case ERemConCoreApiVolumeDown: k = KC_VOLDOWN; break;
        case ERemConCoreApiPausePlayFunction: case ERemConCoreApiPlay: case ERemConCoreApiPause: k = KC_PLAY; break;
        case ERemConCoreApiStop: k = KC_STOP; break;
        case ERemConCoreApiForward: k = KC_NEXT; break;
        case ERemConCoreApiBackward: k = KC_PREV; break;
        case ERemConCoreApiFastForward: k = KC_FFWD; break;
        case ERemConCoreApiRewind: k = KC_REW; break;
        default: return;
        }
        if (aAct == ERemConCoreApiButtonRelease) { iView->MediaKey(k, EFalse); return; }
        Up();                                    // lepaskan klik sebelumnya
        iView->MediaKey(k, ETrue);
        if (aAct == ERemConCoreApiButtonClick) { iHeld = k; iRelease->Start(100000, 100000, TCallBack(Tick, this)); }
    }
private:
    CMediaKeys(CNgbaView* aView) : iView(aView), iHeld(0) {}
    static TInt Tick(TAny* p) { static_cast<CMediaKeys*>(p)->Up(); return 0; }
    void Up() { iRelease->Cancel(); if (iHeld) { iView->MediaKey(iHeld, EFalse); iHeld = 0; } }
    CNgbaView* iView; CRemConInterfaceSelector* iSelector; CPeriodic* iRelease; int iHeld;
};

static void MusicKeys(CCoeControl* aView);

// ---------------- AppUi ----------------
void CNgbaAppUi::ConstructL() {
    BootLog("2 AppUi ConstructL");
    BaseConstructL(EAknEnableSkin);
    BootLog("3 BaseConstructL selesai");
    if (StatusPane()) StatusPane()->MakeVisible(EFalse);
    if (Cba()) Cba()->MakeVisible(EFalse);
    iView = CNgbaView::NewL(ApplicationRect());
    BootLog("4 View dibuat");
    AddToStackL(iView);
    iView->Start();
    TRAPD(mediaErr, iMedia = CMediaKeys::NewL(iView));   // gagal = tombol media saja yang tidak aktif
    {   TBuf8<64> l; l.Format(_L8("RemCon (tombol media) status %d"), mediaErr); WriteLog(l); }
    MusicKeys(iView);
}

CNgbaAppUi::~CNgbaAppUi() {
    MusicKeys(0);
    delete iMedia;
    if (iView) { iView->Shutdown(); RemoveFromStack(iView); delete iView; }
}

void CNgbaAppUi::SetOrientationMode(TInt aMode) {
    CAknAppUiBase::TAppUiOrientation o = CAknAppUiBase::EAppUiOrientationAutomatic;
    if (aMode == 1 || aMode == 3) o = CAknAppUiBase::EAppUiOrientationLandscape;
    else if (aMode == 2 || aMode == 4) o = CAknAppUiBase::EAppUiOrientationPortrait;
    TRAP_IGNORE(SetOrientationL(o));
    if (iView) iView->SetRect(ApplicationRect());
}

void CNgbaAppUi::HandleCommandL(TInt aCommand) { if (aCommand == EEikCmdExit || aCommand == EAknSoftkeyExit) Exit(); }

void CNgbaAppUi::HandleResourceChangeL(TInt aType) {
    CAknAppUi::HandleResourceChangeL(aType);
    if (aType == KEikDynamicLayoutVariantSwitch && iView) iView->SetRect(ApplicationRect());
}

// Tombol media N95: ditelan sistem sebelum sampai ke aplikasi. ngbaslide.dll (opsional)
// mengganti kodenya menjadi F21..F24, hanya selagi NGBA di depan.
class RSlideAnim : public RAnim {
public:
    RSlideAnim(RAnimDll& aDll) : RAnim(aDll) {}
    TInt Construct(const RWindowBase& aWin) { return RAnim::Construct(aWin, 0, KNullDesC8); }
    TInt Attach() { return CommandReply(1); }
    void Detach() { CommandReply(2); }
    TInt SetMap(const TInt* aMap) {
        const TPtrC8 args((const TUint8*)aMap, (1 + 2 * aMap[0]) * sizeof(TInt));
        return CommandReply(3, args);
    }
};
static RAnimDll* gSlideDll = 0;
static RSlideAnim* gSlide = 0;
static void MusicKeys(CCoeControl* aView) {   // 0 = lepaskan
    if (!aView) {
        if (gSlide) { gSlide->Detach(); gSlide->Destroy(); delete gSlide; gSlide = 0; }
        if (gSlideDll) { gSlideDll->Close(); delete gSlideDll; gSlideDll = 0; }
        return;
    }
    if (gSlide) return;
    static const TInt KMap[] = { 4, EStdKeyApplication2, EStdKeyF21, EStdKeyApplication3, EStdKeyF22,
                                 EStdKeyApplication4, EStdKeyF23, EStdKeyApplication5, EStdKeyF24 };
    RAnimDll* dll = new RAnimDll(CCoeEnv::Static()->WsSession());
    if (!dll) return;
    TInt err = dll->Load(_L("ngbaslide.dll"));
    RSlideAnim* anim = 0;
    if (err == KErrNone) {
        anim = new RSlideAnim(*dll);
        err = anim ? anim->Construct(*aView->DrawableWindow()) : KErrNoMemory;
        if (err == KErrNone) {
            err = anim->SetMap(KMap);
            if (err == KErrNone) err = anim->Attach();
            if (err != KErrNone) anim->Destroy();
        }
    }
    TBuf8<64> l; l.Format(_L8("DLL tombol musik: status %d"), err); WriteLog(l);
    if (err == KErrNone) { gSlide = anim; gSlideDll = dll; return; }
    delete anim; dll->Close(); delete dll;
}

// Pindah ke latar belakang: jeda game (menu terbuka), jadi tidak terus berbunyi.
void CNgbaAppUi::HandleForegroundEventL(TBool aForeground) {
    CAknAppUi::HandleForegroundEventL(aForeground);
    if (!aForeground && iView) iView->Pause();
    MusicKeys(aForeground ? iView : 0);
}

void CNgbaAppUi::HandleWsEventL(const TWsEvent& aEvent, CCoeControl* aDestination) {
    if (iView) {
        switch (aEvent.Type()) {
        case EEventKeyDown: iView->HandleScan(aEvent.Key()->iScanCode, ETrue, EFalse); break;
        case EEventKeyUp:   iView->HandleScan(aEvent.Key()->iScanCode, EFalse, EFalse); break;
        case EEventKey:     if (aEvent.Key()->iRepeats > 0) iView->HandleScan(aEvent.Key()->iScanCode, ETrue, ETrue); break;
        default: break;
        }
    }
    CAknAppUi::HandleWsEventL(aEvent, aDestination);
}

CEikAppUi* CNgbaDocument::CreateAppUiL() { return new (ELeave) CNgbaAppUi; }
CApaDocument* CNgbaApp::CreateDocumentL() { return new (ELeave) CNgbaDocument(*this); }
TUid CNgbaApp::AppDllUid() const { return KNgbaUid; }

LOCAL_C CApaApplication* NewApplication() { return new CNgbaApp; }
GLDEF_C TInt E32Main() {
    BootLog("1 E32Main", ETrue);
    return EikStart::RunApplication(NewApplication);
}
