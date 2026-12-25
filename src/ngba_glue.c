#include "ngba_glue.h"
#include <mgba/core/core.h>
#include <mgba/core/config.h>
#include <mgba/core/blip_buf.h>
#include <mgba/core/serialize.h>
#include <mgba/core/log.h>
#include <mgba/gba/core.h>
#include <mgba/gba/interface.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/input.h>
#include <mgba/internal/gba/overrides.h>   /* IDLE_LOOP_NONE */
#include <mgba-util/vfs.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define RING_FRAMES 16384            /* ~0,5 detik pada 32 kHz */

static struct mCore* g_core = 0;
static unsigned short g_video[NGBA_W * NGBA_H] __attribute__((aligned(4)));
static unsigned g_keys = 0;
static unsigned g_fc = 0;
static int g_rendered = 1;
static int g_skip = 0;
static int g_rate = 32000;
static int g_audioOn = 1;
static short* g_ring = 0;
static int g_rHead = 0, g_rCount = 0;
static short* g_tmp = 0;
static char g_err[160] = "";
static struct VFile* g_romVf = 0;

/* Tanpa logger, mGBA memakai printf: di Symbian itu membuka jendela konsol di atas aplikasi. */
static void silentLog(struct mLogger* logger, int category, enum mLogLevel level, const char* format, va_list args) {
	(void) logger; (void) category; (void) args;
	static int n = 0;
	if ((level & (mLOG_FATAL | mLOG_ERROR)) && n < 10) { ++n; ngba_trace(format); }
}
static struct mLogger g_logger;

static const char* baseName(const char* p) {
	const char* s = p;
	for (; *p; ++p) if (*p == '/' || *p == '\\') s = p + 1;
	return s;
}

static void setErr(const char* m) { strncpy(g_err, m, sizeof(g_err) - 1); g_err[sizeof(g_err) - 1] = 0; }
const char* ngba_error(void) { return g_err; }
int ngba_running(void) { return g_core != 0; }

static void* g_romBuf = 0;

