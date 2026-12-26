#include "filters.h"
#include <math.h>
#include <string.h>

static const char* NAMES[FLT_COUNT] = { "Nearest-neighbor", "Bilinear (halus, lambat)", "Scanlines", "Scanlines Vivid", "Vivid",
                                         "GBA Color", "Grayscale", "Scale2x", "Scale3x", "FidelityFX FSR1" };
const char* fltName(int f) { return (f >= 0 && f < FLT_COUNT) ? NAMES[f] : "?"; }

int fltPlan(int f, int sw, int sh, int tw, int th, int* ow, int* oh) {
    *ow = sw; *oh = sh;
    switch (f) {
    case FLT_SCANLINES: case FLT_SCANVIVID:
        *ow = tw; *oh = th; return f;
    case FLT_SCALE2X: *ow = sw * 2; *oh = sh * 2; return f;
    case FLT_SCALE3X: *ow = sw * 3; *oh = sh * 3; return f;
    case FLT_FSR1: *ow = tw; *oh = th; return f;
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

static void runFsr1(const unsigned short* src,int ss,int sw,int sh,unsigned short* dst,int ds,int ow,int oh);

void fltRun(int eff, const unsigned short* src, int ss, int sw, int sh, unsigned short* dst, int ds, int ow, int oh) {
    switch (eff) {
    case FLT_SCANLINES:  runScan(false, src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SCANVIVID:  runScan(true,  src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_VIVID:      runLut(0, src, ss, sw, sh, dst, ds); break;
    case FLT_GBACOLOR:   runLut(1, src, ss, sw, sh, dst, ds); break;
    case FLT_GRAY:       runLut(2, src, ss, sw, sh, dst, ds); break;
    case FLT_SCALE2X:    runScale2x(src, ss, sw, sh, dst, ds); break;
    case FLT_SCALE3X:    runScale3x(src, ss, sw, sh, dst, ds); break;
    case FLT_FSR1:       runFsr1(src, ss, sw, sh, dst, ds, ow, oh); break;
    default: break;
    }
}


// -----------------------------------------------------------------------------
// AMD FidelityFX FSR1 CPU port (EASU + RCAS), adapted for RGB565/Symbian ARM.
// Based on GPUOpen-Effects/FidelityFX-FSR, ffx_fsr1.h, MIT license.
// This is a scalar CPU implementation; no Qt, shader runtime, or GPU dependency.
// -----------------------------------------------------------------------------
static inline float fsrSat(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
static inline float fsrMin(float a, float b) { return a < b ? a : b; }
static inline float fsrMax(float a, float b) { return a > b ? a : b; }
static inline int fsrClamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

struct FsrColor { float r, g, b; };
static inline FsrColor fsrRead(const unsigned short* src, int stride, int w, int h, int x, int y) {
    unsigned p = src[fsrClamp(y, 0, h - 1) * stride + fsrClamp(x, 0, w - 1)];
    FsrColor c;
    c.r = ((p >> 11) & 31) / 31.0f;
    c.g = ((p >> 5) & 63) / 63.0f;
    c.b = (p & 31) / 31.0f;
    return c;
}
static inline unsigned short fsrPack(FsrColor c) {
    int r = (int)(fsrSat(c.r) * 31.0f + 0.5f);
    int g = (int)(fsrSat(c.g) * 63.0f + 0.5f);
    int b = (int)(fsrSat(c.b) * 31.0f + 0.5f);
    return (unsigned short)((r << 11) | (g << 5) | b);
}
static inline float fsrLuma(FsrColor c) { return c.b * 0.5f + c.r * 0.5f + c.g; }
static inline FsrColor fsrAdd(FsrColor a, FsrColor b) { FsrColor c = {a.r+b.r,a.g+b.g,a.b+b.b}; return c; }
static inline FsrColor fsrScale(FsrColor a, float s) { FsrColor c = {a.r*s,a.g*s,a.b*s}; return c; }
static inline FsrColor fsrClampColor(FsrColor v, FsrColor lo, FsrColor hi) {
    FsrColor c = {fsrMin(hi.r,fsrMax(lo.r,v.r)),fsrMin(hi.g,fsrMax(lo.g,v.g)),fsrMin(hi.b,fsrMax(lo.b,v.b))}; return c;
}
static inline FsrColor fsrTapColor(FsrColor c, float weight) { return fsrScale(c, weight); }

static void fsrSetDirection(float* dx, float* dy, float* length, float px, float py,
                            int quadrant, float a, float b, float c, float d, float e) {
    float w;
    if (quadrant == 0) w = (1.0f-px)*(1.0f-py);
    else if (quadrant == 1) w = px*(1.0f-py);
    else if (quadrant == 2) w = (1.0f-px)*py;
    else w = px*py;
    float dc = d-c, cb = c-b;
    float lx = fsrMax((float)fabs(dc),(float)fabs(cb));
    lx = lx > 1.0e-6f ? 1.0f/lx : 0.0f;
    float dirx = d-b;
    *dx += dirx*w;
    lx = fsrSat((float)fabs(dirx)*lx);
    *length += lx*lx*w;
    float ec = e-c, ca = c-a;
    float ly = fsrMax((float)fabs(ec),(float)fabs(ca));
    ly = ly > 1.0e-6f ? 1.0f/ly : 0.0f;
    float diry = e-a;
    *dy += diry*w;
    ly = fsrSat((float)fabs(diry)*ly);
    *length += ly*ly*w;
}
static void fsrTap(FsrColor* accum, float* weight, float ox, float oy,
                   float dx, float dy, float lenx, float leny,
                   float lob, float clip, FsrColor color) {
    float vx = (ox*dx + oy*dy)*lenx;
    float vy = (ox*(-dy) + oy*dx)*leny;
    float d2 = vx*vx + vy*vy;
    if (d2 > clip) d2 = clip;
    float wb = 0.4f*d2 - 1.0f;
    float wa = lob*d2 - 1.0f;
    wb *= wb; wa *= wa;
    wb = (25.0f/16.0f)*wb - (25.0f/16.0f-1.0f);
    float w = wb*wa;
    *accum = fsrAdd(*accum, fsrTapColor(color,w));
    *weight += w;
}
static void fsrEasu(const unsigned short* src, int ss, int sw, int sh,
                    unsigned short* dst, int ds, int ow, int oh) {
    for (int y=0; y<oh; ++y) {
        unsigned short* out = dst + y*ds;
        float sy = ((y+0.5f)*(float)sh/(float)oh)-0.5f;
        int iy = (int)floor(sy); float py = sy-iy;
        for (int x=0; x<ow; ++x) {
            float sx = ((x+0.5f)*(float)sw/(float)ow)-0.5f;
            int ix = (int)floor(sx); float px = sx-ix;
            // EASU's 12 source taps: b,c,e,f,g,h,i,j,k,l,n,o.
            FsrColor b=fsrRead(src,ss,sw,sh,ix,iy-1), c=fsrRead(src,ss,sw,sh,ix+1,iy-1);
            FsrColor i=fsrRead(src,ss,sw,sh,ix-1,iy+1), j=fsrRead(src,ss,sw,sh,ix,iy+1);
            FsrColor f=fsrRead(src,ss,sw,sh,ix,iy), e=fsrRead(src,ss,sw,sh,ix-1,iy);
            FsrColor k=fsrRead(src,ss,sw,sh,ix+1,iy+1), l=fsrRead(src,ss,sw,sh,ix+2,iy+1);
            FsrColor h=fsrRead(src,ss,sw,sh,ix+2,iy), g=fsrRead(src,ss,sw,sh,ix+1,iy);
            FsrColor o=fsrRead(src,ss,sw,sh,ix+1,iy+2), n=fsrRead(src,ss,sw,sh,ix,iy+2);
            float bl=fsrLuma(b), cl=fsrLuma(c), il=fsrLuma(i), jl=fsrLuma(j);
            float fl=fsrLuma(f), el=fsrLuma(e), kl=fsrLuma(k), ll=fsrLuma(l);
            float hl=fsrLuma(h), gl=fsrLuma(g), ol=fsrLuma(o), nl=fsrLuma(n);
            float dirx=0.0f, diry=0.0f, len=0.0f;
            fsrSetDirection(&dirx,&diry,&len,px,py,0,bl,el,fl,gl,jl);
            fsrSetDirection(&dirx,&diry,&len,px,py,1,cl,fl,gl,hl,kl);
            fsrSetDirection(&dirx,&diry,&len,px,py,2,fl,il,jl,kl,nl);
            fsrSetDirection(&dirx,&diry,&len,px,py,3,gl,jl,kl,ll,ol);
            float dirR=dirx*dirx+diry*diry;
            if (dirR < 1.0f/32768.0f) { dirx=1.0f; diry=0.0f; }
            else { float inv=1.0f/(float)sqrt(dirR); dirx*=inv; diry*=inv; }
            len *= 0.5f; len *= len;
            float adx=(float)fabs(dirx), ady=(float)fabs(diry);
            float dirMax=fsrMax(adx,ady);
            float stretch=dirMax>1.0e-6f?(dirx*dirx+diry*diry)/dirMax:1.0f;
            float lenx=1.0f+(stretch-1.0f)*len;
            float leny=1.0f-0.5f*len;
            float lob=0.5f+((0.25f-0.04f)-0.5f)*len;
            float clip=1.0f/lob;
            FsrColor mn={fsrMin(fsrMin(f.r,g.r),fsrMin(j.r,k.r)),fsrMin(f.g,fsrMin(g.g,fsrMin(j.g,k.g))),fsrMin(f.b,fsrMin(g.b,fsrMin(j.b,k.b)))};
            FsrColor mx={fsrMax(fsrMax(f.r,g.r),fsrMax(j.r,k.r)),fsrMax(f.g,fsrMax(g.g,fsrMax(j.g,k.g))),fsrMax(f.b,fsrMax(g.b,fsrMax(j.b,k.b)))};
            FsrColor ac={0,0,0}; float aw=0.0f;
            fsrTap(&ac,&aw,0.0f,-1.0f-py,dirx,diry,lenx,leny,lob,clip,b);
            fsrTap(&ac,&aw,1.0f-px,-1.0f-py,dirx,diry,lenx,leny,lob,clip,c);
            fsrTap(&ac,&aw,-1.0f-px,1.0f-py,dirx,diry,lenx,leny,lob,clip,i);
            fsrTap(&ac,&aw,-px,1.0f-py,dirx,diry,lenx,leny,lob,clip,j);
            fsrTap(&ac,&aw,-px,-py,dirx,diry,lenx,leny,lob,clip,f);
            fsrTap(&ac,&aw,-1.0f-px,-py,dirx,diry,lenx,leny,lob,clip,e);
            fsrTap(&ac,&aw,1.0f-px,1.0f-py,dirx,diry,lenx,leny,lob,clip,k);
            fsrTap(&ac,&aw,2.0f-px,1.0f-py,dirx,diry,lenx,leny,lob,clip,l);
            fsrTap(&ac,&aw,2.0f-px,-py,dirx,diry,lenx,leny,lob,clip,h);
            fsrTap(&ac,&aw,1.0f-px,-py,dirx,diry,lenx,leny,lob,clip,g);
            fsrTap(&ac,&aw,1.0f-px,2.0f-py,dirx,diry,lenx,leny,lob,clip,o);
            fsrTap(&ac,&aw,-px,2.0f-py,dirx,diry,lenx,leny,lob,clip,n);
            if ((float)fabs(aw)>1.0e-6f) ac=fsrScale(ac,1.0f/aw);
            else ac=f;
            out[x]=fsrPack(fsrClampColor(ac,mn,mx));
        }
    }
}
static unsigned short* g_fsrTmp = 0;
static int g_fsrTmpPixels = 0;
static void fsrRcas(const unsigned short* src, int ss, int w, int h,
                    unsigned short* dst, int ds) {
    const float sharpness=(float)pow(2.0,-0.2); // FsrRcasCon(0.2 stops)
    const float limit=0.25f-1.0f/16.0f;
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        FsrColor b=fsrRead(src,ss,w,h,x,y-1), d=fsrRead(src,ss,w,h,x-1,y);
        FsrColor e=fsrRead(src,ss,w,h,x,y), f=fsrRead(src,ss,w,h,x+1,y), hh=fsrRead(src,ss,w,h,x,y+1);
        float bl=fsrLuma(b), dl=fsrLuma(d), el=fsrLuma(e), fl=fsrLuma(f), hl=fsrLuma(hh);
        float mnR=fsrMin(fsrMin(b.r,d.r),fsrMin(f.r,hh.r)), mnG=fsrMin(fsrMin(b.g,d.g),fsrMin(f.g,hh.g)), mnB=fsrMin(fsrMin(b.b,d.b),fsrMin(f.b,hh.b));
        float mxR=fsrMax(fsrMax(b.r,d.r),fsrMax(f.r,hh.r)), mxG=fsrMax(fsrMax(b.g,d.g),fsrMax(f.g,hh.g)), mxB=fsrMax(fsrMax(b.b,d.b),fsrMax(f.b,hh.b));
        float hitMinR=fsrMin(mnR,e.r)/(4.0f*mxR+1.0e-6f), hitMinG=fsrMin(mnG,e.g)/(4.0f*mxG+1.0e-6f), hitMinB=fsrMin(mnB,e.b)/(4.0f*mxB+1.0e-6f);
        float hitMaxR=(1.0f-fsrMax(mxR,e.r))/(4.0f*mnR-4.0f+1.0e-6f), hitMaxG=(1.0f-fsrMax(mxG,e.g))/(4.0f*mnG-4.0f+1.0e-6f), hitMaxB=(1.0f-fsrMax(mxB,e.b))/(4.0f*mnB-4.0f+1.0e-6f);
        float lr=fsrMax(-hitMinR,hitMaxR), lg=fsrMax(-hitMinG,hitMaxG), lb=fsrMax(-hitMinB,hitMaxB);
        float lobe=fsrMax(-limit,fsrMin(fsrMax(lr,fsrMax(lg,lb)),0.0f))*sharpness;
        float rcp=1.0f/(4.0f*lobe+1.0f);
        FsrColor outc;
        outc.r=(lobe*b.r+lobe*d.r+lobe*hh.r+lobe*f.r+e.r)*rcp;
        outc.g=(lobe*b.g+lobe*d.g+lobe*hh.g+lobe*f.g+e.g)*rcp;
        outc.b=(lobe*b.b+lobe*d.b+lobe*hh.b+lobe*f.b+e.b)*rcp;
        dst[y*ds+x]=fsrPack(outc);
    }
}
static void runFsr1(const unsigned short* src,int ss,int sw,int sh,unsigned short* dst,int ds,int ow,int oh) {
    int pixels=ow*oh;
    if (!g_fsrTmp || g_fsrTmpPixels<pixels) {
        delete[] g_fsrTmp; g_fsrTmp=new unsigned short[pixels]; g_fsrTmpPixels=g_fsrTmp?pixels:0;
    }
    if (!g_fsrTmp) { // Safe fallback if the temporary RCAS buffer cannot be allocated.
        fsrEasu(src,ss,sw,sh,dst,ds,ow,oh);
        return;
    }
    fsrEasu(src,ss,sw,sh,dst,ds,ow,oh);
    fsrRcas(dst,ds,ow,oh,g_fsrTmp,ow);
    for(int y=0;y<oh;++y) memcpy(dst+y*ds,g_fsrTmp+y*ow,ow*2);
}
