#include "filters.h"
#include <math.h>
#include <string.h>

static const char* NAMES[FLT_COUNT] = { "Nearest-neighbor", "Bilinear (halus, lambat)", "Scanlines", "Scanlines Vivid", "Vivid",
                                         "GBA Color", "Grayscale", "Scale2x", "Scale3x", "SharpSmooth Lite" };
const char* fltName(int f) { return (f >= 0 && f < FLT_COUNT) ? NAMES[f] : "?"; }

int fltPlan(int f, int sw, int sh, int tw, int th, int* ow, int* oh) {
    *ow = sw; *oh = sh;
    switch (f) {
    case FLT_SCANLINES: case FLT_SCANVIVID:
        *ow = tw; *oh = th; return f;
    case FLT_SCALE2X: *ow = sw * 2; *oh = sh * 2; return f;
    case FLT_SCALE3X: *ow = sw * 3; *oh = sh * 3; return f;
    case FLT_SHARPSMOOTH: *ow = tw; *oh = th; return f;
    case FLT_VIVID: case FLT_GBACOLOR: case FLT_GRAY: return f;
    default: return (f == FLT_BILINEAR) ? FLT_BILINEAR : FLT_NONE;   // NEAREST = diperbesar Qt dengan penghalusan
    }
}

bool fltSmooth(int eff) { return eff == FLT_SCALE2X || eff == FLT_SCALE3X; }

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

// SharpSmooth Lite: interpolasi RGB565 adaptif langsung ke ukuran layar.
// Area warna rata/bergradasi dihaluskan; batas kontras tinggi memakai sampel terdekat.
static inline int close565(unsigned short a, unsigned short b) {
    int dr = (int)((a >> 11) & 31) - (int)((b >> 11) & 31);
    int dg = (int)((a >> 5) & 63) - (int)((b >> 5) & 63);
    int db = (int)(a & 31) - (int)(b & 31);
    if (dr < 0) dr = -dr; if (dg < 0) dg = -dg; if (db < 0) db = -db;
    return dr <= 4 && dg <= 8 && db <= 4;
}

static inline unsigned short blend4_565(unsigned short a, unsigned short b,
                                         unsigned short c, unsigned short d,
                                         unsigned wx, unsigned wy) {
    unsigned ix = 256 - wx, iy = 256 - wy;
    unsigned r = (((a >> 11) & 31) * ix * iy + ((b >> 11) & 31) * wx * iy +
                  ((c >> 11) & 31) * ix * wy + ((d >> 11) & 31) * wx * wy + 32768) >> 16;
    unsigned g = (((a >> 5) & 63) * ix * iy + ((b >> 5) & 63) * wx * iy +
                  ((c >> 5) & 63) * ix * wy + ((d >> 5) & 63) * wx * wy + 32768) >> 16;
    unsigned bl = ((a & 31) * ix * iy + (b & 31) * wx * iy +
                   (c & 31) * ix * wy + (d & 31) * wx * wy + 32768) >> 16;
    return (unsigned short)((r << 11) | (g << 5) | bl);
}

static void runSharpSmooth(const unsigned short* src, int ss, int sw, int sh,
                           unsigned short* dst, int ds, int ow, int oh) {
    if (sw <= 0 || sh <= 0 || ow <= 0 || oh <= 0) return;
    const unsigned stepX = ((unsigned)sw << 16) / (unsigned)ow;
    const unsigned stepY = ((unsigned)sh << 16) / (unsigned)oh;
    const int startX = (int)(stepX >> 1) - 32768;
    const int startY = (int)(stepY >> 1) - 32768;
    unsigned yPos = (unsigned)(startY < 0 ? 0 : startY);
    for (int y = 0; y < oh; ++y, yPos += stepY) {
        int fy = (int)(yPos >> 8), y0 = fy >> 8;
        unsigned wy = (unsigned)fy & 255;
        if (y0 >= sh - 1) { y0 = sh - 1; wy = 0; }
        int y1 = y0 + (y0 < sh - 1 ? 1 : 0);
        const unsigned short* s0 = src + y0 * ss;
        const unsigned short* s1 = src + y1 * ss;
        unsigned short* out = dst + y * ds;
        unsigned xPos = (unsigned)(startX < 0 ? 0 : startX);
        for (int x = 0; x < ow; ++x, xPos += stepX) {
            int fx = (int)(xPos >> 8), x0 = fx >> 8;
            unsigned wx = (unsigned)fx & 255;
            if (x0 >= sw - 1) { x0 = sw - 1; wx = 0; }
            int x1 = x0 + (x0 < sw - 1 ? 1 : 0);
            unsigned short a = s0[x0], b = s0[x1], c = s1[x0], d = s1[x1];
            unsigned short near = (wy >= 128 ? (wx >= 128 ? d : c) : (wx >= 128 ? b : a));
            if (close565(a, near) && close565(b, near) && close565(c, near) && close565(d, near))
                out[x] = blend4_565(a, b, c, d, wx, wy);
            else out[x] = near;
        }
    }
}

