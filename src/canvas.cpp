#include "canvas.h"
#include <math.h>
#include <string.h>

static inline unsigned short pk(int r, int g, int b) { return (unsigned short)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }

static inline void blendPx(unsigned short* d, int r, int g, int b, int a) {   // a: 0..255
    if (a <= 0) return;
    unsigned v = *d;
    int dr = (v >> 8) & 0xF8, dg = (v >> 3) & 0xFC, db = (v << 3) & 0xF8;
    if (a >= 255) { *d = pk(r, g, b); return; }
    *d = pk(dr + ((r - dr) * a >> 8), dg + ((g - dg) * a >> 8), db + ((b - db) * a >> 8));
}

// isi satu baris dengan warna tetap. Hasil blend piksel terakhir dipakai ulang (latar banyak yang rata).
static void span(unsigned short* d, int n, int r, int g, int b, int a) {
    if (n <= 0 || a <= 0) return;
    if (a >= 255) { unsigned short v = pk(r, g, b); while (n--) *d++ = v; return; }
    unsigned short in = *d, out = in; blendPx(&out, r, g, b, a);
    for (; n > 0; --n, ++d) {
        if (*d != in) { in = *d; out = in; blendPx(&out, r, g, b, a); }
        *d = out;
    }
}

void cvFill(Canvas& c, int x, int y, int w, int h, unsigned rgb) {
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    if (x + w > c.w) w = c.w - x; if (y + h > c.h) h = c.h - y;
    if (w <= 0 || h <= 0) return;
    unsigned short v = pk((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
    for (int j = 0; j < h; ++j) { unsigned short* d = c.px + (y + j) * c.stride + x; for (int i = 0; i < w; ++i) d[i] = v; }
}

void cvBlend(Canvas& c, int x, int y, int w, int h, unsigned rgb, int a) {
    if (a >= 255) { cvFill(c, x, y, w, h, rgb); return; }
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    if (x + w > c.w) w = c.w - x; if (y + h > c.h) h = c.h - y;
    if (w <= 0 || h <= 0 || a <= 0) return;
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    for (int j = 0; j < h; ++j) { unsigned short* d = c.px + (y + j) * c.stride + x; span(d, w, r, g, b, a); }
}

static inline float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

// jarak bertanda ke persegi bulat (negatif = di dalam)
static inline float sdRR(float px, float py, float cx, float cy, float hx, float hy, float rad) {
    float qx = fabs(px - cx) - (hx - rad), qy = fabs(py - cy) - (hy - rad);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float m = qx > qy ? qx : qy; if (m > 0) m = 0;
    return (ox == 0 ? oy : (oy == 0 ? ox : (float)sqrt(ox * ox + oy * oy))) + m - rad;
}

void cvRRect(Canvas& c, float x, float y, float w, float h, float rad,
             unsigned fillRgb, int fillA, unsigned strokeRgb, int strokeA, float sw) {
    if (w <= 0 || h <= 0) return;
    if (rad > w / 2) rad = w / 2; if (rad > h / 2) rad = h / 2;
    float cx = x + w / 2, cy = y + h / 2, hx = w / 2, hy = h / 2;
    float pad = sw / 2 + 1.5f;
    int x0 = (int)floor(x - pad), x1 = (int)ceil(x + w + pad), y0 = (int)floor(y - pad), y1 = (int)ceil(y + h + pad);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > c.w) x1 = c.w; if (y1 > c.h) y1 = c.h;
    int fr = (fillRgb >> 16) & 255, fg = (fillRgb >> 8) & 255, fb = fillRgb & 255;
    int sr = (strokeRgb >> 16) & 255, sg = (strokeRgb >> 8) & 255, sb = strokeRgb & 255;
    // Hanya kolom dekat sisi kiri/kanan yang butuh hitungan jarak per piksel.
    // Di bagian tengah, jaraknya sama untuk satu baris: cukup dihitung sekali.
    float edge = sw / 2 + 1.0f; if (rad > edge) edge = rad;
    int m0 = (int)ceil(x + edge), m1 = (int)floor(x + w - edge);
    if (m0 < x0) m0 = x0; if (m1 > x1) m1 = x1;
    if (m1 < m0) m0 = m1 = x1;
    for (int py = y0; py < y1; ++py) {
        unsigned short* d = c.px + py * c.stride;
        float fy = py + 0.5f;
        for (int side = 0; side < 2; ++side) {
            int s0 = side ? m1 : x0, s1 = side ? x1 : m0;
            if (side && m1 < m0) s0 = m0;
            for (int px = s0; px < s1; ++px) {
                float sd = sdRR(px + 0.5f, fy, cx, cy, hx, hy, rad);
                if (fillA > 0) { float cf = clamp01(0.5f - sd); if (cf > 0) blendPx(d + px, fr, fg, fb, (int)(cf * fillA)); }
                if (strokeA > 0 && sw > 0) { float cs = clamp01(sw / 2 + 0.5f - fabs(sd)); if (cs > 0) blendPx(d + px, sr, sg, sb, (int)(cs * strokeA)); }
            }
        }
        if (m1 > m0) {
            float sd = fabs(fy - cy) - hy;
            if (fillA > 0) { float cf = clamp01(0.5f - sd); if (cf > 0) span(d + m0, m1 - m0, fr, fg, fb, (int)(cf * fillA)); }
            if (strokeA > 0 && sw > 0) { float cs = clamp01(sw / 2 + 0.5f - fabs(sd)); if (cs > 0) span(d + m0, m1 - m0, sr, sg, sb, (int)(cs * strokeA)); }
        }
    }
}

void cvLine(Canvas& c, float x0, float y0, float x1, float y1, unsigned rgb, int alpha, float width) {
    float pad = width / 2 + 1.5f;
    int bx0 = (int)floor((x0 < x1 ? x0 : x1) - pad), bx1 = (int)ceil((x0 > x1 ? x0 : x1) + pad);
    int by0 = (int)floor((y0 < y1 ? y0 : y1) - pad), by1 = (int)ceil((y0 > y1 ? y0 : y1) + pad);
    if (bx0 < 0) bx0 = 0; if (by0 < 0) by0 = 0; if (bx1 > c.w) bx1 = c.w; if (by1 > c.h) by1 = c.h;
    float vx = x1 - x0, vy = y1 - y0, l2 = vx * vx + vy * vy;
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    for (int py = by0; py < by1; ++py) for (int px = bx0; px < bx1; ++px) {
        float qx = px + 0.5f - x0, qy = py + 0.5f - y0;
        float t = l2 > 0 ? (qx * vx + qy * vy) / l2 : 0; if (t < 0) t = 0; if (t > 1) t = 1;
        float dx = qx - t * vx, dy = qy - t * vy;
        float cv = clamp01(width / 2 + 0.5f - sqrt(dx * dx + dy * dy));
        if (cv > 0) blendPx(c.px + py * c.stride + px, r, g, b, (int)(cv * alpha));
    }
}

void cvImage(Canvas& c, const Image& im, int dx, int dy, int dw, int dh, int opacity, bool flipY, int sy0, int sy1) {
    if (!im.px || dw <= 0 || dh <= 0 || opacity <= 0) return;
    if (sy1 <= sy0) { sy0 = 0; sy1 = im.h; }
    int sh = sy1 - sy0;
    int step = im.w / dw, rem = im.w % dw;
    for (int j = 0; j < dh; ++j) {
        int y = dy + j; if (y < 0 || y >= c.h) continue;
        int sy = (j * sh) / dh; if (flipY) sy = sh - 1 - sy; sy += sy0;
        const unsigned short* s = im.px + sy * im.w;
        unsigned short* d = c.px + y * c.stride;
        // tanpa pembagian per piksel (ARM di S60v3 tidak punya instruksi bagi)
        int i0 = dx < 0 ? -dx : 0, i1 = dx + dw > c.w ? c.w - dx : dw;
        if (i0 >= i1) continue;
        int sx = (i0 * im.w) / dw, err = (i0 * im.w) % dw;
        for (int i = i0; i < i1; ++i) {
            unsigned v = s[sx];
            if (opacity >= 255) d[dx + i] = (unsigned short)v;
            else blendPx(d + dx + i, (v >> 8) & 0xF8, (v >> 3) & 0xFC, (v << 3) & 0xF8, opacity);
            sx += step; err += rem; if (err >= dw) { err -= dw; ++sx; }
        }
    }
}

void cvBlit(Canvas& c, const unsigned short* src, int ss, int sw, int sh, int dx, int dy, int dw, int dh, bool smooth) {
    if (dw <= 0 || dh <= 0) return;
    if (dw == sw && dh == sh) {
        for (int j = 0; j < dh; ++j) { int y = dy + j; if (y < 0 || y >= c.h) continue;
            int i0 = dx < 0 ? -dx : 0, i1 = dx + dw > c.w ? c.w - dx : dw;
            const unsigned short* s = src + j * ss; unsigned short* d = c.px + y * c.stride + dx;
            for (int i = i0; i < i1; ++i) d[i] = s[i]; }
        return;
    }
    int* xm = new int[dw];
    int* xf = smooth ? new int[dw] : 0;
    for (int i = 0; i < dw; ++i) {
        if (smooth) { int fx = ((i * 2 + 1) * sw * 128) / dw - 128; if (fx < 0) fx = 0; xm[i] = fx >> 8; xf[i] = fx & 255; if (xm[i] >= sw - 1) { xm[i] = sw - 1; xf[i] = 0; } }
        else xm[i] = (i * sw) / dw;
    }
    const int i0 = dx < 0 ? -dx : 0, i1 = dx + dw > c.w ? c.w - dx : dw;   // potong sekali, bukan per piksel
    int lastSy = -1; const unsigned short* lastRow = 0;
    for (int j = 0; j < dh; ++j) {
        int y = dy + j; if (y < 0 || y >= c.h) continue;
        unsigned short* d = c.px + y * c.stride;
        if (!smooth) {
            int sy = (j * sh) / dh;
            unsigned short* o = d + dx + i0;
            if (sy == lastSy) { memcpy(o, lastRow, (i1 - i0) * 2); continue; }   // baris sama: salin saja
            const unsigned short* s = src + sy * ss;
            for (int i = i0; i < i1; ++i) d[dx + i] = s[xm[i]];
            lastSy = sy; lastRow = o;
        } else {
            int fy = ((j * 2 + 1) * sh * 128) / dh - 128; if (fy < 0) fy = 0; int y0 = fy >> 8, wy = fy & 255; if (y0 >= sh - 1) { y0 = sh - 1; wy = 0; }
            const unsigned short* s0 = src + y0 * ss; const unsigned short* s1 = src + (y0 + 1 < sh ? y0 + 1 : y0) * ss;
            const unsigned vy = (unsigned)wy >> 3;       // bobot 5 bit
            for (int i = i0; i < i1; ++i) {
                int xi = xm[i], xj = xi + 1 < sw ? xi + 1 : xi; unsigned vx = (unsigned)xf[i] >> 3;
                unsigned a = s0[xi], b = s0[xj], e = s1[xi], f = s1[xj];
                if (a == b && a == e && a == f) { d[dx + i] = (unsigned short)a; continue; }   // area rata
                a = (a | (a << 16)) & 0x07E0F81Fu; b = (b | (b << 16)) & 0x07E0F81Fu;
                e = (e | (e << 16)) & 0x07E0F81Fu; f = (f | (f << 16)) & 0x07E0F81Fu;
                unsigned top = ((a * (32 - vx) + b * vx) >> 5) & 0x07E0F81Fu;
                unsigned bot = ((e * (32 - vx) + f * vx) >> 5) & 0x07E0F81Fu;
                unsigned m = ((top * (32 - vy) + bot * vy) >> 5) & 0x07E0F81Fu;
                d[dx + i] = (unsigned short)(m | (m >> 16));
            }
        }
    }
    delete[] xm; if (xf) delete[] xf;
}
