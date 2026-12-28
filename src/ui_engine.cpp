#include "ui_engine.h"
#include "emu.h"
#include "filters.h"
#include "ngba_glue.h"
#include "ngba_glue.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- skala UI: desain asli untuk sisi pendek layar 480 px (Nokia E6); QVGA memakai ~0,5 (bentuk) dan skala lunak (huruf) ----
static int g_ui = 480;
static inline int SC(int v)  { int r = v * g_ui / 480; return r < 1 ? 1 : r; }
static inline int SCF(int v) { int r = (int)(v * (0.4 + 0.6 * g_ui / 480.0) + 0.5); return r < 9 ? 9 : r; }
static inline int A255(float o) { return (int)(o * 255.0f + 0.5f); }

enum { MODE_LIST = 0, MODE_GAME };

enum {
    MI_RESUME = 0, MI_SAVE, MI_LOAD, MI_SLOT, MI_CPU, MI_VIDEO, MI_AUDIO, MI_CONTROLS, MI_EXIT,
    MI_VIEW, MI_ORIENT, MI_FILTER, MI_ASKIP, MI_SKIP, MI_FPSLOCK, MI_FPS, MI_BACK, MI_SCANLV,
    MI_VOLP, MI_VOL, MI_AUDIOON, MI_RATE, MI_KEYS, MI_CLOCK, MI_SKIPBIOS, MI_LOG, MI_KEYRESET, MI_DYNAREC, MI_WSOLA, MI_WRITELOG, MI_FLTKEY, MI_TURBO, MI_HOLD, MI_DCACHE, MI_ASLOW, MI_GPU, MI_GPUFLT,
    MI_KEY0 = 100, MI_TB0 = 200, MI_TK0 = 210
};

static const int NSPEED = 9;  static const int SPEEDS[NSPEED] = { 25, 50, 75, 90, 100, 110, 125, 150, 200 };
static const int NRATE = 4;   static const int RATES[NRATE] = { 16000, 22050, 32000, 44100 };
static const char* ORIENT_NAME[5] = { "Auto", "Landscape", "Potret", "Landscape Terbalik", "Potret Terbalik" };

struct Act { const char* name; int id; };
static const int NACT = 10;
static const Act ACTS[NACT] = {
    { "Atas", PAD_UP }, { "Bawah", PAD_DOWN }, { "Kiri", PAD_LEFT }, { "Kanan", PAD_RIGHT },
    { "A", PAD_A }, { "B", PAD_B }, { "L", PAD_L }, { "R", PAD_R }, { "Select", PAD_SELECT }, { "Start", PAD_START } };

struct DefKey { int key; int id; };
static const DefKey DEFKEYS[] = {
    { KC_UP, PAD_UP }, { KC_DOWN, PAD_DOWN }, { KC_LEFT, PAD_LEFT }, { KC_RIGHT, PAD_RIGHT },
    { '2', PAD_UP }, { '8', PAD_DOWN }, { '4', PAD_LEFT }, { '6', PAD_RIGHT },
    { KC_SELECT, PAD_A }, { KC_ENTER, PAD_A }, { '5', PAD_A }, { 'P', PAD_A }, { 'X', PAD_A }, { 'L', PAD_A },
    { '7', PAD_B }, { '0', PAD_B }, { 'Z', PAD_B }, { 'K', PAD_B }, { 'A', PAD_B },
    { '1', PAD_L }, { 'U', PAD_L }, { 'Q', PAD_L }, { '3', PAD_R }, { 'I', PAD_R }, { 'W', PAD_R },
    { KC_SPACE, PAD_START }, { KC_STAR, PAD_START },
    { KC_HASH, PAD_SELECT }, { KC_SHIFT, PAD_SELECT }, { KC_CTRL, PAD_SELECT }, { 'N', PAD_SELECT } };
static const int NDEFKEYS = sizeof(DEFKEYS) / sizeof(DEFKEYS[0]);
#define MAXMAP 64
#define NTURBO 3
#define NSLOT 6   // slot 0-2 = turbo, 3-5 = hold

static void keyName(int k, char* out) {
    switch (k) {
    case KC_UP: strcpy(out, "Atas"); return;   case KC_DOWN: strcpy(out, "Bawah"); return;
    case KC_LEFT: strcpy(out, "Kiri"); return; case KC_RIGHT: strcpy(out, "Kanan"); return;
    case KC_SELECT: strcpy(out, "Tengah"); return; case KC_ENTER: strcpy(out, "Enter"); return;
    case KC_SPACE: strcpy(out, "Spasi"); return;   case KC_STAR: strcpy(out, "*"); return;
    case KC_HASH: strcpy(out, "#"); return;        case KC_TAB: strcpy(out, "Tab"); return;
    case KC_SHIFT: strcpy(out, "Shift"); return;   case KC_CTRL: strcpy(out, "Ctrl"); return;
    case KC_SOFTL: strcpy(out, "Soft kiri"); return; case KC_SOFTR: strcpy(out, "Soft kanan"); return;
    case KC_BACK: strcpy(out, "Clear"); return;  case KC_CALL: strcpy(out, "Call"); return;
    case KC_VOLUP: strcpy(out, "Vol+"); return;  case KC_VOLDOWN: strcpy(out, "Vol-"); return;
    case KC_PLAY: strcpy(out, "Play"); return;   case KC_STOP: strcpy(out, "Stop"); return;
    case KC_NEXT: strcpy(out, "Next"); return;   case KC_PREV: strcpy(out, "Prev"); return;
    case KC_FFWD: strcpy(out, "Maju"); return;   case KC_REW: strcpy(out, "Mundur"); return;
    }
    if (k >= KC_RAW) { sprintf(out, "Kode %x", k - KC_RAW); return; }
    if ((k >= '0' && k <= '9') || (k >= 'A' && k <= 'Z')) { out[0] = (char)k; out[1] = 0; return; }
    sprintf(out, "#%x", k);
}


struct NgbaUi::Impl {
    IPlatform* pl; int W, H, mode, orient;
    Game games[MAX_GAMES]; int ngames; float pos, target; char listMsg[96];
    bool gpu; int gpuFlt;
    bool fltKey, writeLog, showFps, showLog, skipBios, dynarec, audioOn, wsola, autoSkip; int skip, slot, view, vol, rateIdx, filter, fpsLock;
    int dcache, aslow;
    void StepCache(int d) { dcache = 2 + ((dcache - 2) / 2 + d + 4) % 4 * 2; strcpy(msg, "Berlaku setelah aplikasi dibuka ulang"); }  // 2,4,6,8 MB
    void StepSlow(int d) { aslow = (aslow + d + 11) % 11; }                              // 0..10 %
    int scanLevel; int softHeld;
    void StepScanLevel(int d) { scanLevel = (scanLevel + (d > 0 ? 1 : 2)) % 3; fltSetScanLevel(scanLevel); fimgEff = -1; DropBack(); }
    int mapKey[MAXMAP], mapId[MAXMAP], nmap;
    // Turbo: tbAct = indeks ACTS (-1 = mati); tbKey = tombol fisik (0 = sama dengan tombol aksinya)
    int tbAct[NSLOT], tbKey[NSLOT], waitTurbo; unsigned turbo, hold, turboTick;
    long long toastEnd; char toast[48];
    static const char* SlotName(int i) { return i < NTURBO ? "Turbo" : "Hold"; }
    void ResetTurbo() { for (int i = 0; i < NSLOT; ++i) { tbAct[i] = -1; tbKey[i] = 0; } waitTurbo = -1; turbo = hold = 0; toastEnd = 0; toast[0] = 0; turboTick = 0; }
    void StepTurbo(int i, int d) { tbAct[i] = (tbAct[i] + 1 + d + NACT + 1) % (NACT + 1) - 1; turbo = hold = 0; }
    bool TurboKey(int k, bool down, bool repeat) {   // turbo dan hold
        // Tombol yang dipetakan khusus didahulukan; bila tidak ada, pakai "bawaan".
        unsigned t = 0, h = 0;
        for (int pass = 0; pass < 2 && !(t | h); ++pass)
            for (int i = 0; i < NSLOT; ++i) {
                if (tbAct[i] < 0 || (tbKey[i] != 0) != (pass == 0)) continue;
                const int id = ACTS[tbAct[i]].id;
                if (pass == 0 ? tbKey[i] == k : KeyToId(k) == id) (i < NTURBO ? t : h) |= 1u << id;
            }
        h &= ~t;                       // turbo & hold di tombol yang sama: turbo menang
        if (!(t | h)) return false;
        if (down && !repeat) {
            turbo ^= t; hold &= ~t;
            hold ^= h; turbo &= ~h;
            keyMask &= ~(t | h); turboTick = 0; PushButtons(); pl->Invalidate();
        }
        return true;
    }
    void Badge(Canvas& c, int& y, const char* s, unsigned rgb) {   // label di pojok kanan atas
        int px = SCF(12), bw = pl->TextWidth(s, px, true) + 12, bh = px + 8;
        cvRRect(c, (float)(c.w - bw - 6), (float)y, (float)bw, (float)bh, 5, 0, 150, 0, 0, 0);
        text(c, c.w - bw - 6, y, bw, bh, AL_HCENTER | AL_VCENTER, s, px, true, rgb);
        y += bh + 4;
    }
    void MaskBadge(Canvas& c, int& y, const char* head, unsigned mask, unsigned rgb) {
        if (!mask) return;
        char t[96]; strcpy(t, head);
        for (int i = 0; i < NACT; ++i) if (mask & (1u << ACTS[i].id)) { strcat(t, " "); strcat(t, ACTS[i].name); }
        Badge(c, y, t, rgb);
    }
    long long t0, next; unsigned lastFc; int fpsRun, fpsDraw; long long fpsT; char fpsText[48];
    unsigned short* fimg; int fimgW, fimgH, fimgEff, fimgTw, fimgTh; unsigned fimgFc;
    double nextDraw; unsigned keyMask;
    bool menuOpen; int page, sel, waitAct; char msg[96];
    int items[16], nitems; int rx[16], ry[16], rw[16], rh[16];

