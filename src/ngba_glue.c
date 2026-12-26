/* NGBA - lapisan penghubung ke core gpSP (C murni). Antarmukanya (ngba_glue.h) sama seperti versi mGBA,
 * sehingga emu.cpp dan UI tidak perlu berubah. */
#include "common.h"
#include "ngba_glue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RING_FRAMES 16384
#define TMP_FRAMES  4096
#define SAVE_MAX    (128 * 1024)
extern bool require_m1_hle_bios;
extern int ngba_rom_lazy;
extern u32 ngba_rom_sigs;
void ngba_preload_one(void);
static unsigned g_tick = 0;

static unsigned short g_video[GBA_SCREEN_BUFFER_SIZE / 2] __attribute__((aligned(4)));
static int g_loaded = 0;
static unsigned g_keys = 0, g_fc = 0, g_oldPad = 0;
static int g_rendered = 1, g_skip = 0, g_skipCnt = 0, g_skipOnce = 0;
static int g_rate = 32000, g_audioOn = 1, g_stretch = 0;
static short* g_ring = 0;
static short* g_tmp = 0;
static int g_rHead = 0, g_rCount = 0;
static unsigned g_frac = 0;                 /* resampler: posisi 16.16 */
static int g_prevL = 0, g_prevR = 0;
static char g_err[160] = "";
static char g_savePath[512];
static unsigned g_saveSum = 0, g_saveTick = 0;
static int g_saveBackedUp = 0;

static void setErr(const char* m) { strncpy(g_err, m, sizeof(g_err) - 1); g_err[sizeof(g_err) - 1] = 0; }
const char* ngba_error(void) { return g_err; }
int ngba_running(void) { return g_loaded; }

static const char* baseName(const char* p) {
	const char* s = p;
	for (; *p; ++p) if (*p == '/' || *p == '\\') s = p + 1;
	return s;
}

/* ---- save game (.sav): gpSP hanya menyimpannya di RAM, jadi ditulis di sini ---- */
static unsigned saveSum(void) {
	unsigned h = 2166136261u, i;
	for (i = 0; i < SAVE_MAX; i += 4) h = (h ^ *(const u32*) (gamepak_backup + i)) * 16777619u;
	return h;
}

static unsigned saveSize(void) {
	if (backup_type == BACKUP_SRAM) return 32 * 1024;
	if (backup_type == BACKUP_FLASH) return flash_bank_cnt == FLASH_SIZE_128KB ? 128 * 1024 : 64 * 1024;
	if (backup_type == BACKUP_EEPROM) return eeprom_size == EEPROM_8_KBYTE ? 8 * 1024 : 512;
	return 0;
}