int ngba_load(const char* romPath, const char* biosPath, const char* saveDir, int skipBios, int audioRate) {
	struct VFile* rom;
	char savePath[512];
	const char* bn;
	size_t n;
	struct VFile* sv;

	ngba_unload();
	g_err[0] = 0;
	if (audioRate < 8000) audioRate = 8000;
	g_rate = audioRate;

	{   /* ROM -> memori */
		FILE* f;
		ngba_trace("L1 buka ROM");
		f = fopen(romPath, "rb");
		long sz; size_t got;
		if (!f) { setErr("ROM tidak bisa dibuka"); return 1; }
		fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
		if (sz < 0xC0 || sz > 0x2000000) { fclose(f); setErr("ukuran ROM tidak valid"); return 2; }
		g_romBuf = malloc((size_t) sz);
		if (!g_romBuf) { fclose(f); setErr("memori tidak cukup untuk ROM"); return 3; }
		ngba_trace("L2 baca ROM");
		got = fread(g_romBuf, 1, (size_t) sz, f);
		fclose(f);
		if (got != (size_t) sz) { free(g_romBuf); g_romBuf = 0; setErr("ROM terpotong saat dibaca"); return 4; }
		rom = VFileFromMemory(g_romBuf, (size_t) sz);
		if (!rom) { free(g_romBuf); g_romBuf = 0; setErr("VFile ROM gagal"); return 5; }
	}
	g_romVf = rom;

	g_logger.log = silentLog;
	g_logger.filter = 0;
	mLogSetDefaultLogger(&g_logger);

	ngba_trace("L3 buat core");
	g_core = GBACoreCreate();
	if (!g_core) { setErr("GBACoreCreate gagal"); ngba_unload(); return 10; }
	ngba_trace("L4 init core");
	if (!g_core->init(g_core)) { setErr("core init gagal"); free(g_core); g_core = 0; ngba_unload(); return 11; }
	ngba_trace("L5 config");
	mCoreInitConfig(g_core, NULL);   /* wajib: _GBACoreReset membaca konfigurasi */

	memset(g_video, 0, sizeof(g_video));
	g_core->setVideoBuffer(g_core, (color_t*) g_video, NGBA_W);
	g_core->setAudioBufferSize(g_core, 2048);

	g_core->opts.useBios = 0;
	g_core->opts.skipBios = skipBios ? 1 : 0;
	if (biosPath && *biosPath) {
		struct VFile* b = VFileOpen(biosPath, O_RDONLY);
		if (b) {
			if (g_core->loadBIOS(g_core, b, 0)) g_core->opts.useBios = 1;
			else b->close(b);
		}
	}

	ngba_trace("L6 loadROM");
	if (!g_core->loadROM(g_core, rom)) {
		setErr("ROM ditolak core (bukan ROM GBA?)");
		g_romVf = 0;                    /* loadROM gagal: VFile masih milik kita */
		rom->close(rom);
		mCoreConfigDeinit(&g_core->config);
		g_core->deinit(g_core); g_core = 0;
		ngba_unload();
		return 12;
	}

	/* Save RAM: <saveDir>/<nama rom tanpa ekstensi>.sav */
	bn = baseName(romPath);
	n = strlen(bn);
	{
		const char* dot = strrchr(bn, '.');
		if (dot) n = (size_t) (dot - bn);
	}
	{
		const char* dir = (saveDir && *saveDir) ? saveDir : ".";
		size_t dl = strlen(dir);
		if (dl > sizeof(savePath) - 270) dl = sizeof(savePath) - 270;
		if (n > 255) n = 255;
		memcpy(savePath, dir, dl);
		savePath[dl] = '/';
		memcpy(savePath + dl + 1, bn, n);
		strcpy(savePath + dl + 1 + n, ".sav");
	}
	ngba_trace("L7 file save");
	/* USE_VFS_FILE mengabaikan O_CREAT ("r+b"): buat dulu file yang belum ada. */
	{
		FILE* s = fopen(savePath, "ab");
		if (s) fclose(s);
	}
	sv = VFileOpen(savePath, O_RDWR);
	if (sv) g_core->loadSave(g_core, sv);

	ngba_trace("L8 siapkan audio");
	{   /* audio: blip di clock core -> laju keluaran */
		blip_set_rates(g_core->getAudioChannel(g_core, 0), g_core->frequency(g_core), g_rate);
		blip_set_rates(g_core->getAudioChannel(g_core, 1), g_core->frequency(g_core), g_rate);
	}
	g_ring = (short*) malloc(RING_FRAMES * 2 * sizeof(short));
	g_tmp = (short*) malloc(4096 * 2 * sizeof(short));
	if (!g_ring || !g_tmp) { setErr("memori audio tidak cukup"); ngba_unload(); return 13; }
	g_rHead = g_rCount = 0;

	g_keys = 0; g_fc = 0; g_rendered = 1;
	ngba_trace("L9 reset core");
	g_core->reset(g_core);
	ngba_trace("L10 reset selesai");
	{   /* lewati putaran tunggu (idle loop) game: hemat CPU ARM yang diemulasikan */
		struct GBA* gba = (struct GBA*) g_core->board;
		if (gba->idleLoop == IDLE_LOOP_NONE) gba->idleOptimization = IDLE_LOOP_DETECT;
	}
#ifdef __thumb__
	ngba_trace("Build: THUMB");
#else
	ngba_trace("Build: ARM");
#endif
	((struct GBA*) g_core->board)->video.frameskip = g_skip;
	return 0;
}

void ngba_unload(void) {
	if (g_core) {
		g_core->unloadROM(g_core);           /* menutup VFile ROM + save, menulis save terakhir */
		mCoreConfigDeinit(&g_core->config);
		g_core->deinit(g_core);
		g_core = 0;
	}
	g_romVf = 0;
	if (g_romBuf) { free(g_romBuf); g_romBuf = 0; }
	if (g_ring) { free(g_ring); g_ring = 0; }
	if (g_tmp) { free(g_tmp); g_tmp = 0; }
	g_rHead = g_rCount = 0;
}

static const unsigned char KEYMAP[14] = {
	/* B  Y  SEL START UP DOWN LEFT RIGHT A  X  L  R  L2 R2 */
	GBA_KEY_B, 0xFF, GBA_KEY_SELECT, GBA_KEY_START, GBA_KEY_UP, GBA_KEY_DOWN, GBA_KEY_LEFT,
	GBA_KEY_RIGHT, GBA_KEY_A, 0xFF, GBA_KEY_L, GBA_KEY_R, 0xFF, 0xFF
};

void ngba_set_key(int id, int down) {
	unsigned char k;
	if (id < 0 || id >= 14) return;
	if (down) g_keys |= 1u << id; else g_keys &= ~(1u << id);
	if (!g_core) return;
	k = KEYMAP[id];
	if (k == 0xFF) return;
	if (down) g_core->addKeys(g_core, 1u << k); else g_core->clearKeys(g_core, 1u << k);
}

int ngba_pressed(int id) { return (id >= 0 && id < 16) ? (int) ((g_keys >> id) & 1) : 0; }
const unsigned short* ngba_video(void) { return g_video; }
unsigned ngba_frame_count(void) { return g_fc; }
int ngba_frame_rendered(void) { return g_rendered; }
unsigned ngba_idle_loop(void) { return g_core ? ((struct GBA*) g_core->board)->idleLoop : 0; }