    Impl(IPlatform* p) : pl(p), W(240), H(160), mode(MODE_LIST), orient(0), ngames(0), pos(0), target(0),
        gpu(false), gpuFlt(GPU_NEAREST), fltKey(false), writeLog(false), showFps(false), showLog(false), skipBios(true), dynarec(false), audioOn(true), wsola(false), autoSkip(true), skip(1), slot(1), view(0), vol(100),
        rateIdx(2), filter(0), fpsLock(0), nmap(0), t0(0), next(0), lastFc(0), fpsRun(0), fpsDraw(0), fpsT(0),
        fimg(0), fimgW(0), fimgH(0), fimgEff(-1), fimgTw(0), fimgTh(0), fimgFc(0), nextDraw(0), keyMask(0), bg(0),
        scanLevel(1), softHeld(0), menuOpen(false), page(0), sel(0), waitAct(-1), nitems(0) {
        listMsg[0] = 0; msg[0] = 0; fpsText[0] = 0; DefaultKeys(); ResetTurbo(); dcache = 4; aslow = 5;
    }
    ~Impl() { for (int i = 0; i < ngames; ++i) free(games[i].cover.px); free(fimg); free(bg); }

    // ---------- teks ----------
    void elide(const char* s, int px, bool bold, int maxw, char* out, int cap) {
        strncpy(out, s, cap - 1); out[cap - 1] = 0;
        if (pl->TextWidth(out, px, bold) <= maxw) return;
        int n = (int)strlen(out);
        while (n > 1) { --n; out[n] = 0; char t[128]; size_t tn = strlen(out); if (tn > sizeof(t) - 4) tn = sizeof(t) - 4; memcpy(t, out, tn); memcpy(t + tn, "...", 4);
            if (pl->TextWidth(t, px, bold) <= maxw) { strncpy(out, t, cap - 1); out[cap - 1] = 0; return; } }
    }
    void text(Canvas& c, int x, int y, int w, int h, int al, const char* s, int px, bool bold, unsigned rgb) { pl->DrawText(c, x, y, w, h, al, s, px, bold, rgb); }

    // ---------- pengaturan ----------
    void DefaultKeys() { nmap = 0; for (int i = 0; i < NDEFKEYS && nmap < MAXMAP; ++i) { mapKey[nmap] = DEFKEYS[i].key; mapId[nmap] = DEFKEYS[i].id; ++nmap; } }
    int KeyToId(int k) const { for (int i = 0; i < nmap; ++i) if (mapKey[i] == k) return mapId[i]; return -1; }
    void BindKey(int act, int key) {
        int id = ACTS[act].id; int j = 0;
        for (int i = 0; i < nmap; ++i) if (mapId[i] != id && mapKey[i] != key) { mapKey[j] = mapKey[i]; mapId[j] = mapId[i]; ++j; }
        nmap = j; if (nmap < MAXMAP) { mapKey[nmap] = key; mapId[nmap] = id; ++nmap; }
        SaveSettings();
    }
    void KeysText(int id, char* out) {
        out[0] = 0; int n = 0;
        for (int i = 0; i < nmap; ++i) if (mapId[i] == id) { char nm[16]; keyName(mapKey[i], nm); if (n++) strcat(out, "/"); strcat(out, nm); }
        if (!n) strcpy(out, "-");
    }
    void Load() {
        char b[2048]; int n = pl->LoadBlob("settings.ini", b, sizeof(b) - 1);
        if (n <= 0) return; b[n] = 0;
        nmap = 0; bool haveKeys = false;
        for (char* ln = strtok(b, "\n"); ln; ln = strtok(0, "\n")) {
            char* eq = strchr(ln, '='); if (!eq) continue; *eq = 0; const char* k = ln; const char* v = eq + 1; int iv = atoi(v);
            if (!strcmp(k, "gpu")) gpu = iv != 0; else if (!strcmp(k, "gpuflt")) { if (iv >= 0 && iv < GPU_COUNT) gpuFlt = iv; }
            else if (!strcmp(k, "fltkey")) fltKey = iv != 0; else if (!strcmp(k, "writelog")) writeLog = iv != 0; else if (!strcmp(k, "showfps")) showFps = iv; else if (!strcmp(k, "showlog")) showLog = iv;
            else if (!strcmp(k, "fpslock")) fpsLock = iv; else if (!strcmp(k, "skipbios")) skipBios = iv; else if (!strcmp(k, "dynarec2")) dynarec = iv != 0;
            else if (!strcmp(k, "dcache")) { if (iv >= 2 && iv <= 8) dcache = iv & ~1; }
            else if (!strcmp(k, "aslow")) { if (iv >= 0 && iv <= 10) aslow = iv; }
            else if (!strcmp(k, "audio")) audioOn = iv; else if (!strcmp(k, "wsola")) wsola = iv != 0; else if (!strcmp(k, "askip")) autoSkip = iv;
            else if (!strcmp(k, "skip")) skip = iv; else if (!strcmp(k, "slot")) slot = iv; else if (!strcmp(k, "view")) view = iv;
            else if (!strcmp(k, "vol")) vol = iv; else if (!strcmp(k, "rate")) rateIdx = iv; else if (!strcmp(k, "filter") || !strcmp(k, "filter3")) filter = iv;
            else if (!strcmp(k, "filter2")) filter = iv > 0 ? iv - 1 : 0;   // versi yang masih punya None + Nearest-neighbor
            else if (!strcmp(k, "scanlv")) scanLevel = iv;
            else if (!strcmp(k, "speed")) Emu::Get().SetSpeed(iv); else if (!strcmp(k, "orient")) orient = iv;
            else if (!strcmp(k, "turbo")) { int i = 0, a = 0, kc = 0; if (sscanf(v, "%d,%d,%d", &i, &a, &kc) == 3 && i >= 0 && i < NSLOT && a >= -1 && a < NACT) { tbAct[i] = a; tbKey[i] = kc; } }
            else if (!strcmp(k, "key")) { int kc = 0, id = 0; if (sscanf(v, "%d,%d", &kc, &id) == 2 && nmap < MAXMAP) { mapKey[nmap] = kc; mapId[nmap] = id; ++nmap; haveKeys = true; } }
        }
        if (!haveKeys) DefaultKeys();
        if (fpsLock != 0 && (fpsLock < 10 || fpsLock > 60 || fpsLock % 5)) fpsLock = 0;
        if (skip < 0 || skip > 4) skip = 1; if (autoSkip && skip == 0) skip = 1;
        if (slot < 1 || slot > 5) slot = 1; if (view != 0 && view != 3 && view != 4 && view != 5) view = 0;
        if (vol < 0) vol = 0; if (vol > 400) vol = 400; if (rateIdx < 0 || rateIdx >= NRATE) rateIdx = 2;
        if (filter < 0 || filter >= FLT_COUNT) filter = 0;
        if (scanLevel < 0 || scanLevel > 2) scanLevel = 1;
        fltSetScanLevel(scanLevel); if (orient < 0 || orient > 4) orient = 0;
    }
    void SaveSettings() {
        char b[2048]; int n = 0;
        n += sprintf(b + n, "fltkey=%d\nwritelog=%d\nshowfps=%d\nshowlog=%d\nfpslock=%d\nskipbios=%d\naudio=%d\naskip=%d\nskip=%d\nslot=%d\nview=%d\nvol=%d\nrate=%d\nfilter3=%d\nspeed=%d\norient=%d\nscanlv=%d\ndynarec2=%d\n",
            (int)fltKey, (int)writeLog, showFps, showLog, fpsLock, skipBios, audioOn, autoSkip, skip, slot, view, vol, rateIdx, filter, Emu::Get().Speed(), orient, scanLevel, (int)dynarec);
        n += sprintf(b + n, "wsola=%d\ngpu=%d\ngpuflt=%d\n", (int)wsola, (int)gpu, gpuFlt);
        for (int i = 0; i < nmap && n < 1900; ++i) n += sprintf(b + n, "key=%d,%d\n", mapKey[i], mapId[i]);
        for (int i = 0; i < NSLOT; ++i) n += sprintf(b + n, "turbo=%d,%d,%d\n", i, tbAct[i], tbKey[i]);
        n += sprintf(b + n, "dcache=%d\naslow=%d\n", dcache, aslow);
        pl->SaveBlob("settings.ini", b, n);
    }
    void Apply() {
        Emu& c = Emu::Get(); c.SetVolume(vol); c.SetAudioRate(RATES[rateIdx]); c.SetAudioOn(audioOn); c.SetWsola(wsola);
        ngba_log_enable(writeLog ? 1 : 0); c.SetDiag(writeLog); c.SetSkipBios(skipBios); c.SetDynarec(dynarec); ngba_set_jit_cache(dcache); ngba_set_audio_slow(aslow); c.SetFrameskip(autoSkip, skip, fpsLock);
    }