/* salin .sav lama sekali saja ke .sav.bak sebelum pertama kali ditimpa */
static void backupSave(void) {
	char bak[520]; FILE* in; FILE* out; char buf[1024]; size_t n;
	sprintf(bak, "%s.bak", g_savePath);
	out = fopen(bak, "rb");
	if (out) { fclose(out); return; }
	in = fopen(g_savePath, "rb");
	if (!in) return;
	out = fopen(bak, "wb");
	if (out) {
		while ((n = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, n, out);
		fclose(out);
	}
	fclose(in);
}

void ngba_save_ram(void) {
	unsigned sum, n; FILE* f;
	if (!g_loaded) return;
	sum = saveSum();
	if (sum == g_saveSum) return;
	n = saveSize();
	if (!n) return;
	if (!g_saveBackedUp) { backupSave(); g_saveBackedUp = 1; }
	f = fopen(g_savePath, "r+b");                 /* pertahankan ekor file (mis. data RTC) */
	if (!f) f = fopen(g_savePath, "wb");
	if (!f) { ngba_trace("Save: file .sav tidak bisa ditulis"); return; }
	if (fwrite(gamepak_backup, 1, n, f) == n) g_saveSum = sum;
	fclose(f);
}

int ngba_load(const char* romPath, const char* biosPath, const char* saveDir, int skipBios, int audioRate) {
	struct retro_game_info info;
	int haveBios = 0;
	FILE* f; long sz;
	char sigPath[520]; u32 sig[4]; u32 idWord = 0;

	ngba_unload();
	g_err[0] = 0;
	g_rate = audioRate < 8000 ? 8000 : audioRate;

	ngba_trace("L1 buka ROM");
	f = fopen(romPath, "rb");
	if (!f) { setErr("ROM tidak bisa dibuka"); return 1; }
	fseek(f, 0, SEEK_END); sz = ftell(f); fclose(f);
	if (sz < 0xC0 || sz > 0x2000000) { setErr("ukuran ROM tidak valid"); return 2; }

	ngba_trace("Build gpSP r10 (muat cepat)");
	ngba_trace("L2 siapkan memori gpSP");
	dynarec_enable = 0;
	init_gamepak_buffer();
	/* minimal 2 MB untuk ROM; bila ROM lebih besar dari buffer, gpSP memuatnya per halaman */
	if (gamepak_buffer_count < 2) { memory_term(); setErr("memori tidak cukup untuk ROM"); return 3; }
	g_ring = (short*) malloc(RING_FRAMES * 2 * sizeof(short));
	g_tmp = (short*) malloc(TMP_FRAMES * 2 * sizeof(short));
	if (!g_ring || !g_tmp) { setErr("memori audio tidak cukup"); ngba_unload(); return 13; }

	sound_freq_bits = 15;                 /* 32768 Hz di dalam core */
	sound_frequency = 1u << 15;
	init_sound();
	sound_frequency_changed();
	gba_screen_pixels = g_video;
	memset(g_video, 0, sizeof(g_video));

	if (biosPath && *biosPath && load_bios((char*) biosPath) == 0 && bios_rom[0] == 0x18) haveBios = 1;
	if (!haveBios) memcpy(bios_rom, open_gba_bios_rom, sizeof(bios_rom));

	{   /* <saveDir>/<nama rom tanpa ekstensi>.sav */
		const char* bn = baseName(romPath);
		const char* dot = strrchr(bn, '.');
		const char* dir = (saveDir && *saveDir) ? saveDir : ".";
		int n = dot ? (int) (dot - bn) : (int) strlen(bn);
		int dl = (int) strlen(dir);
		if (n > 200) n = 200;
		if (dl > 280) dl = 280;
		sprintf(g_savePath, "%.*s/%.*s.sav", dl, dir, n, bn);
	}
	/* <nama>.sig: hasil pemindaian ROM dari pemuatan sebelumnya -> pemuatan berikutnya jauh lebih cepat */
	sprintf(sigPath, "%.*s.sig", (int) strlen(g_savePath) - 4, g_savePath);
	memset(sig, 0, sizeof(sig));
	f = fopen(romPath, "rb");
	if (f) { fseek(f, 0xAC, SEEK_SET); if (fread(&idWord, 1, 4, f) != 4) idWord = 0; fclose(f); }
	f = fopen(sigPath, "rb");
	if (f) { if (fread(sig, 1, sizeof(sig), f) != sizeof(sig)) sig[0] = 0; fclose(f); }
	ngba_rom_lazy = sig[0] == 0x4E475331u && sig[1] == (u32) sz && sig[2] == idWord;
	ngba_rom_sigs = ngba_rom_lazy ? sig[3] : 0;

	ngba_trace("L6 loadROM");
	memset(gamepak_backup, 0xFF, SAVE_MAX);
	memset(&info, 0, sizeof(info));
	info.path = romPath;
	if (load_gamepak(&info, romPath, FEAT_AUTODETECT, FEAT_AUTODETECT, SERIAL_MODE_DISABLED) != 0) {
		setErr("ROM ditolak core (bukan ROM GBA?)");
		ngba_unload();
		return 12;
	}
	if (require_m1_hle_bios) memcpy(bios_rom, open_gba_bios_rom, sizeof(bios_rom));
	if (!ngba_rom_lazy) {
		sig[0] = 0x4E475331u; sig[1] = (u32) sz; sig[2] = idWord; sig[3] = ngba_rom_sigs;
		f = fopen(sigPath, "wb");
		if (f) { fwrite(sig, 1, sizeof(sig), f); fclose(f); }
	}

	ngba_trace("L7 file save");
	f = fopen(g_savePath, "rb");
	if (f) { size_t got = fread(gamepak_backup, 1, SAVE_MAX, f); (void) got; fclose(f); }

	selected_boot_mode = (skipBios || !haveBios) ? boot_game : boot_bios;
	ngba_trace("L9 reset core");
	reset_gba();
	g_saveSum = saveSum(); g_saveTick = 0; g_saveBackedUp = 0;
	g_keys = 0; g_oldPad = 0; g_fc = 0; g_rendered = 1; g_skipCnt = 0;
	g_rHead = g_rCount = 0; g_frac = 0; g_prevL = g_prevR = 0;
	g_loaded = 1;
	ngba_trace("L10 reset selesai");
	return 0;
}

#ifdef HAVE_DYNAREC
void ngba_jit_detach(void);
#endif

void ngba_unload(void) {
	ngba_save_ram();
	g_loaded = 0;
	dynarec_enable = 0;
#ifdef HAVE_DYNAREC
	ngba_jit_detach();
#endif
	memory_term();                        /* bebaskan buffer ROM, tutup file */
	if (g_ring) { free(g_ring); g_ring = 0; }
	if (g_tmp) { free(g_tmp); g_tmp = 0; }
	g_rHead = g_rCount = 0;
}

/* id tombol UI -> bit KEYINPUT GBA */
static const unsigned short KEYMAP[14] = {
	/* B  Y  SEL   START UP    DOWN  LEFT  RIGHT A  X  L      R      L2 R2 */
	0x002, 0, 0x004, 0x008, 0x040, 0x080, 0x020, 0x010, 0x001, 0, 0x200, 0x100, 0, 0
};

void ngba_set_key(int id, int down) {
	if (id < 0 || id >= 14) return;
	if (down) g_keys |= 1u << id; else g_keys &= ~(1u << id);
}

int ngba_pressed(int id) { return (id >= 0 && id < 16) ? (int) ((g_keys >> id) & 1) : 0; }
const unsigned short* ngba_video(void) { return g_video; }
unsigned ngba_frame_count(void) { return g_fc; }
int ngba_frame_rendered(void) { return g_rendered; }
unsigned ngba_idle_loop(void) { return g_loaded ? idle_loop_target_pc : 0; }
double ngba_native_fps(void) { return 16777216.0 / 280896.0; }

void ngba_set_frameskip(int n) {
	g_skip = n < 0 ? 0 : (n > 9 ? 9 : n);
	if (g_skipCnt > g_skip) g_skipCnt = g_skip;
}

static void applyKeys(void) {
	unsigned pad = 0, i, cnt;
	for (i = 0; i < 14; ++i) if ((g_keys >> i) & 1) pad |= KEYMAP[i];
	cnt = read_ioreg(REG_P1CNT);
	if ((pad & ~g_oldPad) && (cnt & 0x4000)) {         /* interupsi tombol */
		unsigned hit = cnt & pad & 0x3FF;
		if ((cnt & 0x8000) ? (hit == (cnt & 0x3FF)) : (hit != 0)) {
			flag_interrupt(IRQ_KEYPAD);
			check_and_raise_interrupts();
		}
	}
	g_oldPad = pad;
	write_ioreg(REG_P1, (~pad) & 0x3FF);
}

static void ringPush(int l, int r) {
	int pos;
	if (g_rCount >= RING_FRAMES) { g_rHead = (g_rHead + 1) % RING_FRAMES; --g_rCount; }
	pos = (g_rHead + g_rCount) % RING_FRAMES;
	g_ring[pos * 2] = (short) l; g_ring[pos * 2 + 1] = (short) r;
	++g_rCount;
}

/* 32768 Hz (core) -> laju keluaran, interpolasi linear */
static void pullSound(void) {
	unsigned step = (unsigned) (((u64) sound_frequency << 16) / (unsigned) g_rate);
	unsigned n, i;
	if (!g_stretch) {   /* jaga isi ring sekitar 80 ms: geser laju paling banyak 1% (tidak terdengar sebagai perubahan nada) */
		int target = g_rate / 12;
		int diff = g_rCount - target;
		if (diff > target) diff = target;
		if (diff < -target) diff = -target;
		step = (unsigned) ((int) step + (int) (step / 100) * diff / target);
	}
	while ((n = sound_read_samples(g_tmp, TMP_FRAMES)) > 0) {
		if (g_audioOn) for (i = 0; i < n; ++i) {
			int l = g_tmp[i * 2], r = g_tmp[i * 2 + 1];
			while (g_frac < 0x10000) {
				int t = (int) (g_frac >> 2);
				ringPush(g_prevL + (((l - g_prevL) * t) >> 14), g_prevR + (((r - g_prevR) * t) >> 14));
				g_frac += step;
			}
			g_frac -= 0x10000;
			g_prevL = l; g_prevR = r;
		}
		if (n < TMP_FRAMES) break;
	}
}

void ngba_skip_once(void) { g_skipOnce = 1; }

void ngba_run_frame(void) {
	if (!g_loaded) return;
	applyKeys();
	rtc_frame_update();
	if (++g_tick & 1) ngba_preload_one();          /* sisa ROM, 32 KB tiap dua frame */
	if (g_skipCnt > 0) { --g_skipCnt; skip_next_frame = 1; }
	else { g_skipCnt = g_skip; skip_next_frame = 0; }
	if (g_skipOnce) { g_skipOnce = 0; if (!g_skip) skip_next_frame = 1; }
	g_rendered = !skip_next_frame;

#ifdef HAVE_DYNAREC
	if (dynarec_enable)
		execute_arm_translate(execute_cycles);
	else
#endif
	{
		clear_gamepak_stickybits();
		execute_arm(execute_cycles);
	}

	if (g_rendered) ++g_fc;
	pullSound();
	if (++g_saveTick >= 180) { g_saveTick = 0; ngba_save_ram(); }   /* cek save tiap ~3 detik */
}

void ngba_set_audio_rate(int rate) {
	g_rate = rate < 8000 ? 8000 : rate;
	g_rHead = g_rCount = 0; g_frac = 0;
}

void ngba_audio_stretch(int on) { g_stretch = on ? 1 : 0; }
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
	void* buf; FILE* f; int ok = 0;
	if (!g_loaded) return 0;
	buf = malloc(GBA_STATE_MEM_SIZE);
	if (!buf) return 0;
	memset(buf, 0, GBA_STATE_MEM_SIZE);
	gba_save_state(buf);
	f = fopen(path, "wb");
	if (f) {
		ok = fwrite(buf, 1, GBA_STATE_MEM_SIZE, f) == GBA_STATE_MEM_SIZE;
		if (fclose(f) != 0) ok = 0;
	}
	free(buf);
	return ok;
}

