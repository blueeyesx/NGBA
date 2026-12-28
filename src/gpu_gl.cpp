#include <stdlib.h>
#include <stdio.h>
#include "gpu_gl.h"

CGpu::CGpu() : iDpy(EGL_NO_DISPLAY), iSurf(EGL_NO_SURFACE), iCtx(EGL_NO_CONTEXT), iTexW(0), iTexH(0), iBig(0), iBigN(0) {}

void CGpu::Release() {
    if (iDpy == EGL_NO_DISPLAY) return;
    eglMakeCurrent(iDpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (iSurf != EGL_NO_SURFACE) eglDestroySurface(iDpy, iSurf);
    if (iCtx != EGL_NO_CONTEXT) eglDestroyContext(iDpy, iCtx);
    eglTerminate(iDpy);
    iDpy = EGL_NO_DISPLAY; iSurf = EGL_NO_SURFACE; iCtx = EGL_NO_CONTEXT; iTexW = iTexH = 0;
}

bool CGpu::Init(RWindow& win, IPlatform& log) {
    iDpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (iDpy == EGL_NO_DISPLAY || !eglInitialize(iDpy, 0, 0)) return false;
    const TDisplayMode m = win.DisplayMode();
    const EGLint bits = (m == EColor16MU || m == EColor16MA) ? 32 : (m == EColor16M ? 24 : 16);
    const EGLint attr[] = { EGL_BUFFER_SIZE, bits, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_NONE };
    EGLConfig cfg; EGLint n = 0;
    if (!eglChooseConfig(iDpy, attr, &cfg, 1, &n) || n < 1) return false;
    iSurf = eglCreateWindowSurface(iDpy, cfg, (NativeWindowType)&win, 0);
    iCtx = eglCreateContext(iDpy, cfg, EGL_NO_CONTEXT, 0);
    if (iSurf == EGL_NO_SURFACE || iCtx == EGL_NO_CONTEXT || !eglMakeCurrent(iDpy, iSurf, iSurf, iCtx)) return false;
    glGenTextures(2, iTex);
    for (int i = 0; i < 2; ++i) {
        glBindTexture(GL_TEXTURE_2D, iTex[i]);
        glTexParameterx(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameterx(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameterx(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameterx(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, iTex[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 64, 0, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    char t[128]; const char* r = (const char*)glGetString(GL_RENDERER);
    sprintf(t, "GPU: %.100s", r ? r : "?"); log.Log(t);
    return true;
}

// Scale2x / Scale3x dihitung CPU; GPU hanya menskalakan hasilnya.
static void scaleNx(int n, const unsigned short* s, int w, int h, unsigned short* d) {
    for (int y = 0; y < h; ++y) {
        const unsigned short* c = s + y * w;
        const unsigned short* u = y ? c - w : c;
        const unsigned short* l = y < h - 1 ? c + w : c;
        unsigned short* o = d + y * n * w * n;
        for (int x = 0; x < w; ++x, o += n) {
            const int xl = x ? x - 1 : 0, xr = x < w - 1 ? x + 1 : x;
            const unsigned short B = u[x], D = c[xl], E = c[x], F = c[xr], H = l[x];
            const bool edge = B != H && D != F;
            const int W = w * n;
            for (int j = 0; j < n; ++j) for (int i = 0; i < n; ++i) o[j * W + i] = E;
            if (!edge) continue;
            const int e = n - 1;
            if (D == B) o[0] = D;
            if (B == F) o[e] = F;
            if (D == H) o[e * W] = D;
            if (H == F) o[e * W + e] = F;
            if (n == 3) {
                const unsigned short A = u[xl], C = u[xr], G = l[xl], I = l[xr];
                if ((D == B && E != C) || (B == F && E != A)) o[1] = B;
                if ((D == B && E != G) || (D == H && E != A)) o[W] = D;
                if ((B == F && E != I) || (H == F && E != C)) o[W + 2] = F;
                if ((D == H && E != I) || (H == F && E != G)) o[2 * W + 1] = H;
            }
        }
    }
}

static void quad(int x, int y, int w, int h, float u, float v) {
    const GLshort p[8] = { (GLshort)x, (GLshort)y, (GLshort)(x + w), (GLshort)y,
                           (GLshort)x, (GLshort)(y + h), (GLshort)(x + w), (GLshort)(y + h) };
    const GLfloat t[8] = { 0, 0, u, 0, 0, v, u, v };
    glVertexPointer(2, GL_SHORT, 0, p);
    glTexCoordPointer(2, GL_FLOAT, 0, t);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

bool CGpu::Show(RWindow& win, const GpuInfo& g, const Canvas& ov, IPlatform& log) {
    if (iDpy == EGL_NO_DISPLAY && !Init(win, log)) { Release(); return false; }
    const int n = g.filter == GPU_SCALE2X ? 2 : (g.filter == GPU_SCALE3X ? 3 : 1);
    const unsigned short* px = g.src; int sw = g.sw * n, sh = g.sh * n;
    if (n > 1) {
        if (sw * sh > iBigN) { free(iBig); iBig = (unsigned short*)malloc(sw * sh * 2); iBigN = iBig ? sw * sh : 0; }
        if (!iBig) return false;
        scaleNx(n, g.src, g.sw, g.sh, iBig); px = iBig;
    }
    const int tw = n == 1 ? 256 : (n == 2 ? 512 : 1024), th = n == 1 ? 256 : 512;
    const int W = win.Size().iWidth, H = win.Size().iHeight;
    glViewport(0, 0, W, H);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrthof(0, W, H, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    if (g.flip) { glTranslatef((GLfloat)W, (GLfloat)H, 0); glRotatef(180, 0, 0, 1); }
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glBindTexture(GL_TEXTURE_2D, iTex[0]);
    if (tw != iTexW || th != iTexH) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, tw, th, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 0);
        iTexW = tw; iTexH = th;
    }
    const GLint f = (g.filter == GPU_NONE || g.filter == GPU_NEAREST) ? GL_NEAREST : GL_LINEAR;
    glTexParameterx(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
    glTexParameterx(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, sw, sh, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, px);
    glDisable(GL_BLEND);
    quad(g.x, g.y, g.w, g.h, (float)sw / tw, (float)sh / th);
    if (g.overlay) {                       // FPS dan lencana: hitam = transparan
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 256; ++x) {
                const unsigned p = (x < ov.w && y < ov.h) ? ov.px[y * ov.stride + x] : 0;
                iOv[y * 256 + x] = (unsigned short)(p ? ((p & 0xFFC0) | ((p & 31) << 1) | 1) : 0);
            }
        glBindTexture(GL_TEXTURE_2D, iTex[1]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 64, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, iOv);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        quad(0, 0, 256, 64, 1, 1);
    }
    return glGetError() == GL_NO_ERROR && eglSwapBuffers(iDpy, iSurf);
}
