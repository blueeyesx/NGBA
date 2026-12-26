#include "filters.h"
#include <math.h>
#include <string.h>

static const char* NAMES[FLT_COUNT] = { "Nearest-neighbor", "Bilinear (halus, lambat)", "Scanlines", "Scanlines Vivid", "Vivid",
                                         "GBA Color", "Grayscale", "Scale2x", "Scale3x" };
const char* fltName(int f) { return (f >= 0 && f < FLT_COUNT) ? NAMES[f] : "?"; }

int fltPlan(int f, int sw, int sh, int tw, int th, int* ow, int* oh) {
    *ow = sw; *oh = sh;
    switch (f) {
    case FLT_SCANLINES: case FLT_SCANVIVID:
        *ow = tw; *oh = th; return f;
    case FLT_SCALE2X: case FLT_SCALE3X:
        *ow = tw; *oh = th; return f;
    case FLT_VIVID: case FLT_GBACOLOR: case FLT_GRAY: return f;
    default: return (f == FLT_BILINEAR) ? FLT_BILINEAR : FLT_NONE;   // NEAREST = diperbesar Qt dengan penghalusan
    }
}

bool fltSmooth(int eff) { (void)eff; return false; }   // semua filter kini keluar seukuran target

// ---- tabel warna 64K (dibuat sekali saat pertama dipakai) ----
static unsigned short* g_lut[3] = { 0, 0, 0 };   // 0 vivid, 1 gba color, 2 gray