    // ---------- coverflow ----------
    void DrawList(Canvas& c) {
        cvFill(c, 0, 0, c.w, c.h, 0);
        int er_w = SC(64) < 28 ? 28 : SC(64), er_h = SC(54) < 24 ? 24 : SC(54);
        float ex = (float)(W - 8 - er_w), ey = (float)(H - 8 - er_h);
        cvRRect(c, ex, ey, (float)er_w, (float)er_h, 10, RGB(255, 255, 255), 28, RGB(255, 255, 255), 110, 1.5f);
        { float ccx = ex + er_w / 2.0f, ccy = ey + er_h / 2.0f, k = (float)SC(11) < 6 ? 6.0f : (float)SC(11);
          // ikon "back" melengkung ala Android
          unsigned wh = RGB(255, 255, 255);
          float tx = ccx - k * 1.15f, top = ccy - k * 0.35f, r = k * 0.65f, mx = ccx + k * 0.5f, my = top + r;
          cvLine(c, tx, top, tx + k * 0.65f, top - k * 0.65f, wh, 255, 3); cvLine(c, tx, top, tx + k * 0.65f, top + k * 0.65f, wh, 255, 3);
          cvLine(c, tx, top, mx, top, wh, 255, 3);
          float px = mx, py = top;
          for (int s = 1; s <= 10; ++s) { float a = -1.5708f + 3.14159f * s / 10.0f, nx = mx + r * (float)cos(a), ny = my + r * (float)sin(a);
              cvLine(c, px, py, nx, ny, wh, 255, 3); px = nx; py = ny; }
          cvLine(c, px, py, ccx - k * 0.5f, py, wh, 255, 3); }
        if (ngames == 0) {
            text(c, 0, 0, W, H, AL_HCENTER | AL_VCENTER, "Tidak ada game.", SCF(20), false, RGB(255, 255, 255));
            text(c, 0, SCF(26), W, H, AL_HCENTER | AL_VCENTER, "Taruh .gba di E:\\GBA\\ atau C:\\Data\\GBA\\", SCF(20), false, RGB(255, 255, 255));
            return;
        }
        int idx = (int)floor(target + 0.5f); if (idx < 0) idx = 0; if (idx > ngames - 1) idx = ngames - 1;
        int ci = (int)floor(pos + 0.5f); if (ci < 0) ci = 0; if (ci > ngames - 1) ci = ngames - 1;
        text(c, 16, SC(12), W - 32, SC(24), AL_HCENTER | AL_VCENTER, "NGBA", SCF(19), false, RGB(220, 220, 220));
        { char t[128]; elide(games[idx].title, SCF(27), true, W - 32, t, sizeof(t)); text(c, 16, SC(38), W - 32, SC(36), AL_HCENTER | AL_VCENTER, t, SCF(27), true, RGB(255, 255, 255)); }
        int cs = (int)(H * 0.67f); if ((int)(W * 0.50f) < cs) cs = (int)(W * 0.50f);
        int cx = W / 2, cy = H * 54 / 100; if (cy - cs / 2 < SC(80)) cy = SC(80) + cs / 2;
        int lo = ci - 3 < 0 ? 0 : ci - 3, hi = ci + 3 > ngames - 1 ? ngames - 1 : ci + 3;
        int order[8], no = 0; for (int i = lo; i < ci; i++) order[no++] = i; for (int i = hi; i > ci; i--) order[no++] = i; order[no++] = ci;
        for (int q = 0; q < no; ++q) {
            int i = order[q]; float off = i - pos, ao = fabs(off);
            float op = 1.0f - 0.36f * ao; if (op <= 0.01f) continue;
            float scale = 0.34f + 0.66f / (1.0f + 0.65f * ao), w = cs * scale, h = w;
            float sign = off < 0 ? -1.0f : 1.0f, dx = cs * (0.41f * ao) / (1.0f + 0.16f * ao), x = cx + sign * dx;
            float rx0 = x - w / 2, ry0 = cy - h / 2; int a = A255(op);
            if (games[i].cover.px) cvImage(c, games[i].cover, (int)rx0, (int)ry0, (int)w, (int)h, a, false, 0, 0);
            else {
                cvRRect(c, rx0, ry0, w, h, 0, RGB(55, 58, 64), a, RGB(110, 115, 125), a, 1.0f);
                cvRRect(c, rx0 + w * 0.14f, ry0 + h * 0.12f, w * 0.72f, h * 0.50f, 0, 0, 0, RGB(110, 115, 125), a, 1.0f);
                if (ao < 0.5f) text(c, (int)rx0, (int)ry0, (int)w, (int)h, AL_HCENTER | AL_VCENTER, "GBA", (int)(h * 0.2f) < 9 ? 9 : (int)(h * 0.2f), true, RGB(110, 115, 125));
            }
            if (ao <= 2.3f) {
                float refH = h * 0.18f; float ro = 0.24f - 0.08f * ao; if (ro < 0.04f) ro = 0.04f; int ra = A255(ro);
                if (games[i].cover.px) { int srcH = games[i].cover.h, stripH = (int)(srcH * 0.18f); if (stripH < 1) stripH = 1;
                    cvImage(c, games[i].cover, (int)rx0, (int)(ry0 + h + 2), (int)w, (int)refH, ra, true, srcH - stripH, srcH); }
                else cvBlend(c, (int)rx0, (int)(ry0 + h + 2), (int)w, (int)refH, RGB(45, 48, 54), ra);
            }
        }
        int pillW = SC(52), pillH = SC(9) < 5 ? 5 : SC(9), trackW = SC(160);
        float ratio = ngames > 1 ? pos / (ngames - 1) : 0.5f; if (ratio < 0) ratio = 0; if (ratio > 1) ratio = 1;
        int pillX = (W - trackW) / 2 + (int)((trackW - pillW) * ratio), pillY = H - SC(16);
        cvRRect(c, (float)pillX, (float)pillY, (float)pillW, (float)pillH, 4, RGB(110, 135, 160), A255(0.55f), RGB(180, 200, 220), A255(0.55f), 1.0f);
        if (listMsg[0]) Note(c, listMsg, false);
    }
    void Note(Canvas& c, const char* s, bool isMsg) {
        int px = SCF(17); char t[128]; elide(s, px, isMsg, W - 56, t, sizeof(t));
        int tw = pl->TextWidth(t, px, isMsg) + 32; int nh = SC(32) < 20 ? 20 : SC(32);
        float nx = (float)((W - tw) / 2), ny = (float)(H - SC(42));
        cvRRect(c, nx, ny, (float)tw, (float)nh, 9, isMsg ? RGB(36, 110, 62) : RGB(20, 22, 30), isMsg ? 245 : 240, RGB(255, 255, 255), 210, 1.5f);
        text(c, (int)nx, (int)ny, tw, nh, AL_HCENTER | AL_VCENTER, t, px, isMsg, RGB(255, 255, 255));
    }

