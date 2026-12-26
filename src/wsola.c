#include "wsola.h"
#include "ngba_glue.h"
#include <string.h>

#define HOP     512            /* keluaran per langkah (~16 ms pada 32 kHz) */
#define OVL     256            /* panjang crossfade */
#define SEEK    384            /* rentang pencarian potongan yang paling nyambung */
#define NEED    (SEEK + HOP + OVL)
#define INCAP   8192

static short s_in[INCAP * 2];
static int s_n = 0;                    /* frame tersimpan */
static short s_tail[OVL * 2];          /* lanjutan alami dari potongan sebelumnya */
static short s_out[HOP * 2];
static int s_outPos = HOP;
static int s_ratio = 256;              /* kecepatan baca masukan, 8.8 */
static int s_primed = 0;
static int s_k = 0;                    /* posisi (di masukan) lanjutan alami dari potongan terakhir */
/* diagnosa: dicatat ke ngba.log */
static int d_steps = 0, d_splice = 0, d_empty = 0, d_ratio = 0;
#include <stdio.h>

void wsola_reset(void) {
	s_n = 0; s_outPos = HOP; s_ratio = 256; s_primed = 0; s_k = 0;
	memset(s_tail, 0, sizeof(s_tail));
}

static void refill(void) {
	int avail = ngba_audio_avail();
	while (avail > 0) {
		int room = INCAP - s_n, n = avail < room ? avail : room;
		if (n <= 0) {                                  /* penuh: buang yang paling lama */
			memmove(s_in, s_in + HOP * 2, (size_t) (s_n - HOP) * 4);
			s_n -= HOP;
			continue;
		}
		ngba_audio_read(s_in + s_n * 2, n);
		s_n += n; avail -= n;
	}
}

/* geseran dengan korelasi ternormalisasi terbaik terhadap s_tail (mono, 1 dari 4 sampel) */
static int bestOffset(void) {
	int k, i, best = 0;
	float bestScore = -1e30f;
	for (k = 0; k < SEEK; k += 4) {
		const short* p = s_in + k * 2;
		int corr = 0, energy = 1;
		for (i = 0; i < OVL; i += 4) {
			int a = (p[i * 2] + p[i * 2 + 1]) >> 6;
			int b = (s_tail[i * 2] + s_tail[i * 2 + 1]) >> 6;
			corr += (a * b) >> 4;
			energy += (a * a) >> 4;
		}
		{
			float c = (float) corr;
			float score = (c < 0 ? -c * c : c * c) / (float) energy;
			if (score > bestScore) { bestScore = score; best = k; }
		}
	}
	return best;
}

static int step(int rate) {
	int target = rate / 8;                  /* cadangan ~125 ms saat kecepatan penuh */
	int want, k, i, adv;
	const short* p;
	if (!s_primed) {
		if (s_n < target) return 0;
		s_primed = 1;
		s_k = 0;
		memcpy(s_tail, s_in, sizeof(s_tail));
	}
	if (s_n < NEED) { s_primed = 0; ++d_empty; return 0; }

	/* cadangan menipis = baca lebih lambat (suara diregangkan); menumpuk = lebih cepat */
	want = s_n * 256 / target;
	if (want > 205 && want < 320) want = 256;     /* naik-turun biasa: biarkan apa adanya */
	if (want < 96) want = 96;               /* diregangkan sampai di bawah 50% (30 FPS) */
	if (want > 336) want = 336;
	s_ratio += (want - s_ratio) / 4;
	if (want == 256 && s_ratio > 248 && s_ratio < 264) s_ratio = 256;

	/* Selama lanjutan alami masih dalam jangkauan, pakai itu: suaranya sama persis dengan asli.
	 * Sambungan baru hanya dicari bila posisinya sudah keluar jangkauan. */
	if (s_k >= 0 && s_k < SEEK) k = s_k;
	else { k = bestOffset(); ++d_splice; }
	++d_steps; d_ratio += s_ratio;
	p = s_in + k * 2;
	for (i = 0; i < OVL * 2; ++i) {
		int w = i >> 1;                     /* 0..255 */
		s_out[i] = (short) ((s_tail[i] * (OVL - w) + p[i] * w) >> 8);
	}
	memcpy(s_out + OVL * 2, p + OVL * 2, (HOP - OVL) * 4);
	memcpy(s_tail, p + HOP * 2, sizeof(s_tail));

	adv = (HOP * s_ratio) >> 8;
	if (adv > s_n) adv = s_n;
	memmove(s_in, s_in + adv * 2, (size_t) (s_n - adv) * 4);
	s_n -= adv;
	s_k = k + HOP - adv;
	s_outPos = 0;
	return 1;
}

void wsola_stats(char* out, int rate) {
	sprintf(out, "WSOLA %d Hz: kecepatan %d%%, sambungan %d/%d, kosong %d, isi %d", rate,
	        d_steps ? d_ratio * 100 / (d_steps * 256) : 0, d_splice, d_steps, d_empty, s_n);
	d_steps = d_splice = d_empty = d_ratio = 0;
}

int wsola_process(short* out, int frames, int rate) {
	int done = 0;
	refill();
	while (done < frames) {
		int n;
		if (s_outPos >= HOP && !step(rate)) break;
		n = HOP - s_outPos;
		if (n > frames - done) n = frames - done;
		memcpy(out + done * 2, s_out + s_outPos * 2, (size_t) n * 4);
		s_outPos += n; done += n;
	}
	if (done < frames) memset(out + done * 2, 0, (size_t) (frames - done) * 4);
	return done;
}