static inline int c5(unsigned p) { return (p >> 11) & 31; }
static inline int c6(unsigned p) { return (p >> 5) & 63; }
static inline int b5(unsigned p) { return p & 31; }
static inline unsigned short pack(int r, int g, int b) {   // 0..255 -> RGB565
    if (r < 0) r = 0; if (r > 255) r = 255; if (g < 0) g = 0; if (g > 255) g = 255; if (b < 0) b = 0; if (b > 255) b = 255;
    return (unsigned short)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static void buildLut(int which) {
    if (g_lut[which]) return;
    unsigned short* t = new unsigned short[65536];
    if (!t) return;
    float lin[256], outG[1024];
    for (int i = 0; i < 256; ++i) lin[i] = (float)pow(i / 255.0f, 2.2f);
    for (int i = 0; i < 1024; ++i) outG[i] = 255.0f * (float)pow(i / 1023.0f, 1.0f / 1.8f);
    for (unsigned p = 0; p < 65536; ++p) {
        int r = (c5(p) << 3) | (c5(p) >> 2), g = (c6(p) << 2) | (c6(p) >> 4), b = (b5(p) << 3) | (b5(p) >> 2);
        if (which == 0) {            // Vivid: saturasi +35%, kontras sedikit
            int y = (r * 77 + g * 150 + b * 29) >> 8;
            int R = y + (r - y) * 135 / 100, G = y + (g - y) * 135 / 100, B = y + (b - y) * 135 / 100;
            R = (R - 128) * 108 / 100 + 128; G = (G - 128) * 108 / 100 + 128; B = (B - 128) * 108 / 100 + 128;
            t[p] = pack(R, G, B);
        } else if (which == 1) {     // GBA Color (perkiraan layar GBA: gamma gelap + campuran kanal)
            float lr = lin[r], lg = lin[g], lb = lin[b];
            float R = 0.905f * lr + 0.070f * lg + 0.025f * lb;
            float G = 0.115f * lr + 0.780f * lg + 0.105f * lb;
            float B = 0.060f * lr + 0.120f * lg + 0.820f * lb;
            int ir = (int)(R * 1023.0f), ig = (int)(G * 1023.0f), ib = (int)(B * 1023.0f);
            if (ir > 1023) ir = 1023; if (ig > 1023) ig = 1023; if (ib > 1023) ib = 1023;
            t[p] = pack((int)outG[ir], (int)outG[ig], (int)outG[ib]);
        } else {                     // Gray
            int y = (r * 77 + g * 150 + b * 29) >> 8;
            t[p] = pack(y, y, y);
        }
    }
    g_lut[which] = t;
}

static int g_scanLevel = 1;
void fltSetScanLevel(int level) { g_scanLevel = level < 0 ? 0 : (level > 2 ? 2 : level); }

static inline unsigned short dark75(unsigned short p) { return (unsigned short)(p - ((p >> 2) & 0x39E7)); }
static inline unsigned short darkLine(unsigned short p) {   // tipis 87,5%, sedang 75%, tebal 50%
    if (g_scanLevel == 0) return (unsigned short)(p - ((p >> 3) & 0x18E3));
    if (g_scanLevel == 2) return (unsigned short)((p >> 1) & 0x7BEF);
    return dark75(p);
}
static inline unsigned short dark50(unsigned short p) { return (unsigned short)((p >> 1) & 0x7BEF); }

static void runLut(int which, const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds) {
    buildLut(which);
    const unsigned short* t = g_lut[which];
    if (!t) { for (int y = 0; y < sh; ++y) memcpy(dst + y * ds, src + y * ss, sw * 2); return; }
    for (int y = 0; y < sh; ++y) {
        const unsigned short* s = src + y * ss; unsigned short* d = dst + y * ds;
        for (int x = 0; x < sw; ++x) d[x] = t[s[x]];
    }
}

// Garis scan pada resolusi layar: tiap baris sumber memetakan ke beberapa baris keluaran; bagian bawah digelapkan.
static void runScan(bool vivid, const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    if (vivid) buildLut(0);
    const unsigned short* t = vivid ? g_lut[0] : 0;
    int* xm = new int[ow];
    for (int x = 0; x < ow; ++x) xm[x] = x * sw / ow;
    for (int y = 0; y < oh; ++y) {
        int sy = y * sh / oh;
        int frac = (y * sh) % oh;                       // 0..oh-1 -> posisi di dalam baris sumber
        // skala kecil (< 1,5x, mis. Native/3:2): gelapkan tiap baris ke-3; skala besar: 45% bawah baris sumber
        bool dark = (oh * 2 < sh * 3) ? (y % 3 == 2) : (frac * 100 >= oh * 55);
        const unsigned short* s = src + sy * ss; unsigned short* d = dst + y * ds;
        if (t) { if (dark) for (int x = 0; x < ow; ++x) d[x] = darkLine(t[s[xm[x]]]); else for (int x = 0; x < ow; ++x) d[x] = t[s[xm[x]]]; }
        else   { if (dark) for (int x = 0; x < ow; ++x) d[x] = darkLine(s[xm[x]]);    else for (int x = 0; x < ow; ++x) d[x] = s[xm[x]]; }
    }
    delete[] xm;
}

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Scale2x/Scale3x langsung pada ukuran layar: hanya sub-piksel yang benar-benar tampil yang dihitung,
// jadi bebannya sama untuk 2x maupun 3x dan tidak perlu buffer besar + pengecilan kedua.
static void runScaleN(int n, const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    unsigned short xm[640];                              // (kolom sumber << 2) | sub-kolom
    if (ow > 640) ow = 640;
    for (int x = 0; x < ow; ++x) { int v = ((x * 2 + 1) * sw * n) / (ow * 2); xm[x] = (unsigned short)(((v / n) << 2) | (v % n)); }
    int lastV = -1;
    for (int y = 0; y < oh; ++y) {
        unsigned short* d = dst + y * ds;
        const int v = ((y * 2 + 1) * sh * n) / (oh * 2);
        if (v == lastV) { memcpy(d, d - ds, ow * 2); continue; }
        lastV = v;
        const int sy = v / n, qy = v % n;
        const unsigned short* up = src + clampi(sy - 1, 0, sh - 1) * ss;
        const unsigned short* mid = src + sy * ss;
        const unsigned short* dn = src + clampi(sy + 1, 0, sh - 1) * ss;
        for (int x = 0; x < ow; ++x) {
            const int sx = xm[x] >> 2, qx = xm[x] & 3;
            const unsigned short E = mid[sx];
            const unsigned short B = up[sx], H = dn[sx];
            const unsigned short D = mid[sx > 0 ? sx - 1 : 0], F = mid[sx < sw - 1 ? sx + 1 : sx];
            unsigned short out = E;
            if (B != H && D != F) {
                if (n == 2) {
                    const unsigned short hor = qx ? F : D, ver = qy ? H : B;
                    if (hor == ver) out = hor;
                } else {
                    const int xl = sx > 0 ? sx - 1 : 0, xr = sx < sw - 1 ? sx + 1 : sx;
                    switch (qy * 3 + qx) {
                    case 0: if (D == B) out = D; break;
                    case 1: if ((D == B && E != up[xr]) || (B == F && E != up[xl])) out = B; break;
                    case 2: if (B == F) out = F; break;
                    case 3: if ((D == B && E != dn[xl]) || (D == H && E != up[xl])) out = D; break;
                    case 5: if ((B == F && E != dn[xr]) || (H == F && E != up[xr])) out = F; break;
                    case 6: if (D == H) out = D; break;
                    case 7: if ((D == H && E != dn[xr]) || (H == F && E != dn[xl])) out = H; break;
                    case 8: if (H == F) out = F; break;
                    default: break;
                    }
                }
            }
            d[x] = out;
        }
    }
}

void fltRun(int eff, const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    switch (eff) {
    case FLT_SCANLINES:  runScan(false, src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SCANVIVID:  runScan(true,  src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_VIVID:      runLut(0, src, ss, sw, sh, dst, ds); break;
    case FLT_GBACOLOR:   runLut(1, src, ss, sw, sh, dst, ds); break;
    case FLT_GRAY:       runLut(2, src, ss, sw, sh, dst, ds); break;
    case FLT_SCALE2X:    runScaleN(2, src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SCALE3X:    runScaleN(3, src, ss, sw, sh, dst, ds, ow, oh); break;
    default: break;
    }
}