    // ---------- game ----------
    // Saat menu terbuka game diam, jadi latar gelapnya cukup digambar sekali.
    unsigned short* bg; int bgKey[9];
    void DrawMenuBack(Canvas& c) {
        int key[9] = { c.w, c.h, view, filter, orient, showFps, showLog, skip, (int)Emu::Get().FrameCount() };
        size_t bytes = (size_t)c.stride * c.h * 2;
        if (bg && !memcmp(key, bgKey, sizeof(key))) { memcpy(c.px, bg, bytes); return; }
        DrawGame(c); cvBlend(c, 0, 0, c.w, c.h, 0, 170);
        DropBack(); bg = (unsigned short*)malloc(bytes);
        if (bg) { memcpy(bg, c.px, bytes); memcpy(bgKey, key, sizeof(key)); }
    }
    void DropBack() { free(bg); bg = 0; }
    void TargetRect(int sw, int sh, int* x, int* y, int* w, int* h) {
        if (view == 4) { *x = 0; *y = 0; *w = W; *h = H; return; }
        if (view == 5) {                                     // 4:3 seperti layar TV, di tengah
            int aw = W, ah = W * 3 / 4; if (ah > H) { ah = H; aw = H * 4 / 3; }
            *x = (W - aw) / 2; *y = (H - ah) / 2; *w = aw; *h = ah; return;
        }
        int tw = sw, th = sh;
        if (view != 3 || tw > W || th > H) { if (W * sh <= H * sw) { tw = W; th = W * sh / sw; } else { th = H; tw = H * sw / sh; } }
        *x = (W - tw) / 2; *y = (H - th) / 2; *w = tw; *h = th;
    }
    void DrawGame(Canvas& c) {
        if (!Emu::Get().Running()) cvFill(c, 0, 0, c.w, c.h, 0);
        if (Emu::Get().Running()) {
            int tx, ty, tw, th; TargetRect(NGBA_W, NGBA_H, &tx, &ty, &tw, &th);
            // hitamkan hanya tepi di luar gambar game (hemat CPU tiap frame)
            cvFill(c, 0, 0, c.w, ty, 0); cvFill(c, 0, ty + th, c.w, c.h - ty - th, 0);
            cvFill(c, 0, ty, tx, th, 0); cvFill(c, tx + tw, ty, c.w - tx - tw, th, 0);
            const unsigned short* src = Emu::Get().Frame(); int ow = 0, oh = 0;
            int eff = fltPlan(filter, NGBA_W, NGBA_H, tw, th, &ow, &oh);
            if (eff == FLT_NONE) cvBlit(c, src, NGBA_W, NGBA_W, NGBA_H, tx, ty, tw, th, false);
            else if (eff == FLT_BILINEAR) cvBlit(c, src, NGBA_W, NGBA_W, NGBA_H, tx, ty, tw, th, true);
            else {
                unsigned fc = Emu::Get().FrameCount();
                if (!(fimg && fc == fimgFc && eff == fimgEff && fimgTw == tw && fimgTh == th)) {
                    if (!fimg || fimgW != ow || fimgH != oh) { free(fimg); fimg = (unsigned short*)malloc((size_t)ow * oh * 2); fimgW = ow; fimgH = oh; }
                    if (fimg) { fltRun(eff, src, NGBA_W, NGBA_W, NGBA_H, fimg, ow, ow, oh); fimgFc = fc; fimgEff = eff; fimgTw = tw; fimgTh = th; }
                }
                if (fimg) cvBlit(c, fimg, ow, ow, oh, tx, ty, tw, th, fltSmooth(eff) && (ow != tw || oh != th));
            }
        }
        DrawOverlay(c);
    }
    void DrawOverlay(Canvas& c) {
        if (showFps && fpsText[0]) {
            int px = SCF(14); int tw = pl->TextWidth(fpsText, px, true) + 12, th = px + 8;
            cvRRect(c, 6, 6, (float)tw, (float)th, 5, 0, 150, 0, 0, 0);
            text(c, 6, 6, tw, th, AL_HCENTER | AL_VCENTER, fpsText, px, true, RGB(120, 255, 120));
        }
        {   int y = 6;
            if (toast[0] && pl->NowUs() < toastEnd) Badge(c, y, toast, RGB(255, 255, 255));
            MaskBadge(c, y, "TURBO", turbo, RGB(255, 200, 80));
            MaskBadge(c, y, "HOLD", hold, RGB(120, 200, 255));
        }
        if (showLog) { char b[96]; sprintf(b, "frame:%u tombol:%x skip:%d", Emu::Get().FrameCount(), keyMask, skip);
            int ly = 6 + (showFps ? SCF(14) + 10 : 0); text(c, 7, 7 + ly, W, 16, AL_LEFT, b, SCF(12), false, RGB(0, 0, 0)); text(c, 6, 6 + ly, W, 16, AL_LEFT, b, SCF(12), false, RGB(255, 255, 120)); }
    }
    void PushButtons() {
        for (int id = 0; id < 12; ++id) Emu::Get().SetButton(id, ((keyMask | hold | (((turboTick / 3) & 1) ? 0u : turbo)) >> id) & 1);
    }
    void Launch(int gi) {
        listMsg[0] = 0;
        const char* path = games[gi].path;
        char romDir[260]; strncpy(romDir, path, sizeof(romDir) - 1); romDir[sizeof(romDir) - 1] = 0;
        char* sl = strrchr(romDir, '/'); char* sl2 = strrchr(romDir, '\\'); if (sl2 > sl) sl = sl2; if (sl) *sl = 0;
        char base[260]; strcpy(base, romDir);
        int bl = (int)strlen(base); if (bl >= 5 && (!strcmp(base + bl - 5, "/roms") || !strcmp(base + bl - 5, "\\roms") || !strcmp(base + bl - 5, "/ROMS"))) base[bl - 5] = 0;
        char bios[300], saves[300]; sprintf(bios, "%s/bios", base); sprintf(saves, "%s/saves", base);
        pl->MakeDirs(bios); pl->MakeDirs(saves);
        Apply();
        pl->Log("Memuat ROM:"); pl->Log(path);
        if (!Emu::Get().Load(path, bios, saves)) { pl->Log("ROM gagal:"); pl->Log(Emu::Get().Error()); strcpy(listMsg, "Gagal: "); strncat(listMsg, Emu::Get().Error(), sizeof(listMsg) - strlen(listMsg) - 1); pl->Invalidate(); return; }
        pl->Log("ROM berjalan");
        mode = MODE_GAME; menuOpen = false; keyMask = 0; turbo = hold = 0; toast[0] = 0; fpsT = 0; fpsText[0] = 0; fpsRun = fpsDraw = 0; nextDraw = 0;
        t0 = pl->NowUs(); next = 0; lastFc = Emu::Get().FrameCount();
        PushButtons(); pl->SetTimer(1); pl->Invalidate();
    }
    void StopGame() {
        DropBack();
        pl->SetTimer(0); keyMask = 0; turbo = hold = 0; PushButtons(); Emu::Get().Unload(); mode = MODE_LIST; menuOpen = false; pl->Invalidate();
    }
    void GameTick() {
        if (menuOpen || !Emu::Get().Running()) { pl->SetTimer(0); return; }
        Emu::Get().SetDiag(writeLog);
        static long long usDraw = 0, usSkip = 0; static int nDraw = 0, nSkip = 0;
        static long long usShow = 0; static int nShow = 0;
        long long now = pl->NowUs() - t0; long long step = (long long)(1000000.0 / Emu::Get().Fps()); int caught = 0;
        while (now >= next && caught < 2) {
            Emu::Get().HintLate((now - next) > step);       // tertinggal lebih dari 1 frame
            if (caught == 0 && now - next >= step) Emu::Get().SkipRender();   // frame susulan: tidak akan tampil
            if (turbo) { ++turboTick; PushButtons(); }
            unsigned before = Emu::Get().FrameCount(); long long a = pl->NowUs();
            Emu::Get().RunFrame();
            a = pl->NowUs() - a;
            if (Emu::Get().FrameCount() != before) { usDraw += a; ++nDraw; } else { usSkip += a; ++nSkip; }
            ++fpsRun; ++caught; next += step;
            if (now - next > 100000) next = now; now = pl->NowUs() - t0;
            if (Emu::Get().FrameCount() != before) break;   // tampilkan dulu; jangan timpa gambar yang belum tampil
        }
        if (!writeLog) { usDraw = usSkip = usShow = 0; nDraw = nSkip = nShow = 0; }
        else {  // catat FPS ke ngba.log tiap 5 detik; menulis file bisa membuat gambar tersendat sesaat
            static long long at = 0; static unsigned fc0 = 0; static int run = 0;
            long long t = pl->NowUs(); run += caught;
            if (at == 0 || t - at > 10000000) { at = t; fc0 = Emu::Get().FrameCount(); run = 0; }
            else if (t - at >= 5000000) {
                double sec = (t - at) / 1000000.0; char m[80];
                sprintf(m, "FPS game %d gambar %d layar %dx%d view %d filter %d", (int)(run / sec + 0.5),
                        (int)((Emu::Get().FrameCount() - fc0) / sec + 0.5), W, H, view, filter);
                pl->Log(m);
                sprintf(m, "Waktu/frame: digambar %d ms, dilewati %d ms, idle %08x",
                        nDraw ? (int)(usDraw / nDraw / 1000) : 0, nSkip ? (int)(usSkip / nSkip / 1000) : 0, ngba_idle_loop());
                pl->Log(m);
                sprintf(m, "Dynarec: cache dikosongkan %u kali", ngba_flush_count()); pl->Log(m);
                sprintf(m, "Tampil %d fps, %d ms per gambar", (int)(nShow / sec + 0.5), nShow ? (int)(usShow / nShow / 1000) : 0);
                pl->Log(m); usDraw = usSkip = usShow = 0; nDraw = nSkip = nShow = 0;
                at = t; fc0 = Emu::Get().FrameCount(); run = 0;
            }
        }
        unsigned fc = Emu::Get().FrameCount();
        if (fc != lastFc) {
            lastFc = fc; bool draw = true;
            if (fpsLock > 0 && !Emu::Get().LockCore()) {
                double nowMs = (double)now / 1000.0, period = 1000.0 / fpsLock;
                if (nowMs + 1.0 < nextDraw) draw = false; else nextDraw = (nowMs - nextDraw > period) ? nowMs + period : nextDraw + period;
            }
            if (draw) {
                ++fpsDraw;
                long long a = pl->NowUs(); pl->Present();
                usShow += pl->NowUs() - a; ++nShow;
            }
        }
        if (showFps) {
            long long ms = now / 1000;
            if (fpsT == 0) { fpsT = ms; fpsRun = fpsDraw = 0; }
            else if (ms - fpsT >= 1000) {
                double sec = (ms - fpsT) / 1000.0; int run = (int)(fpsRun / sec + 0.5), drw = (int)(fpsDraw / sec + 0.5);
                fpsT = ms; fpsRun = fpsDraw = 0; char t[48];
                if (fpsLock > 0) sprintf(t, "FPS %d  (game %d)", drw, run); else sprintf(t, "FPS %d  (gambar %d)", run, drw);
                if (strcmp(t, fpsText)) { strcpy(fpsText, t); pl->Invalidate(); }
            }
        }
        int wait = (int)((next - now) / 1000); pl->SetTimer(wait < 1 ? 1 : (wait > 20 ? 20 : wait));
    }