int ngba_load_state(const char* path) {
	void* buf; FILE* f; int ok = 0;
	if (!g_loaded) return 0;
	f = fopen(path, "rb");
	if (!f) return 0;
	buf = malloc(GBA_STATE_MEM_SIZE);
	if (buf && fread(buf, 1, GBA_STATE_MEM_SIZE, f) == GBA_STATE_MEM_SIZE) ok = gba_load_state(buf) ? 1 : 0;
	if (buf) free(buf);
	fclose(f);
	return ok;
}

/* ---- dynarec gpSP: memori kode disediakan oleh ngba_app.cpp ---- */
#ifdef HAVE_DYNAREC
static void (*g_sync)(void*, void*) = 0;
void ngba_cache_sync(void* a, void* b) { if (g_sync) g_sync(a, b); }
unsigned ngba_jit_size(void) { return ROM_TRANSLATION_CACHE_SIZE + RAM_TRANSLATION_CACHE_SIZE; }
void ngba_jit_attach(void* base, void (*sync)(void*, void*)) {
	if (!g_loaded) return;
	g_sync = sync;
	rom_translation_cache = (u8*) base;
	ram_translation_cache = (u8*) base + ROM_TRANSLATION_CACHE_SIZE;
	init_dynarec_caches();
	init_emitter(gamepak_must_swap());
	dynarec_enable = 1;
}
void ngba_jit_detach(void) {
	dynarec_enable = 0;
	rom_translation_cache = 0;
	ram_translation_cache = 0;
}
#endif
