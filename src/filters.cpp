#include "filters.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char* NAMES[FLT_COUNT] = { "Nearest-neighbor", "Bilinear (halus, lambat)", "Scanlines", "Scanlines Vivid", "Vivid",
                                         "GBA Color", "Grayscale", "Scale2x (Cepat)", "Scale3x (Cepat)", "Scale2x", "Scale3x", "FSR1 Ringan", "Tajam Halus", "FSR1 Cepat" };
const char* fltName(int f) { return (f >= 0 && f < FLT_COUNT) ? NAMES[f] : "?"; }

int fltPlan(int f, int sw, int sh, int tw, int th, int* ow, int* oh) {
    *ow = sw; *oh = sh;
    switch (f) {
    case FLT_SCANLINES: case FLT_SCANVIVID:
        *ow = tw; *oh = th; return f;
    case FLT_SCALE2X: case FLT_SCALE3X:
        *ow = tw; *oh = th; return f;
    case FLT_SCALE2X_HQ: case FLT_SCALE3X_HQ:
        *ow = tw; *oh = th; return f;
    case FLT_FSR1: case FLT_SHARP: case FLT_FSRFAST:
        *ow = tw; *oh = th; return f;
    case FLT_VIVID: case FLT_GBACOLOR: case FLT_GRAY: return f;
    default: return (f == FLT_BILINEAR) ? FLT_BILINEAR : FLT_NONE;   // NEAREST = diperbesar Qt dengan penghalusan
    }
}

bool fltSmooth(int eff) { (void)eff; return false; }   // semua filter keluar seukuran target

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

// Versi kualitas. Hasilnya sama persis dengan "perbesar 2x/3x penuh lalu perkecil dengan bilinear", tetapi:
//  - baris 2x/3x dibuat satu per satu di buffer kecil (muat di cache CPU), tanpa gambar 480x320 / 720x480;
//  - baris layar yang sumbernya tidak berubah sejak frame lalu tidak dihitung ulang.
// satu baris sumber -> n baris gambar virtual sekaligus (tes tepi cukup sekali per piksel)
static void virtualRows(int n, const unsigned short* src, int ss, int sw, int sh, int y,
                        unsigned short* d0, unsigned short* d1, unsigned short* d2) {
    const unsigned short* up = src + clampi(y - 1, 0, sh - 1) * ss;
    const unsigned short* mid = src + y * ss;
    const unsigned short* dn = src + clampi(y + 1, 0, sh - 1) * ss;
    unsigned D = mid[0], E = mid[0];
    for (int x = 0; x < sw; ++x) {
        const unsigned F = x < sw - 1 ? mid[x + 1] : E;
        const unsigned B = up[x], H = dn[x];
        const bool edge = B != H && D != F;
        if (n == 2) {
            unsigned a = E, b = E, c = E, e = E;
            if (edge) { if (D == B) a = D; if (B == F) b = F; if (D == H) c = D; if (H == F) e = F; }
            d0[0] = a; d0[1] = b; d1[0] = c; d1[1] = e; d0 += 2; d1 += 2;
        } else {
            d0[0] = E; d0[1] = E; d0[2] = E; d1[0] = E; d1[1] = E; d1[2] = E; d2[0] = E; d2[1] = E; d2[2] = E;
            if (edge) {
                const int xl = x > 0 ? x - 1 : 0, xr = x < sw - 1 ? x + 1 : x;
                const unsigned A = up[xl], C = up[xr], G = dn[xl], I = dn[xr];
                if (D == B) d0[0] = D;
                if ((D == B && E != C) || (B == F && E != A)) d0[1] = B;
                if (B == F) d0[2] = F;
                if ((D == B && E != G) || (D == H && E != A)) d1[0] = D;
                if ((B == F && E != I) || (H == F && E != C)) d1[2] = F;
                if (D == H) d2[0] = D;
                if ((D == H && E != I) || (H == F && E != G)) d2[1] = H;
                if (H == F) d2[2] = F;
            }
            d0 += 3; d1 += 3; d2 += 3;
        }
        D = E; E = F;
    }
}