    // ---------- menu ----------
    const char* PageTitle() {
        switch (page) { case 6: return "Emulasi"; case 1: return "Video"; case 2: return "Audio"; case 3: return "Atur tombol"; case 4: return "Atur tombol fisik"; case 7: return "Tombol turbo"; case 8: return "Tombol hold"; }
        return "Menu";
    }
    void LayoutMenu() {
        int n = 0; int* ids = items;
        if (page == 0) { int a[] = { MI_RESUME, MI_SAVE, MI_LOAD, MI_SLOT, MI_CPU, MI_VIDEO, MI_AUDIO, MI_CONTROLS, MI_EXIT }; for (int i = 0; i < 9; ++i) ids[n++] = a[i]; }
        else if (page == 6) { int a[] = { MI_GPU, MI_GPUFLT, MI_DYNAREC, MI_DCACHE, MI_CLOCK, MI_SKIPBIOS, MI_LOG, MI_WRITELOG, MI_BACK }; for (int i = 0; i < 9; ++i) ids[n++] = a[i]; }
        else if (page == 1) { int a[] = { MI_VIEW, MI_ORIENT, MI_FILTER, MI_SCANLV, MI_ASKIP, MI_SKIP, MI_FPSLOCK, MI_FPS, MI_BACK }; for (int i = 0; i < 9; ++i) ids[n++] = a[i]; }
        else if (page == 2) { int a[] = { MI_VOLP, MI_VOL, MI_AUDIOON, MI_RATE, MI_WSOLA, MI_ASLOW, MI_BACK }; for (int i = 0; i < 7; ++i) ids[n++] = a[i]; }
        else if (page == 3) { int a[] = { MI_KEYS, MI_TURBO, MI_HOLD, MI_FLTKEY, MI_BACK }; for (int i = 0; i < 5; ++i) ids[n++] = a[i]; }
        else if (page == 7) { for (int i = 0; i < NTURBO; ++i) { ids[n++] = MI_TB0 + i; ids[n++] = MI_TK0 + i; } ids[n++] = MI_BACK; }
        else if (page == 8) { for (int i = NTURBO; i < NSLOT; ++i) { ids[n++] = MI_TB0 + i; ids[n++] = MI_TK0 + i; } ids[n++] = MI_BACK; }
        else { for (int i = 0; i < NACT; ++i) ids[n++] = MI_KEY0 + i; ids[n++] = MI_KEYRESET; ids[n++] = MI_BACK; }
        nitems = n;
        int cols = (page == 4) ? 2 : 1, rows = (n + cols - 1) / cols;
        int rowh = H / (rows + 2); if (rowh > SC(46)) rowh = SC(46);
        int total = rowh * rows, pw = W * 9 / 10, x = (W - pw) / 2;
        int y0 = (H - total - SC(78)) / 2 + SC(34); if (y0 < SC(34)) y0 = SC(34);
        int colW = (pw - 16) / cols;
        for (int i = 0; i < n; ++i) { int col = i / rows, row = i % rows;
            rx[i] = x + 8 + col * colW; ry[i] = y0 + row * rowh; rw[i] = colW - (cols > 1 ? 4 : 0); rh[i] = rowh - 4; }
        if (sel >= n) sel = 0;
    }
    void ItemText(int id, char* o) {
        if (id >= MI_KEY0 && id < MI_KEY0 + NACT) { int a = id - MI_KEY0; if (waitAct == a) sprintf(o, "%s: tekan tombol...", ACTS[a].name); else { char k[64]; KeysText(ACTS[a].id, k); sprintf(o, "%s: %s", ACTS[a].name, k); } return; }
        if (id >= MI_TB0 && id < MI_TB0 + NSLOT) { int i = id - MI_TB0; sprintf(o, "%s %d: %s", SlotName(i), i % NTURBO + 1, tbAct[i] < 0 ? "Mati" : ACTS[tbAct[i]].name); return; }
        if (id >= MI_TK0 && id < MI_TK0 + NSLOT) { int i = id - MI_TK0; char k[32]; if (tbKey[i]) keyName(tbKey[i], k); else strcpy(k, "bawaan");
            if (waitTurbo == i) sprintf(o, "Tombol %s %d: tekan...", SlotName(i), i % NTURBO + 1); else sprintf(o, "Tombol %s %d: %s", SlotName(i), i % NTURBO + 1, k); return; }
        Emu& e = Emu::Get();
        switch (id) {
        case MI_TURBO: strcpy(o, "Tombol turbo  >"); break;
        case MI_HOLD: strcpy(o, "Tombol hold  >"); break;
        case MI_RESUME: strcpy(o, "Lanjutkan game"); break;
        case MI_SAVE: sprintf(o, "Simpan state (slot %d)", slot); break;
        case MI_LOAD: { char p[360]; e.StatePath(slot, p, sizeof(p)); FILE* f = fopen(p, "rb"); sprintf(o, "Muat state (slot %d)%s", slot, f ? "" : " - kosong"); if (f) fclose(f); break; }
        case MI_SLOT: sprintf(o, "Slot state: %d", slot); break;
        case MI_CPU: strcpy(o, "Emulasi  >"); break;
        case MI_VIDEO: strcpy(o, "Video  >"); break;
        case MI_AUDIO: strcpy(o, "Audio  >"); break;
        case MI_CONTROLS: strcpy(o, "Atur tombol  >"); break;
        case MI_EXIT: strcpy(o, "Keluar ke daftar game"); break;
        case MI_VIEW:
            if (view == 3) strcpy(o, "Tampilan: Native (240x160)");
            else if (view == 4) strcpy(o, "Tampilan: Regang penuh");
            else if (view == 5) { int x, y, w, h; TargetRect(240, 160, &x, &y, &w, &h); sprintf(o, "Tampilan: 4:3 (%dx%d)", w, h); }
            else { int x, y, w, h; TargetRect(240, 160, &x, &y, &w, &h); sprintf(o, "Tampilan: Penuh 3:2 (%dx%d)", w, h); }
            break;
        case MI_ORIENT: sprintf(o, "Orientasi layar: %s", ORIENT_NAME[orient]); break;
        case MI_FILTER: sprintf(o, "Filter: %s", fltName(filter)); break;
        case MI_SCANLV: sprintf(o, "Level Scanlines: %s", scanLevel == 0 ? "Tipis" : scanLevel == 2 ? "Tebal" : "Sedang"); break;
        case MI_ASKIP: sprintf(o, "Frameskip Auto: %s", autoSkip ? "ON" : "OFF"); break;
        case MI_SKIP: { const char* n[5] = { "Mati", "1", "2", "3", "1.5" }; sprintf(o, "Frameskip: %s", n[skip]); break; }
        case MI_FPSLOCK: if (fpsLock > 0) sprintf(o, "Kunci FPS: %d FPS", fpsLock); else strcpy(o, "Kunci FPS: OFF"); break;
        case MI_FPS: sprintf(o, "Tampilkan FPS: %s", showFps ? "ON" : "OFF"); break;
        case MI_VOLP: sprintf(o, "Tingkat suara: %s", vol == 0 ? "Mati" : vol == 50 ? "Kecil" : vol == 100 ? "Sedang" : vol == 200 ? "Tinggi" : "Manual"); break;
        case MI_VOL: sprintf(o, "Volume: %d%%", vol); break;
        case MI_AUDIOON: sprintf(o, "Suara: %s", audioOn ? "ON" : "OFF"); break;
        case MI_RATE: sprintf(o, "Laju suara: %d Hz", RATES[rateIdx]); break;
        case MI_WSOLA: sprintf(o, "WSOLA: %s", wsola ? "ON" : "OFF"); break;
        case MI_FLTKEY: sprintf(o, "Tombol Filter #/J: %s", fltKey ? "ON" : "OFF"); break;
        case MI_KEYS: strcpy(o, "Atur tombol fisik  >"); break;
        case MI_GPU: sprintf(o, "OpenGL ES 1.1 (GPU): %s", gpu ? "ON" : "OFF"); break;
        case MI_GPUFLT: { const char* n[GPU_COUNT] = { "None", "Nearest-neighbor", "Linear", "Scale2x", "Scale3x" }; sprintf(o, "Filter GPU: %s", n[gpuFlt]); break; }
        case MI_DCACHE: sprintf(o, "Cache Dynarec: %d MB", dcache); break;
        case MI_ASLOW: sprintf(o, "Anti-kresek audio: %d%%", aslow); break;
        case MI_DYNAREC: sprintf(o, "Dynarec: %s", dynarec ? "ON" : "OFF"); break;
        case MI_CLOCK: sprintf(o, "Kecepatan emulasi: %d%%", e.Speed()); break;
        case MI_SKIPBIOS: sprintf(o, "Lewati intro BIOS*: %s", skipBios ? "ON" : "OFF"); break;
        case MI_WRITELOG: sprintf(o, "Penulisan Log: %s", writeLog ? "ON" : "OFF"); break;
        case MI_LOG: sprintf(o, "Tampilkan log: %s", showLog ? "ON" : "OFF"); break;
        case MI_BACK: strcpy(o, "<  Kembali"); break;
        case MI_KEYRESET: strcpy(o, "Kembalikan default"); break;
        default: o[0] = 0;
        }
    }
    void OpenMenu() { if (menuOpen) return; menuOpen = true; msg[0] = 0; waitAct = -1; pl->SetTimer(0); keyMask = 0; PushButtons(); GoPage(0, 0); }
    void CloseMenu() {
        if (!menuOpen) return; menuOpen = false; msg[0] = 0; waitAct = -1; SaveSettings();
        next = pl->NowUs() - t0; fpsT = 0; pl->SetTimer(1); pl->Invalidate();
    }
    void GoPage(int p, int s) { page = p; sel = s; waitAct = -1; waitTurbo = -1; msg[0] = 0; LayoutMenu(); pl->Invalidate(); }
    void BackPage() { if (page == 6) GoPage(0, 4); else if (page == 1) GoPage(0, 5); else if (page == 2) GoPage(0, 6); else if (page == 3) GoPage(0, 7); else if (page == 4) GoPage(3, 0); else if (page == 7) GoPage(3, 1); else if (page == 8) GoPage(3, 2); }
    void Activate(int id) {
        if (id >= MI_KEY0 && id < MI_KEY0 + NACT) { waitAct = id - MI_KEY0; msg[0] = 0; pl->Invalidate(); return; }
        if (id >= MI_TB0 && id < MI_TB0 + NSLOT) { StepTurbo(id - MI_TB0, 1); SaveSettings(); pl->Invalidate(); return; }
        if (id >= MI_TK0 && id < MI_TK0 + NSLOT) { waitTurbo = id - MI_TK0; msg[0] = 0; pl->Invalidate(); return; }
        Emu& e = Emu::Get();
        switch (id) {
        case MI_TURBO: GoPage(7, 0); return; case MI_HOLD: GoPage(8, 0); return;
        case MI_RESUME: CloseMenu(); return;
        case MI_SAVE: if (e.SaveState(slot)) sprintf(msg, "State disimpan di slot %d", slot); else strcpy(msg, "Gagal menyimpan state"); pl->Invalidate(); return;
        case MI_LOAD: if (e.LoadState(slot)) { CloseMenu(); } else sprintf(msg, "Slot %d kosong / gagal dimuat", slot); pl->Invalidate(); return;
        case MI_SLOT: slot = slot % 5 + 1; msg[0] = 0; break;
        case MI_CPU: GoPage(6, 0); return; case MI_VIDEO: GoPage(1, 0); return; case MI_AUDIO: GoPage(2, 0); return;
        case MI_CONTROLS: GoPage(3, 0); return; case MI_FLTKEY: fltKey = !fltKey; break; case MI_KEYS: GoPage(4, 0); return; case MI_BACK: BackPage(); return;
        case MI_KEYRESET: DefaultKeys(); SaveSettings(); strcpy(msg, "Tombol dikembalikan ke default"); pl->Invalidate(); return;
        case MI_VIEW: view = (view == 0) ? 5 : (view == 5 ? 3 : (view == 3 ? 4 : 0)); break;
        case MI_ORIENT: StepOrient(1); break;
        case MI_FILTER: filter = (filter + 1) % FLT_COUNT; fimgEff = -1; break;
        case MI_SCANLV: StepScanLevel(1); break;
        case MI_ASKIP: autoSkip = !autoSkip; if (autoSkip) skip = 1; break;
        case MI_SKIP: { static const int ORDER[5] = { 0, 1, 4, 2, 3 }, AORDER[4] = { 1, 4, 2, 3 };
            const int* o = autoSkip ? AORDER : ORDER; int n = autoSkip ? 4 : 5, k = 0; while (k < n && o[k] != skip) ++k; skip = o[(k + 1) % n]; break; }
        case MI_FPSLOCK: StepFpsLock(1); break;
        case MI_FPS: showFps = !showFps; fpsT = 0; break;
        case MI_VOL: vol = vol >= 400 ? 0 : StepVol(vol, 1); break;
        case MI_VOLP: vol = vol < 50 ? 50 : vol < 100 ? 100 : vol < 200 ? 200 : 50; break;
        case MI_AUDIOON: audioOn = !audioOn; break;
        case MI_WSOLA: wsola = !wsola; break;
        case MI_RATE: rateIdx = (rateIdx + 1) % NRATE; break;
        case MI_CLOCK: e.SetSpeed(StepSpeed(e.Speed(), 1)); break;
        case MI_SKIPBIOS: skipBios = !skipBios; break;
        case MI_DYNAREC: dynarec = !dynarec; break;
        case MI_GPU: gpu = !gpu; DropBack(); break;
        case MI_GPUFLT: gpuFlt = (gpuFlt + 1) % GPU_COUNT; break;
        case MI_DCACHE: StepCache(1); break;
        case MI_ASLOW: StepSlow(1); break;
        case MI_LOG: showLog = !showLog; break;
        case MI_WRITELOG: writeLog = !writeLog; break;
        case MI_EXIT: SaveSettings(); StopGame(); return;
        }
        Apply(); SaveSettings(); pl->Invalidate();
    }
    static int StepVol(int v, int dir) { if (dir > 0) v = v < 10 ? v + 1 : (v / 5 + 1) * 5; else v = v <= 10 ? v - 1 : ((v + 4) / 5 - 1) * 5; return v < 0 ? 0 : (v > 400 ? 400 : v); }
    static int StepSpeed(int cur, int dir) { int idx = 0, best = 9999; for (int i = 0; i < NSPEED; ++i) { int d = cur - SPEEDS[i]; if (d < 0) d = -d; if (d < best) { best = d; idx = i; } } return SPEEDS[(idx + dir + NSPEED) % NSPEED]; }
    void StepFpsLock(int dir) { int i = fpsLock / 5; i += (dir < 0 ? -1 : 1); if (i == 1) i = (dir < 0 ? 0 : 2); if (i > 12) i = 0; if (i < 0) i = 12; fpsLock = i * 5; nextDraw = 0; }
    void StepOrient(int dir) { orient = (orient + (dir < 0 ? 4 : 1)) % 5; pl->SetOrientation(orient); }