static void runScale2x(const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds) {
    for (int y = 0; y < sh; ++y) {
        const unsigned short* up = src + clampi(y - 1, 0, sh - 1) * ss;
        const unsigned short* mid = src + y * ss;
        const unsigned short* dn = src + clampi(y + 1, 0, sh - 1) * ss;
        unsigned short* d0 = dst + (y * 2) * ds; unsigned short* d1 = d0 + ds;
        for (int x = 0; x < sw; ++x) {
            int xl = x > 0 ? x - 1 : 0, xr = x < sw - 1 ? x + 1 : sw - 1;
            unsigned short B = up[x], D = mid[xl], E = mid[x], F = mid[xr], H = dn[x];
            if (B != H && D != F) {
                d0[x * 2] = D == B ? D : E;     d0[x * 2 + 1] = B == F ? F : E;
                d1[x * 2] = D == H ? D : E;     d1[x * 2 + 1] = H == F ? F : E;
            } else { d0[x * 2] = d0[x * 2 + 1] = d1[x * 2] = d1[x * 2 + 1] = E; }
        }
    }
}

static void runScale3x(const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds) {
    for (int y = 0; y < sh; ++y) {
        const unsigned short* up = src + clampi(y - 1, 0, sh - 1) * ss;
        const unsigned short* mid = src + y * ss;
        const unsigned short* dn = src + clampi(y + 1, 0, sh - 1) * ss;
        unsigned short* d0 = dst + (y * 3) * ds; unsigned short* d1 = d0 + ds; unsigned short* d2 = d1 + ds;
        for (int x = 0; x < sw; ++x) {
            int xl = x > 0 ? x - 1 : 0, xr = x < sw - 1 ? x + 1 : sw - 1;
            unsigned short A = up[xl], B = up[x], C = up[xr], D = mid[xl], E = mid[x], F = mid[xr], G = dn[xl], H = dn[x], I = dn[xr];
            unsigned short e[9];
            if (B != H && D != F) {
                e[0] = D == B ? D : E;
                e[1] = ((D == B && E != C) || (B == F && E != A)) ? B : E;
                e[2] = B == F ? F : E;
                e[3] = ((D == B && E != G) || (D == H && E != A)) ? D : E;
                e[4] = E;
                e[5] = ((B == F && E != I) || (H == F && E != C)) ? F : E;
                e[6] = D == H ? D : E;
                e[7] = ((D == H && E != I) || (H == F && E != G)) ? H : E;
                e[8] = H == F ? F : E;
            } else { for (int i = 0; i < 9; ++i) e[i] = E; }
            d0[x * 3] = e[0]; d0[x * 3 + 1] = e[1]; d0[x * 3 + 2] = e[2];
            d1[x * 3] = e[3]; d1[x * 3 + 1] = e[4]; d1[x * 3 + 2] = e[5];
            d2[x * 3] = e[6]; d2[x * 3 + 1] = e[7]; d2[x * 3 + 2] = e[8];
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
    case FLT_SCALE2X:    runScale2x(src, ss, sw, sh, dst, ds); break;
    case FLT_SCALE3X:    runScale3x(src, ss, sw, sh, dst, ds); break;
    case FLT_SHARPSMOOTH: runSharpSmooth(src, ss, sw, sh, dst, ds, ow, oh); break;
    default: break;
    }
}
