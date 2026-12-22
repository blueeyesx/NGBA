// Kanvas RGB565 portabel (tanpa Qt, tanpa API Symbian) dengan bentuk beranti-alias.
#ifndef NGBA_CANVAS_H
#define NGBA_CANVAS_H

struct Canvas { unsigned short* px; int w, h, stride; };          // stride dalam piksel
struct Image  { unsigned short* px; int w, h; };                    // RGB565 rapat (stride = w)

#define RGB(r,g,b) ((unsigned)(((r) << 16) | ((g) << 8) | (b)))

void cvFill(Canvas& c, int x, int y, int w, int h, unsigned rgb);
void cvBlend(Canvas& c, int x, int y, int w, int h, unsigned rgb, int alpha);
// persegi bulat: isi + garis tepi (garis di tengah tepi, seperti QPainter). alpha 0..255
void cvRRect(Canvas& c, float x, float y, float w, float h, float rad,
             unsigned fillRgb, int fillA, unsigned strokeRgb, int strokeA, float strokeW);
void cvLine(Canvas& c, float x0, float y0, float x1, float y1, unsigned rgb, int alpha, float width);
// gambar diskalakan (tetangga terdekat); opacity 0..255; flipY = cermin vertikal; sumber boleh potongan (sy0..sy1)
void cvImage(Canvas& c, const Image& im, int dx, int dy, int dw, int dh, int opacity, bool flipY, int sy0, int sy1);
// gambar RGB565 tanpa alpha ke persegi target (tetangga terdekat atau bilinear)
void cvBlit(Canvas& c, const unsigned short* src, int sstride, int sw, int sh, int dx, int dy, int dw, int dh, bool smooth);

#endif