    void NavStep(int k) {
        int n = nitems; if (n <= 0) return; int id = (sel >= 0 && sel < n) ? items[sel] : -1;
        if (k == KC_UP) sel = (sel + n - 1) % n; else if (k == KC_DOWN) sel = (sel + 1) % n;
        else if (k == KC_LEFT || k == KC_RIGHT) {
            int d = (k == KC_RIGHT) ? 1 : -1;
            if (page == 4) { int rows = (n + 1) / 2; sel = (sel + rows) % (rows * 2); if (sel >= n) sel = n - 1; }
            else if (id >= MI_TB0 && id < MI_TB0 + NSLOT) { StepTurbo(id - MI_TB0, d); SaveSettings(); }
            else if (id == MI_VOL) { vol = StepVol(vol, d); Apply(); SaveSettings(); }
            else if (id == MI_VOLP) { if (d > 0) vol = vol < 50 ? 50 : vol < 100 ? 100 : 200; else vol = vol > 100 ? 100 : vol > 50 ? 50 : 25; Apply(); SaveSettings(); }
            else if (id == MI_AUDIOON) { audioOn = !audioOn; Apply(); SaveSettings(); }
            else if (id == MI_WSOLA) { wsola = !wsola; Apply(); SaveSettings(); }
            else if (id == MI_GPU) { gpu = !gpu; SaveSettings(); }
            else if (id == MI_GPUFLT) { gpuFlt = (gpuFlt + (d > 0 ? 1 : GPU_COUNT - 1)) % GPU_COUNT; SaveSettings(); }
            else if (id == MI_DCACHE) { StepCache(d); Apply(); SaveSettings(); }
            else if (id == MI_ASLOW) { StepSlow(d); Apply(); SaveSettings(); }
            else if (id == MI_RATE) { rateIdx = (rateIdx + (d > 0 ? 1 : NRATE - 1)) % NRATE; Apply(); SaveSettings(); }
            else if (id == MI_FPSLOCK) { StepFpsLock(d); Apply(); SaveSettings(); }
            else if (id == MI_CLOCK) { Emu::Get().SetSpeed(StepSpeed(Emu::Get().Speed(), d)); SaveSettings(); }
            else if (id == MI_FILTER) { filter = (filter + d + FLT_COUNT) % FLT_COUNT; fimgEff = -1; Apply(); SaveSettings(); }
            else if (id == MI_ORIENT) { StepOrient(d); SaveSettings(); }
            else if (id == MI_SCANLV) { StepScanLevel(d); SaveSettings(); }
        }
        pl->Invalidate();
    }
    void MenuKey(int k, bool down, bool repeat) {
        if (!down) return;
        bool reserved = (k == KC_BACK || k == KC_ESC || k == KC_MENU || k == KC_SOFTL || k == KC_SOFTR);
        if (waitTurbo >= 0) {
            if (repeat) return;
            const int i = waitTurbo; waitTurbo = -1;
            if (k == KC_MENU || k == KC_ESC) strcpy(msg, "Dibatalkan");
            else {   // tekan tombol aksinya sendiri = kembali ke bawaan
                tbKey[i] = (tbAct[i] >= 0 && KeyToId(k) == ACTS[tbAct[i]].id) ? 0 : k; turbo = hold = 0; SaveSettings();
                char nm[32]; keyName(k, nm); sprintf(msg, "%s %d = %s", SlotName(i), i % NTURBO + 1, nm);
            }
            pl->Invalidate(); return;
        }
        if (waitAct >= 0) {
            if (repeat) return;
            if (k == KC_MENU || k == KC_ESC) { waitAct = -1; strcpy(msg, "Dibatalkan"); }
            else { int a = waitAct; BindKey(a, k); waitAct = -1; char nm[16]; keyName(k, nm); sprintf(msg, "%s = %s", ACTS[a].name, nm); }
            pl->Invalidate(); return;
        }
        if (k == KC_UP || k == KC_DOWN) { NavStep(k); return; }
        if (k == KC_LEFT || k == KC_RIGHT) { int id = (sel >= 0 && sel < nitems) ? items[sel] : -1; if (!repeat || id == MI_VOL || id == MI_CLOCK) NavStep(k); return; }
        if (repeat) return;
        int id = (sel >= 0 && sel < nitems) ? items[sel] : -1;
        if (k == KC_ENTER || k == KC_SELECT) { if (id >= 0) Activate(id); }
        else if (reserved) { if (page != 0) BackPage(); else CloseMenu(); }
        pl->Invalidate();
    }
    void DrawMenu(Canvas& c) {
        if (!menuOpen || nitems == 0) return;
        int px0 = rx[0], py0 = ry[0], px1 = rx[0] + rw[0], py1 = ry[0] + rh[0];
        for (int i = 0; i < nitems; ++i) { if (rx[i] < px0) px0 = rx[i]; if (ry[i] < py0) py0 = ry[i]; if (rx[i] + rw[i] > px1) px1 = rx[i] + rw[i]; if (ry[i] + rh[i] > py1) py1 = ry[i] + rh[i]; }
        int panX = px0 - SC(8), panY = py0 - SC(34), panW = (px1 - px0) + 2 * SC(8), panH = (py1 - py0) + SC(34) + SC(10);
        cvRRect(c, (float)panX, (float)panY, (float)panW, (float)panH, 10, RGB(28, 30, 38), 255, RGB(120, 120, 130), 255, 1.0f);
        text(c, panX, panY + 2, panW, SC(30), AL_HCENTER | AL_VCENTER, PageTitle(), SCF(19), true, RGB(200, 210, 255));
        int fpx = SCF(20);
        for (int i = 0; i < nitems; ++i) {
            bool s = (i == sel), waiting = (items[i] >= MI_KEY0 && items[i] - MI_KEY0 == waitAct);
            unsigned fill = waiting ? RGB(150, 90, 40) : (s ? RGB(60, 90, 170) : RGB(44, 46, 58));
            cvRRect(c, (float)rx[i], (float)ry[i], (float)rw[i], (float)rh[i], 8, fill, 255, s ? RGB(255, 255, 255) : RGB(70, 72, 84), 255, 1.0f);
            char t[96], e[128]; ItemText(items[i], t);
            bool dim = (items[i] == MI_ASKIP || items[i] == MI_SKIP) && fpsLock > 0;
            elide(t, fpx, true, rw[i] - 20, e, sizeof(e));
            text(c, rx[i] + 12, ry[i], rw[i] - 20, rh[i], AL_LEFT | AL_VCENTER, e, fpx, true, dim ? RGB(120, 122, 134) : RGB(255, 255, 255));
        }
        char note[128]; bool isMsg = msg[0] != 0; note[0] = 0;
        if (isMsg) strcpy(note, msg);
        else if (waitAct >= 0) sprintf(note, "Tekan tombol untuk %s (tombol apa saja)", ACTS[waitAct].name);
        else if (page == 1) { int cid = (sel >= 0 && sel < nitems) ? items[sel] : -1;
            strcpy(note, cid == MI_FILTER ? "Kiri/kanan = ganti filter. Scale2x/3x berat" : cid == MI_SCANLV ? "Hanya berlaku untuk Scanlines dan Scanlines Vivid" : cid == MI_ORIENT ? "Kiri/kanan = ganti orientasi layar" : cid == MI_FPSLOCK ? "Hemat CPU di 60/30/20/15/10; lainnya hanya batasi tampilan" : ""); }
        else if (waitTurbo >= 0) strcpy(note, "Tekan tombol fisik yang diinginkan");
        else if (page == 8) strcpy(note, "Pilih aksi. Di game: tekan 1x tahan, 1x lagi lepas");
        else if (page == 7) strcpy(note, "Pilih aksi. Di game: tekan 1x jalan, 1x lagi stop");
        else if (page == 4) strcpy(note, "Pilih aksi, lalu tekan tombol fisik");
        else if (page == 6) strcpy(note, "GPU ON: Filter di menu Video diabaikan. *muat ulang game");
        if (note[0]) Note(c, note, isMsg);
    }

