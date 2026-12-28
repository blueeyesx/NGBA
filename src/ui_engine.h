// Mesin UI NGBA (portabel). Menggambar ulang desain UI pengguna (coverflow, menu, overlay) ke Canvas RGB565.
// Platform (Symbian/host) hanya menyediakan teks, daftar game, orientasi, penyimpanan, dan timer lewat IPlatform.
#ifndef NGBA_UI_ENGINE_H
#define NGBA_UI_ENGINE_H
#include "canvas.h"

#define MAX_GAMES 256
struct Game { char title[64]; char path[260]; Image cover; };

enum { AL_LEFT = 1, AL_RIGHT = 2, AL_HCENTER = 4, AL_TOP = 8, AL_VCENTER = 32 };

// kode tombol logis (digit/huruf = ASCII besar)
enum { KC_NONE = 0, KC_UP = 300, KC_DOWN, KC_LEFT, KC_RIGHT, KC_SELECT, KC_SOFTL, KC_SOFTR, KC_BACK, KC_ENTER,
       KC_SPACE, KC_STAR, KC_HASH, KC_TAB, KC_SHIFT, KC_CTRL, KC_MENU, KC_ESC,
       KC_CALL, KC_VOLUP, KC_VOLDOWN, KC_PLAY, KC_STOP, KC_NEXT, KC_PREV, KC_FFWD, KC_REW,
       KC_RAW = 1000 };   // KC_RAW + scancode: tombol lain (mis. kamera)

class IPlatform {
public:
    virtual ~IPlatform() {}
    virtual int  ScanGames(Game* out, int max) = 0;
    virtual void DrawText(Canvas& c, int x, int y, int w, int h, int align, const char* s, int px, bool bold, unsigned rgb) = 0;
    virtual int  TextWidth(const char* s, int px, bool bold) = 0;
    virtual void SetOrientation(int mode) = 0;           // 0 Auto, 1 Landscape, 2 Potret, 3 Landscape terbalik, 4 Potret terbalik
    virtual int  LoadBlob(const char* name, char* buf, int cap) = 0;   // -1 bila tidak ada
    virtual void SaveBlob(const char* name, const char* data, int len) = 0;
    virtual void MakeDirs(const char* path) = 0;
    virtual void Quit() = 0;
    virtual void Log(const char* msg) = 0;               // log otomatis ke folder E:/GBA/log
    virtual void Invalidate() = 0;
    virtual void Present() { Invalidate(); }             // tampilkan frame game saat itu juga
    virtual void SetTimer(int ms) = 0;                   // 0 = hentikan
    virtual long long NowUs() = 0;
};

enum { GPU_NONE = 0, GPU_NEAREST, GPU_LINEAR, GPU_SCALE2X, GPU_SCALE3X, GPU_COUNT };
struct GpuInfo { const unsigned short* src; int sw, sh, x, y, w, h, filter; bool flip, overlay; };

class NgbaUi {
public:
    explicit NgbaUi(IPlatform* p);
    ~NgbaUi();
    void Init();
    void Resize(int w, int h);
    void Key(int code, bool down, bool repeat);
    void Tick();
    void Pause();   // jeda bila aplikasi ke latar belakang
    void Render(Canvas& c);
    bool Flip() const;   // true bila gambar akhir harus diputar 180 derajat oleh platform (orientasi terbalik)
    void Shutdown();
    bool GpuFrame(GpuInfo& g, Canvas& ov);   // true bila frame ini ditampilkan lewat GPU
    void GpuFailed();
    // untuk uji di host
    void DebugOpenMenu(int page) { OpenMenu(); GoPage(page, 0); }
private:
    struct Impl; Impl* d;
    void OpenMenu(); void GoPage(int page, int sel);
    NgbaUi(const NgbaUi&); NgbaUi& operator=(const NgbaUi&);
};
#endif
