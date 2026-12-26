/* NGBA - WSOLA: meregangkan/memadatkan suara tanpa mengubah nada, supaya tidak putus saat FPS turun. */
#ifndef NGBA_WSOLA_H
#define NGBA_WSOLA_H
#ifdef __cplusplus
extern "C" {
#endif
void wsola_reset(void);
/* isi out dengan 'frames' sampel stereo; kembalikan jumlah yang benar-benar berisi suara */
int wsola_process(short* out, int frames, int rate);
#ifdef __cplusplus
}
#endif
#endif
