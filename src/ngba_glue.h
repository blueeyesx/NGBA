/* NGBA - lapisan penghubung ke core gpSP (C murni, tanpa Qt).
 * Satu instance saja. Semua dipanggil dari thread utama (Symbian active scheduler). */
#ifndef NGBA_GLUE_H
#define NGBA_GLUE_H
#ifdef __cplusplus
extern "C" {
#endif

#define NGBA_W 240
#define NGBA_H 160

/* id tombol = urutan RETRO_DEVICE_ID_JOYPAD_* (dipakai UI) */
enum { NK_B = 0, NK_Y = 1, NK_SELECT = 2, NK_START = 3, NK_UP = 4, NK_DOWN = 5, NK_LEFT = 6,
       NK_RIGHT = 7, NK_A = 8, NK_X = 9, NK_L = 10, NK_R = 11, NK_L2 = 12, NK_R2 = 13 };

/* biosPath boleh null / tidak ada (pakai BIOS HLE). saveDir: folder .sav. Mengembalikan 0 bila sukses,
 * selain itu kode galat (lihat ngba_error()). */
int  ngba_load(const char* romPath, const char* biosPath, const char* saveDir, int skipBios, int audioRate);
void ngba_unload(void);
int  ngba_running(void);
void ngba_log_enable(int on);      /* penulisan ngba.log ON/OFF */
const char* ngba_error(void);
unsigned ngba_flush_count(void);     /* berapa kali cache dynarec dikosongkan */
void ngba_set_jit_cache(int mb);      /* 2..8 MB */
void ngba_set_audio_slow(int pct);    /* 0..10 % */
int ngba_jit_start(void);            /* aktifkan dynarec */
void ngba_jit_stop(void);
void ngba_trace(const char* msg);   /* diisi oleh ngba_app.cpp */

void ngba_skip_once(void);                 /* lewati gambar 1 frame */
void ngba_run_frame(void);                 /* jalankan 1 frame GBA + tarik audio ke ring */
void ngba_set_key(int id, int down);
int  ngba_pressed(int id);
const unsigned short* ngba_video(void);    /* RGB565, NGBA_W x NGBA_H, stride = NGBA_W piksel */
unsigned ngba_frame_count(void);           /* hanya naik untuk frame yang benar-benar digambar */
double ngba_native_fps(void);
void ngba_set_frameskip(int n);            /* gambar 1 dari (n+1) frame */
unsigned ngba_idle_loop(void);             /* alamat idle loop terdeteksi (diagnosa) */
int  ngba_frame_rendered(void);            /* frame terakhir digambar? */

/* audio: stereo interleaved int16. Mengembalikan jumlah frame (pasangan L/R) yang diisi, sisanya diisi nol. */
int  ngba_audio_read(short* out, int frames);
void ngba_audio_stretch(int on);
int  ngba_audio_avail(void);
void ngba_audio_enable(int on);
void ngba_set_audio_rate(int rate);        /* ganti laju keluaran saat game berjalan */

int  ngba_save_state(const char* path);
int  ngba_load_state(const char* path);
void ngba_save_ram(void);                  /* tidak perlu dipanggil manual; save RAM ditulis oleh core tiap perubahan */

#ifdef __cplusplus
}
#endif
#endif