    // ---------- tombol ----------
    int SwapDir(int k) const {
        bool flip = (orient == 3 || orient == 4);
        if (!flip) return k;
        return k == KC_UP ? KC_DOWN : k == KC_DOWN ? KC_UP : k == KC_LEFT ? KC_RIGHT : k == KC_RIGHT ? KC_LEFT : k;
    }
    void ListKey(int k, bool down, bool repeat) {
        if (!down) return;
        listMsg[0] = 0;
        if (k == KC_LEFT && ngames) { target = floor(target + 0.5f) - 1; if (target < 0) target = 0; pl->SetTimer(33); }
        else if (k == KC_RIGHT && ngames) { target = floor(target + 0.5f) + 1; if (target > ngames - 1) target = (float)(ngames - 1); pl->SetTimer(33); }
        else if (repeat) {}
        else if ((k == KC_ENTER || k == KC_SELECT) && ngames) { int i = (int)floor(target + 0.5f); if (i < 0) i = 0; if (i > ngames - 1) i = ngames - 1; Launch(i); return; }
        else if (k == KC_BACK || k == KC_ESC || k == KC_SOFTR) { pl->Quit(); return; }
        pl->Invalidate();
    }
    void ListTick() {
        float d = target - pos;
        if (fabs(d) < 0.01f) { pos = target; pl->SetTimer(0); pl->Invalidate(); return; }
        pos += d * 0.3f; pl->Invalidate(); pl->SetTimer(33);
    }
};