double ngba_native_fps(void) {
	if (!g_core) return 59.7275;
	return (double) g_core->frequency(g_core) / (double) g_core->frameCycles(g_core);
}

void ngba_set_frameskip(int n) {
	if (n < 0) n = 0;
	if (n > 9) n = 9;
	g_skip = n;
	if (g_core) {
		struct GBA* gba = (struct GBA*) g_core->board;
		gba->video.frameskip = n;
		if (gba->video.frameskipCounter > n) gba->video.frameskipCounter = n;
	}
}

static void ringPush(const short* s, int frames) {
	int i;
	for (i = 0; i < frames; ++i) {
		int pos;
		if (g_rCount >= RING_FRAMES) {     /* penuh: buang yang paling lama */
			g_rHead = (g_rHead + 1) % RING_FRAMES; --g_rCount;
		}
		pos = (g_rHead + g_rCount) % RING_FRAMES;
		g_ring[pos * 2] = s[i * 2]; g_ring[pos * 2 + 1] = s[i * 2 + 1];
		++g_rCount;
	}
}

void ngba_run_frame(void) {
	struct GBA* gba;
	int willRender, avail;
	blip_t* l; blip_t* r;
	if (!g_core) return;
	gba = (struct GBA*) g_core->board;
	willRender = gba->video.frameskipCounter <= 0;
	g_core->runFrame(g_core);
	g_rendered = willRender;
	if (willRender) ++g_fc;

	l = g_core->getAudioChannel(g_core, 0);
	r = g_core->getAudioChannel(g_core, 1);
	avail = blip_samples_avail(l);
	if (avail > 4096) avail = 4096;
	if (avail > 0) {
		blip_read_samples(l, g_tmp, avail, 1);
		blip_read_samples(r, g_tmp + 1, avail, 1);
		if (g_audioOn) ringPush(g_tmp, avail);
	}
	/* sisa sampel (bila > 4096) dibuang supaya blip tidak menumpuk */
	{
		int rest = blip_samples_avail(l);
		if (rest > 0) { blip_clear(l); blip_clear(r); }
	}
}

void ngba_set_audio_rate(int rate) {
	if (rate < 8000) rate = 8000;
	g_rate = rate;
	if (g_core) {
		blip_set_rates(g_core->getAudioChannel(g_core, 0), g_core->frequency(g_core), g_rate);
		blip_set_rates(g_core->getAudioChannel(g_core, 1), g_core->frequency(g_core), g_rate);
	}
	g_rHead = g_rCount = 0;
}

int ngba_audio_avail(void) { return g_rCount; }
void ngba_audio_enable(int on) { g_audioOn = on ? 1 : 0; if (!on) { g_rHead = g_rCount = 0; } }

int ngba_audio_read(short* out, int frames) {
	int i, n = frames < g_rCount ? frames : g_rCount;
	for (i = 0; i < n; ++i) {
		int pos = (g_rHead + i) % RING_FRAMES;
		out[i * 2] = g_ring[pos * 2]; out[i * 2 + 1] = g_ring[pos * 2 + 1];
	}
	g_rHead = (g_rHead + n) % RING_FRAMES; g_rCount -= n;
	for (i = n; i < frames; ++i) { out[i * 2] = 0; out[i * 2 + 1] = 0; }
	return n;
}

int ngba_save_state(const char* path) {
	struct VFile* vf; int ok;
	if (!g_core) return 0;
	vf = VFileOpen(path, O_CREAT | O_TRUNC | O_RDWR);
	if (!vf) return 0;
	ok = mCoreSaveStateNamed(g_core, vf, SAVESTATE_SAVEDATA | SAVESTATE_RTC);
	vf->close(vf);
	return ok ? 1 : 0;
}

int ngba_load_state(const char* path) {
	struct VFile* vf; int ok;
	if (!g_core) return 0;
	vf = VFileOpen(path, O_RDONLY);
	if (!vf) return 0;
	ok = mCoreLoadStateNamed(g_core, vf, SAVESTATE_SAVEDATA | SAVESTATE_RTC);
	vf->close(vf);
	if (ok) {   /* tombol yang sedang ditekan harus dipasang ulang setelah state dimuat */
		int i;
		g_core->setKeys(g_core, 0);
		for (i = 0; i < 14; ++i) if ((g_keys >> i) & 1 && KEYMAP[i] != 0xFF) g_core->addKeys(g_core, 1u << KEYMAP[i]);
		((struct GBA*) g_core->board)->video.frameskip = g_skip;
	}
	return ok ? 1 : 0;
}

void ngba_save_ram(void) {}
