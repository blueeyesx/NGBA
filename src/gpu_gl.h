#pragma once
#include <stdlib.h>
#include <w32std.h>
#include <GLES/gl.h>
#include <GLES/egl.h>
#include "ui_engine.h"

// Tampilan game lewat OpenGL ES 1.1 (N95: PowerVR MBX).
class CGpu {
public:
    CGpu();
    ~CGpu() { Release(); free(iBig); }
    bool Show(RWindow& win, const GpuInfo& g, const Canvas& ov, IPlatform& log);
    void Release();
private:
    bool Init(RWindow& win, IPlatform& log);
    EGLDisplay iDpy; EGLSurface iSurf; EGLContext iCtx;
    GLuint iTex[2]; int iTexW, iTexH;
    unsigned short* iBig; int iBigN;
    unsigned short iOv[256 * 64];
};