// posisi bilinear pada sumbu gambar virtual: indeks awal dan bobot 5 bit
static inline void tap(int i, int vlen, int out, int& v0, int& w) {
    int f = ((i * 2 + 1) * vlen * 128) / out - 128; if (f < 0) f = 0;
    v0 = f >> 8; w = (f & 255) >> 3; if (v0 >= vlen - 1) { v0 = vlen - 1; w = 0; }
}

static unsigned short g_prev[256 * 224];                     // sumber frame sebelumnya
static const unsigned short* g_prevDst = 0;
static int g_prevN = 0, g_prevW = 0, g_prevH = 0;

static void runScaleHQ(int n, const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    static unsigned short row[2][3][256 * 3];           // 2 baris sumber x 3 sub-baris (~9 KB)
    static unsigned short xi[640]; static unsigned char xw[640];
    unsigned char changed[224];
    int rowY[2] = { -1, -1 };
    if (ow > 640) ow = 640;
    if (sw > 256) sw = 256;
    if (sh > 224) sh = 224;
    const bool reuse = dst == g_prevDst && n == g_prevN && ow == g_prevW && oh == g_prevH;
    for (int y = 0; y < sh; ++y) {
        changed[y] = !reuse || memcmp(g_prev + y * sw, src + y * ss, sw * 2) != 0;
        if (changed[y]) memcpy(g_prev + y * sw, src + y * ss, sw * 2);
    }
    g_prevDst = dst; g_prevN = n; g_prevW = ow; g_prevH = oh;
    const int vw = sw * n;
    for (int x = 0; x < ow; ++x) { int v, w; tap(x, vw, ow, v, w); xi[x] = (unsigned short)v; xw[x] = (unsigned char)w; }
    for (int y = 0; y < oh; ++y) {
        int y0, wy; tap(y, sh * n, oh, y0, wy);
        const int y1 = y0 + 1 < sh * n ? y0 + 1 : y0;
        bool dirty = false;
        for (int k = clampi(y0 / n - 1, 0, sh - 1); k <= clampi(y1 / n + 1, 0, sh - 1); ++k) dirty |= changed[k] != 0;
        if (!dirty) continue;                                // baris ini masih benar dari frame lalu
        const unsigned short *s0, *s1;
        {
            const int a = y0 / n, b = y1 / n;
            if (rowY[a & 1] != a) { virtualRows(n, src, ss, sw, sh, a, row[a & 1][0], row[a & 1][1], row[a & 1][2]); rowY[a & 1] = a; }
            if (rowY[b & 1] != b) { virtualRows(n, src, ss, sw, sh, b, row[b & 1][0], row[b & 1][1], row[b & 1][2]); rowY[b & 1] = b; }
            s0 = row[a & 1][y0 % n]; s1 = row[b & 1][y1 % n];
        }
        unsigned short* d = dst + y * ds;
        const unsigned vy = wy;
        for (int x = 0; x < ow; ++x) {
            const int i = xi[x], j = i + 1 < vw ? i + 1 : i;
            unsigned a = s0[i], b = s0[j], e = s1[i], f = s1[j];
            if (a == b && a == e && a == f) { d[x] = (unsigned short)a; continue; }
            const unsigned vx = xw[x];
            a = (a | (a << 16)) & 0x07E0F81Fu; b = (b | (b << 16)) & 0x07E0F81Fu;
            e = (e | (e << 16)) & 0x07E0F81Fu; f = (f | (f << 16)) & 0x07E0F81Fu;
            const unsigned top = ((a * (32 - vx) + b * vx) >> 5) & 0x07E0F81Fu;
            const unsigned bot = ((e * (32 - vx) + f * vx) >> 5) & 0x07E0F81Fu;
            const unsigned m = ((top * (32 - vy) + bot * vy) >> 5) & 0x07E0F81Fu;
            d[x] = (unsigned short)(m | (m >> 16));
        }
    }
}

