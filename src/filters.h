#pragma once
// Filter video NGBA. Semua bekerja pada piksel RGB565 (format asli core: tanpa konversi ke 32-bit).
// FLT_NONE = skala Qt tercepat (tanpa penghalusan); FLT_BILINEAR = skala Qt dengan penghalusan (bilinear).
// Urutan di menu = urutan enum. Filter berat (HQ/xBRZ/FXAA) sengaja tidak ada: ARM11 330 MHz tidak sanggup.
enum { FLT_NONE = 0, FLT_BILINEAR, FLT_SCANLINES, FLT_SCANVIVID, FLT_VIVID, FLT_GBACOLOR, FLT_GRAY,
       FLT_SCALE2X, FLT_SCALE3X, FLT_SCALE2X_HQ, FLT_SCALE3X_HQ, FLT_FSR1, FLT_SHARP, FLT_FSRFAST, FLT_COUNT };

const char* fltName(int f);
// Level garis Scanlines: 0 = tipis, 1 = sedang, 2 = tebal
void fltSetScanLevel(int level);
// Menentukan filter efektif dan ukuran keluarannya untuk layar target tw x th. Mengembalikan filter efektif.
int  fltPlan(int f, int sw, int sh, int tw, int th, int* ow, int* oh);
// true bila hasil (ow x oh) sebaiknya diperkecil dengan penghalusan oleh Qt
bool fltSmooth(int eff);
void fltRun(int eff, const unsigned short* src, int sstride, int sw, int sh,
            unsigned short* dst, int dstride, int ow, int oh);