NgbaUi::NgbaUi(IPlatform* p) : d(new Impl(p)) {}
NgbaUi::~NgbaUi() { delete d; }
void NgbaUi::Init() {
    d->Load(); d->ngames = d->pl->ScanGames(d->games, MAX_GAMES); d->pos = d->target = 0;
    d->pl->SetOrientation(d->orient); d->Apply();
}
bool NgbaUi::Flip() const { return d->orient == 3 || d->orient == 4; }
void NgbaUi::Shutdown() { if (d->mode == MODE_GAME) d->StopGame(); d->SaveSettings(); }
void NgbaUi::Resize(int w, int h) {
    d->W = w; d->H = h; g_ui = w < h ? w : h; if (g_ui < 120) g_ui = 120;
    if (d->menuOpen) d->LayoutMenu();
    d->fimgEff = -1; d->pl->Invalidate();
}
void NgbaUi::OpenMenu() { d->OpenMenu(); }
void NgbaUi::Pause() { if (d->mode == MODE_GAME) d->OpenMenu(); }
void NgbaUi::GoPage(int page, int sel) { d->GoPage(page, sel); }
void NgbaUi::Key(int code, bool down, bool repeat) {
    int k = d->SwapDir(code);
    if (d->mode == MODE_LIST) { d->ListKey(k, down, repeat); return; }
    if (d->menuOpen) { d->MenuKey(k, down, repeat); return; }
    if (code == KC_SOFTL || code == KC_SOFTR) {       // kedua soft key sekaligus = selalu buka menu
        const int bit = code == KC_SOFTL ? 1 : 2;
        d->softHeld = down ? (d->softHeld | bit) : (d->softHeld & ~bit);
        if (d->softHeld == 3) { d->softHeld = 0; d->OpenMenu(); return; }
    }
    if (d->TurboKey(k, down, repeat)) return;
    const bool mapped = d->KeyToId(k) >= 0;             // Clear/soft key yang dipasang tidak membuka menu
    bool reserved = code == KC_ESC || code == KC_MENU || (!mapped && (code == KC_BACK || code == KC_SOFTL || code == KC_SOFTR));
    if (reserved) { if (down && !repeat) d->OpenMenu(); return; }
    if (!mapped && (k == KC_VOLUP || k == KC_VOLDOWN)) {   // tombol volume fisik (bila tidak dipetakan ke tombol game)
        if (down) {
            int v = d->vol + (k == KC_VOLUP ? 10 : -10); d->vol = v < 0 ? 0 : (v > 400 ? 400 : v);
            Emu::Get().SetVolume(d->vol); d->SaveSettings();
            sprintf(d->toast, "Volume %d%%", d->vol); d->toastEnd = d->pl->NowUs() + 1500000; d->pl->Invalidate();
        }
        return;
    }
    if (d->fltKey && (code == KC_HASH || code == 'J')) {          // ganti filter saat bermain
        if (down && !repeat) { d->filter = (d->filter + 1) % FLT_COUNT; d->fimgEff = -1; d->SaveSettings();
            sprintf(d->toast, "%s", fltName(d->filter)); d->toastEnd = d->pl->NowUs() + 1500000; d->pl->Invalidate(); }
        return;
    }
    int id = d->KeyToId(k);
    if (id < 0 || id > 11) return;
    if (repeat) return;
    if (down) d->keyMask |= 1u << id; else d->keyMask &= ~(1u << id);
    d->PushButtons();
}
bool NgbaUi::GpuFrame(GpuInfo& g, Canvas& ov) {
    if (!d->gpu || d->mode != MODE_GAME || d->menuOpen || !Emu::Get().Running()) return false;
    g.src = Emu::Get().Frame(); g.sw = NGBA_W; g.sh = NGBA_H; g.filter = d->gpuFlt; g.flip = Flip();
    if (g.filter == GPU_NONE) { g.w = g.sw; g.h = g.sh; g.x = (d->W - g.w) / 2; g.y = (d->H - g.h) / 2; }
    else d->TargetRect(g.sw, g.sh, &g.x, &g.y, &g.w, &g.h);
    g.overlay = (d->showFps && d->fpsText[0]) || d->showLog || d->turbo || d->hold || (d->toast[0] && d->pl->NowUs() < d->toastEnd);
    if (g.overlay) { cvFill(ov, 0, 0, ov.w, ov.h, 0); d->DrawOverlay(ov); }
    return true;
}
void NgbaUi::GpuFailed() {
    d->gpu = false; d->SaveSettings();
    strcpy(d->toast, "GPU gagal, pakai CPU"); d->toastEnd = d->pl->NowUs() + 3000000;
}
void NgbaUi::Tick() { if (d->mode == MODE_GAME) d->GameTick(); else d->ListTick(); }
void NgbaUi::Render(Canvas& c) {
    if (d->mode == MODE_LIST && !d->menuOpen) d->DrawList(c);
    else if (d->menuOpen && d->nitems) { d->DrawMenuBack(c); d->DrawMenu(c); }
    else { d->DropBack(); d->DrawGame(c); }
}