// ---- FSR1 Ringan: adaptasi bilangan bulat untuk CPU ARM11 ----
// Tahap 1 (pengganti EASU): pembesaran yang mengikuti arah tepi. Tahap 2: penajaman RCAS (luma).
// Diadaptasi dari AMD FidelityFX Super Resolution 1.0 (lisensi MIT, (c) 2021 Advanced Micro Devices, Inc.).
static inline int lum565(unsigned p) { return (int)(((p >> 8) & 0xF8) + ((p >> 3) & 0xFC) * 2 + ((p << 3) & 0xF8)) >> 2; }
static inline unsigned spread565(unsigned p) { return (p | (p << 16)) & 0x07E0F81Fu; }
static inline int clampTo(int v, int hi) { return v < 0 ? 0 : (v > hi ? hi : v); }

static unsigned short* g_fsrDst = 0;   // tujuan terakhir FSR; 0 = hitung ulang semua

static void runFsr(const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    static unsigned short* up = 0; static int cap = 0;
    if (ow * oh > cap) { free(up); up = (unsigned short*)malloc((size_t)ow * oh * 2); cap = up ? ow * oh : 0; }
    if (!up) return;
    // Hanya baris yang berubah dihitung ulang; baris lain di up/dst masih benar.
    static unsigned short prev[240 * 160]; static unsigned char srcNew[160], upNew[480];
    static int pw = 0, ph = 0;
    if (sw > 240 || sh > 160 || oh > 480) return;
    const bool all = g_fsrDst != dst || pw != ow || ph != oh;
    g_fsrDst = dst; pw = ow; ph = oh;
    for (int y = 0; y < sh; ++y) {
        const unsigned short* row = src + y * ss;
        srcNew[y] = all || memcmp(prev + y * sw, row, sw * 2) != 0;
        if (srcNew[y]) memcpy(prev + y * sw, row, sw * 2);
    }
    const int stepX = (sw << 16) / ow, stepY = (sh << 16) / oh;
    int sy = (stepY >> 1) - 32768;
    for (int y = 0; y < oh; ++y, sy += stepY) {
        const int cy = sy < 0 ? 0 : sy, y0 = cy >> 16, wy = (cy >> 11) & 31;
        const unsigned short* r0 = src + y0 * ss; const unsigned short* r1 = y0 + 1 < sh ? r0 + ss : r0;
        upNew[y] = srcNew[y0] || srcNew[y0 + 1 < sh ? y0 + 1 : y0];
        if (!upNew[y]) continue;
        unsigned short* d = up + y * ow;
        int sx = (stepX >> 1) - 32768;
        for (int x = 0; x < ow; ++x, sx += stepX) {
            const int cx = sx < 0 ? 0 : sx, x0 = cx >> 16, x1 = x0 + 1 < sw ? x0 + 1 : x0; int wx = (cx >> 11) & 31;
            const unsigned a = r0[x0], b = r0[x1], c = r1[x0], e = r1[x1];
            if (a == b && a == c && a == e) { d[x] = (unsigned short)a; continue; }   // area rata
            const int ad = abs(lum565(a) - lum565(e)), bc = abs(lum565(b) - lum565(c));
            unsigned m;
            if (ad * 2 < bc) {          // tepi searah a-e: interpolasi segitiga sepanjang diagonal itu
                if (wx >= wy) m = spread565(a) * (32 - wx) + spread565(b) * (wx - wy) + spread565(e) * wy;
                else          m = spread565(a) * (32 - wy) + spread565(c) * (wy - wx) + spread565(e) * wx;
                m >>= 5;
            } else if (bc * 2 < ad) {   // tepi searah b-c
                if (wx + wy <= 32) m = spread565(a) * (32 - wx - wy) + spread565(b) * wx + spread565(c) * wy;
                else               m = spread565(e) * (wx + wy - 32) + spread565(b) * (32 - wy) + spread565(c) * (32 - wx);
                m >>= 5;
            } else {                    // tanpa arah jelas: bilinear
                const unsigned t = ((spread565(a) * (32 - wx) + spread565(b) * wx) >> 5) & 0x07E0F81Fu;
                const unsigned u = ((spread565(c) * (32 - wx) + spread565(e) * wx) >> 5) & 0x07E0F81Fu;
                m = (t * (32 - wy) + u * wy) >> 5;
            }
            m &= 0x07E0F81Fu;
            d[x] = (unsigned short)(m | (m >> 16));
        }
    }
    static int inv[256], rec[49]; static bool ready = false;   // tabel pengganti pembagian
    if (!ready) {
        for (int i = 0; i < 256; ++i) inv[i] = i ? 16384 / i : 16384;
        for (int l = 0; l <= 48; ++l) rec[l] = 65536 / (256 - 4 * l);
        ready = true;
    }
    for (int y = 0; y < oh; ++y) {
        if (!upNew[y] && !(y && upNew[y - 1]) && !(y + 1 < oh && upNew[y + 1])) continue;
        const unsigned short* m = up + y * ow;
        const unsigned short* n = y ? m - ow : m; const unsigned short* s = y + 1 < oh ? m + ow : m;
        unsigned short* d = dst + y * ds;
        for (int x = 0; x < ow; ++x) {
            const unsigned e = m[x], b = n[x], h = s[x], l = m[x ? x - 1 : 0], r = m[x + 1 < ow ? x + 1 : x];
            if (e == b && e == h && e == l && e == r) { d[x] = (unsigned short)e; continue; }
            const int yb = lum565(b), yh = lum565(h), yl = lum565(l), yr = lum565(r);
            int mn = yb, mx = yb;
            if (yh < mn) mn = yh; if (yh > mx) mx = yh;
            if (yl < mn) mn = yl; if (yl > mx) mx = yl;
            if (yr < mn) mn = yr; if (yr > mx) mx = yr;
            int lo = (mn * inv[mx]) >> 8, hi = ((255 - mx) * inv[255 - mn]) >> 8;   // Q8, batas RCAS
            int k = lo < hi ? lo : hi; if (k > 48) k = 48;                          // 48/256 = 0,1875
            k = (k * 7) >> 3;                                                       // kekuatan tajam
            const int rc = rec[k];
            int R = (((int)(e >> 11) << 8) - k * (int)((b >> 11) + (h >> 11) + (l >> 11) + (r >> 11))) * rc >> 16;
            int G = (((int)((e >> 5) & 63) << 8) - k * (int)(((b >> 5) & 63) + ((h >> 5) & 63) + ((l >> 5) & 63) + ((r >> 5) & 63))) * rc >> 16;
            int B = (((int)(e & 31) << 8) - k * (int)((b & 31) + (h & 31) + (l & 31) + (r & 31))) * rc >> 16;
            d[x] = (unsigned short)((clampTo(R, 31) << 11) | (clampTo(G, 63) << 5) | clampTo(B, 31));
        }
    }
}

