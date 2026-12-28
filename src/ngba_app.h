#ifndef NGBA_APP_H
#define NGBA_APP_H
#include <aknapp.h>
#include <aknappui.h>
#include <akndoc.h>
#include <coecntrl.h>
#include <e32base.h>
#include <f32file.h>
#include <fbs.h>
#include <bitdev.h>
#include <bitstd.h>
#include "ui_engine.h"
#include "gpu_gl.h"

const TUid KNgbaUid = { 0xE7B3A1C5 };

class CTicker;

// Kontrol layar penuh: memegang bitmap RGB565, mesin UI, dan implementasi IPlatform untuk Symbian.
class CNgbaView : public CCoeControl, public IPlatform {
public:
    static CNgbaView* NewL(const TRect& aRect);
    ~CNgbaView();
    void Start();                                   // setelah AppUi siap
    void Shutdown();
    void HandleScan(TInt aScan, TBool aDown, TBool aRepeat);
    void MediaKey(int aKey, TBool aDown);
    void OnTick();
    void Pause() { if (iStarted && iUi) iUi->Pause(); }
    // IPlatform
    int  ScanGames(Game* out, int max);
    void DrawText(Canvas& c, int x, int y, int w, int h, int align, const char* s, int px, bool bold, unsigned rgb);
    int  TextWidth(const char* s, int px, bool bold);
    void SetOrientation(int mode);
    int  LoadBlob(const char* name, char* buf, int cap);
    void SaveBlob(const char* name, const char* data, int len);
    void MakeDirs(const char* path);
    void Quit();
    void Log(const char* msg);
    void Invalidate();
    void Present();
    void SetTimer(int ms);
    long long NowUs();
protected:
    void SizeChanged();
    void Draw(const TRect& aRect) const;
    TKeyResponse OfferKeyEventL(const TKeyEvent&, TEventCode) { return EKeyWasConsumed; }
private:
    void ConstructL(const TRect& aRect);
    void RebuildBitmap();
    void RenderIfDirty();
    CFont* GetFont(int px, bool bold);
    void ReleaseFonts();
    void LoadCover(const TDesC& aDir, const TDesC& aBase, Game& g);
    bool DecodeCover(const TDesC& aPath, Game& g);
    void AddDir(const TDesC& aDir, Game* out, int& n, int max);
    static int TranslateScan(TInt aScan);

    NgbaUi* iUi;
    CFbsBitmap* iScr; int iBlitN; long long iBlitUs[2]; TBool iGamePresent;
    void BlitGame(CWindowGc& gc);
    TBool GpuShow();
    CGpu iGpu;
    CFbsBitmap* iBmp; CFbsBitmapDevice* iDev; CFbsBitGc* iGc;
    CTicker* iTicker;
    TBool iDirty, iStarted;
    struct TFontSlot { TInt px; TBool bold; CFont* font; };
    TFontSlot iFonts[12]; TInt iNFonts;
    RFs iFs;
    long long iUs; TUint32 iLastTick;
};

class CMediaKeys;

class CNgbaAppUi : public CAknAppUi {
public:
    void ConstructL();
    ~CNgbaAppUi();
    void SetOrientationMode(TInt aMode);
    void HandleCommandL(TInt aCommand);
    void HandleWsEventL(const TWsEvent& aEvent, CCoeControl* aDestination);
    void HandleResourceChangeL(TInt aType);
    void HandleForegroundEventL(TBool aForeground);
private:
    CNgbaView* iView;
    CMediaKeys* iMedia;
};

class CNgbaDocument : public CAknDocument {
public:
    CNgbaDocument(CEikApplication& aApp) : CAknDocument(aApp) {}
private:
    CEikAppUi* CreateAppUiL();
};

class CNgbaApp : public CAknApplication {
private:
    CApaDocument* CreateDocumentL();
    TUid AppDllUid() const;
};
#endif