// ---- Tajam Halus: "sharp bilinear" + perbaikan diagonal; hanya operasi bit, tanpa perkalian ----
static inline unsigned short avg565(unsigned a, unsigned b) { return (unsigned short)((a & b) + (((a ^ b) & 0xF7DE) >> 1)); }
// Posisi sumber untuk piksel keluaran i: indeks (hi 14 bit) + bobot 0 = kiri, 1 = tengah, 2 = kanan.
static inline int sharpPos(int i, int step, int n) {
    int p = i * step + (step >> 1) - 32768; if (p < 0) p = 0;
    int x = p >> 16; const int fr = p & 0xFFFF;
    int w = fr < 16384 ? 0 : (fr <= 49152 ? 1 : 2);
    if (x >= n - 1) { x = n - 1; w = 0; }
    if (w == 2) { ++x; w = 0; }
    return (x << 2) | w;
}
static void runSharp(const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    static int col[800]; static int cw = 0, csw = 0;
    if (ow > 800) return;
    if (cw != ow || csw != sw) { for (int x = 0; x < ow; ++x) col[x] = sharpPos(x, (sw << 16) / ow, sw); cw = ow; csw = sw; }
    const int stepY = (sh << 16) / oh;
    for (int y = 0; y < oh; ++y) {
        const int row = sharpPos(y, stepY, sh), wy = row & 3;
        const unsigned short* r0 = src + (row >> 2) * ss; const unsigned short* r1 = wy ? r0 + ss : r0;
        unsigned short* d = dst + y * ds;
        for (int x = 0; x < ow; ++x) {
            const int c = col[x], x0 = c >> 2, wx = c & 3;
            const unsigned a = r0[x0];
            if (!wx) { d[x] = wy ? avg565(a, r1[x0]) : (unsigned short)a; continue; }
            const unsigned b = r0[x0 + 1];
            if (!wy) { d[x] = avg565(a, b); continue; }
            const unsigned lc = r1[x0], e = r1[x0 + 1];
            if (a == e && lc != b) d[x] = (unsigned short)a;          // garis diagonal tetap tegas
            else if (lc == b && a != e) d[x] = (unsigned short)b;
            else d[x] = avg565(avg565(a, b), avg565(lc, e));
        }
    }
}

// ---- FSR1 Cepat: tajamkan dulu di ukuran asli (separuh piksel), lalu besarkan mengikuti tepi ----
static unsigned short* g_fastDst = 0;
static void runFsrFast(const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    static unsigned short prev[240 * 160], sharp[240 * 160];
    static unsigned char lum[240 * 160], srcNew[160], shNew[160], xw[800];
    static unsigned short xi[800];
    static int inv[256], rec[49]; static bool ready = false;
    static int pw = 0, ph = 0, psw = 0;
    if (sw > 240 || sh > 160 || ow > 800) return;
    if (!ready) {
        for (int i = 0; i < 256; ++i) inv[i] = i ? 16384 / i : 16384;
        for (int l = 0; l <= 48; ++l) rec[l] = 65536 / (256 - 4 * l);
        ready = true;
    }
    const bool all = g_fastDst != dst || pw != ow || ph != oh || psw != sw;
    if (all) {
        for (int x = 0, sx = (sw << 15) / ow - 32768; x < ow; ++x, sx += (sw << 16) / ow) {
            const int c = sx < 0 ? 0 : sx; xi[x] = (unsigned short)(c >> 16); xw[x] = (c >> 11) & 31;
        }
        g_fastDst = dst; pw = ow; ph = oh; psw = sw;
    }
    for (int y = 0; y < sh; ++y) {
        const unsigned short* row = src + y * ss;
        srcNew[y] = all || memcmp(prev + y * sw, row, sw * 2) != 0;
        if (srcNew[y]) memcpy(prev + y * sw, row, sw * 2);
    }
    for (int y = 0; y < sh; ++y) {          // tahap 1: RCAS pada 240x160
        shNew[y] = srcNew[y] || (y && srcNew[y - 1]) || (y + 1 < sh && srcNew[y + 1]);
        if (!shNew[y]) continue;
        const unsigned short* m = prev + y * sw;
        const unsigned short* n = y ? m - sw : m; const unsigned short* s = y + 1 < sh ? m + sw : m;
        for (int x = 0; x < sw; ++x) {
            const unsigned e = m[x], b = n[x], h = s[x], l = m[x ? x - 1 : 0], r = m[x + 1 < sw ? x + 1 : x];
            unsigned v = e;
            if (!(e == b && e == h && e == l && e == r)) {
                const int yb = lum565(b), yh = lum565(h), yl = lum565(l), yr = lum565(r);
                int mn = yb, mx = yb;
                if (yh < mn) mn = yh; if (yh > mx) mx = yh;
                if (yl < mn) mn = yl; if (yl > mx) mx = yl;
                if (yr < mn) mn = yr; if (yr > mx) mx = yr;
                int lo = (mn * inv[mx]) >> 8, hi = ((255 - mx) * inv[255 - mn]) >> 8;
                int k = lo < hi ? lo : hi; if (k > 48) k = 48;
                k = (k * 5) >> 3;           // sedikit lebih lembut: diterapkan sebelum pembesaran
                const int rc = rec[k];
                int R = (((int)(e >> 11) << 8) - k * (int)((b >> 11) + (h >> 11) + (l >> 11) + (r >> 11))) * rc >> 16;
                int G = (((int)((e >> 5) & 63) << 8) - k * (int)(((b >> 5) & 63) + ((h >> 5) & 63) + ((l >> 5) & 63) + ((r >> 5) & 63))) * rc >> 16;
                int B = (((int)(e & 31) << 8) - k * (int)((b & 31) + (h & 31) + (l & 31) + (r & 31))) * rc >> 16;
                v = (clampTo(R, 31) << 11) | (clampTo(G, 63) << 5) | clampTo(B, 31);
            }
            sharp[y * sw + x] = (unsigned short)v; lum[y * sw + x] = (unsigned char)lum565(v);
        }
    }
    const int stepY = (sh << 16) / oh;      // tahap 2: pembesaran mengikuti tepi
    int sy = (stepY >> 1) - 32768;
    for (int y = 0; y < oh; ++y, sy += stepY) {
        const int cy = sy < 0 ? 0 : sy, y0 = cy >> 16, y1 = y0 + 1 < sh ? y0 + 1 : y0, wy = (cy >> 11) & 31;
        if (!shNew[y0] && !shNew[y1]) continue;
        const int o0 = y0 * sw, o1 = y1 * sw;
        unsigned short* d = dst + y * ds;
        for (int x = 0; x < ow; ++x) {
            const int x0 = xi[x], x1 = x0 + 1 < sw ? x0 + 1 : x0, wx = xw[x];
            const unsigned a = sharp[o0 + x0], b = sharp[o0 + x1], c = sharp[o1 + x0], e = sharp[o1 + x1];
            if (a == b && a == c && a == e) { d[x] = (unsigned short)a; continue; }
            const int ad = abs(lum[o0 + x0] - lum[o1 + x1]), bc = abs(lum[o0 + x1] - lum[o1 + x0]);
            unsigned m;
            if (ad * 2 < bc) {
                if (wx >= wy) m = spread565(a) * (32 - wx) + spread565(b) * (wx - wy) + spread565(e) * wy;
                else          m = spread565(a) * (32 - wy) + spread565(c) * (wy - wx) + spread565(e) * wx;
            } else if (bc * 2 < ad) {
                if (wx + wy <= 32) m = spread565(a) * (32 - wx - wy) + spread565(b) * wx + spread565(c) * wy;
                else               m = spread565(e) * (wx + wy - 32) + spread565(b) * (32 - wy) + spread565(c) * (32 - wx);
            } else {
                const unsigned t = ((spread565(a) * (32 - wx) + spread565(b) * wx) >> 5) & 0x07E0F81Fu;
                const unsigned u = ((spread565(c) * (32 - wx) + spread565(e) * wx) >> 5) & 0x07E0F81Fu;
                m = t * (32 - wy) + u * wy;
            }
            m = (m >> 5) & 0x07E0F81Fu;
            d[x] = (unsigned short)(m | (m >> 16));
        }
    }
}

void fltRun(int eff, const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    if (eff != FLT_SCALE2X_HQ && eff != FLT_SCALE3X_HQ) g_prevDst = 0;   // buffer dipakai filter lain
    if (eff != FLT_FSR1) g_fsrDst = 0;
    if (eff != FLT_FSRFAST) g_fastDst = 0;
    switch (eff) {
    case FLT_SCANLINES:  runScan(false, src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SCANVIVID:  runScan(true,  src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_VIVID:      runLut(0, src, ss, sw, sh, dst, ds); break;
    case FLT_GBACOLOR:   runLut(1, src, ss, sw, sh, dst, ds); break;
    case FLT_GRAY:       runLut(2, src, ss, sw, sh, dst, ds); break;
    case FLT_SCALE2X:    runScaleN(2, src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SCALE3X:    runScaleN(3, src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SCALE2X_HQ: runScaleHQ(2, src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SCALE3X_HQ: runScaleHQ(3, src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_FSR1:       runFsr(src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SHARP:      runSharp(src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_FSRFAST:    runFsrFast(src, ss, sw, sh, dst, ds, ow, oh); break;
    default: break;
    }
}
