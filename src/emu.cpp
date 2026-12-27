#include "emu.h"
#include "wsola.h"
#include "audio.h"
#include "ngba_glue.h"
#include <string.h>
#include <stdio.h>

Emu& Emu::Get() { static Emu* e = 0; if (!e) e = new Emu; return *e; }   // pointer statis: tanpa guard objek statis (aman di Symbian)
Emu::Emu() : m_running(false), m_speed(100), m_rate(32000), m_volume(100), m_level(0), m_lock(0), m_curSkip(0), m_boost(0), m_score(0),
    m_auto(true), m_late(false), m_wsola(false), m_audioOn(true), m_skipBios(true), m_dynarec(false), m_diag(false) { m_err[0] = 0; m_rom[0] = 0; m_saveDir[0] = 0; }

static void copyStr(char* d, const char* s, int cap) { strncpy(d, s, cap - 1); d[cap - 1] = 0; }

bool Emu::Load(const char* rom, const char* biosDir, const char* saveDir) {
    Unload();
    m_err[0] = 0;
    copyStr(m_rom, rom, sizeof(m_rom)); copyStr(m_saveDir, saveDir, sizeof(m_saveDir));
    char bios[320]; copyStr(bios, biosDir, sizeof(bios)); strncat(bios, "/gba_bios.bin", sizeof(bios) - strlen(bios) - 1);
    FILE* f = fopen(bios, "rb"); bool haveBios = f != 0; if (f) fclose(f);
    int rc = ngba_load(rom, haveBios ? bios : 0, saveDir, m_skipBios ? 1 : 0, m_rate);
    if (rc != 0) { copyStr(m_err, ngba_error(), sizeof(m_err)); return false; }
    m_running = true; m_late = false; m_curSkip = 0; m_boost = 0; m_score = 0;
    ngba_audio_enable(m_audioOn ? 1 : 0);
    wsola_reset();
    ApplySkip();
    ngba_jit_stop();
    if (m_dynarec) ngba_trace(ngba_jit_start() ? "Dynarec: AKTIF (tahap 3)" : "Dynarec: tidak bisa diaktifkan");
    ngba_trace("L11 mulai audio");
    if (m_audioOn) ngbaAudioStart(m_rate);
    ngba_trace("L12 audio dipanggil");
    return true;
}

void Emu::Unload() { if (!m_running) return; m_running = false; ngbaAudioStop(); ngba_unload(); }
double Emu::Fps() const { return ngba_native_fps() * m_speed / 100.0; }
const unsigned short* Emu::Frame() const { return ngba_video(); }
unsigned Emu::FrameCount() const { return ngba_frame_count(); }
void Emu::SetButton(int id, bool down) { ngba_set_key(id, down ? 1 : 0); }
bool Emu::Pressed(int id) const { return ngba_pressed(id) != 0; }
void Emu::SetSpeed(int p) { m_speed = p < 10 ? 10 : (p > 300 ? 300 : p); }
void Emu::SetAudioRate(int hz) {
    if (hz < 8000) hz = 8000; if (hz == m_rate) return; m_rate = hz;
    if (m_running) { ngba_set_audio_rate(m_rate); ngbaAudioStop(); if (m_audioOn) ngbaAudioStart(m_rate); }
}
void Emu::SetWsola(bool on) {
    ngba_audio_stretch(on ? 1 : 0);
    if (on != m_wsola) { m_wsola = on; wsola_reset(); }
}
void Emu::SetAudioOn(bool on) {
    if (on == m_audioOn) return; m_audioOn = on;
    if (!m_running) return;
    ngba_audio_enable(on ? 1 : 0);
    if (on) ngbaAudioStart(m_rate); else ngbaAudioStop();
}
void Emu::SetVolume(int v) { m_volume = v < 0 ? 0 : (v > 400 ? 400 : v); }
void Emu::SetFrameskip(bool a, int level, int lock) { m_auto = a; m_level = level; m_lock = lock; ApplySkip(); }
bool Emu::LockCore() const { return m_lock > 0 && (60 % m_lock) == 0; }
static int levelToSkip(int l) { return l == 1 ? 1 : l == 2 ? 2 : l == 3 ? 3 : l == 4 ? 1 : 0; }
void Emu::ApplySkip() {
    int n = 0;
    if (LockCore()) n = 60 / m_lock - 1;
    else if (m_lock > 0) n = 0;
    else if (m_auto) n = m_boost;
    else n = levelToSkip(m_level);
    m_curSkip = n; ngba_set_frameskip(n);
}
void Emu::SkipRender() { ngba_skip_once(); }
void Emu::RunFrame() {
    if (!m_running) return;
    if (m_lock == 0 && m_auto) {
        // Otomatis bertahap: naik bila terus terlambat, turun pelan bila sudah terkejar.
        int cap = levelToSkip(m_level);                  // tidak melebihi pilihan pengguna
        m_score += m_late ? 2 : -1;
        if (m_score >= 8) { ++m_boost; m_score = 0; }
        else if (m_score <= -60) { --m_boost; m_score = 0; }
        if (m_boost > cap) m_boost = cap;
        if (m_boost < 0) m_boost = 0;
        if (m_boost != m_curSkip) { m_curSkip = m_boost; ngba_set_frameskip(m_boost); }
    } else if (m_lock == 0 && m_level == 4) {
        int want = (FrameCount() & 1) ? 2 : 1;
        if (want != m_curSkip) { m_curSkip = want; ngba_set_frameskip(want); }
    }
    ngba_run_frame();
}
void Emu::StatePath(int slot, char* out, int cap) const {
    const char* bn = m_rom; for (const char* p = m_rom; *p; ++p) if (*p == '/' || *p == '\\') bn = p + 1;
    int n = (int)strlen(bn); const char* dot = strrchr(bn, '.'); if (dot) n = (int)(dot - bn);
    if (n > 255) n = 255;
    char name[256]; strncpy(name, bn, n); name[n] = 0;
    copyStr(out, m_saveDir, cap);
    if ((int)strlen(out) < cap - 1) strncat(out, "/", cap - strlen(out) - 1);
    if ((int)strlen(out) < cap - 1) strncat(out, name, cap - strlen(out) - 1);
    char suffix[16]; sprintf(suffix, ".gs%d", slot);
    if ((int)strlen(out) < cap - 1) strncat(out, suffix, cap - strlen(out) - 1);
}
bool Emu::SaveState(int slot) { char p[360]; StatePath(slot, p, sizeof(p)); return m_running && ngba_save_state(p); }
bool Emu::LoadState(int slot) {
    char p[360]; StatePath(slot, p, sizeof(p));
    FILE* f = fopen(p, "rb"); if (!f) return false; fclose(f);
    return m_running && ngba_load_state(p) != 0;
}
void Emu::ApplyVolume(short* out, int frames) {
    if (m_volume == 100) return;
    const int v = m_volume * 256 / 100;
    for (int i = 0; i < frames * 2; ++i) { int s = (out[i] * v) >> 8; out[i] = (short)(s > 32767 ? 32767 : (s < -32768 ? -32768 : s)); }
}
int Emu::PullAudio(short* out, int frames) {
    static bool primed = false;                          // sudah punya cadangan cukup?
    static short lastL = 0, lastR = 0;                   // sampel terakhir yang dikirim
    int got = 0;
    if (m_running && m_audioOn && m_wsola) {
        got = wsola_process(out, frames, m_rate);
        {   static int fed = 0; fed += frames;            // catat tiap +-5 detik
            if (fed >= m_rate * 5) { char m[128]; fed = 0; wsola_stats(m, m_rate); if (m_diag) ngba_trace(m); }   // menulis file di callback audio = tersendat
        }
        ApplyVolume(out, got);
        if (got > 0) { lastL = out[got * 2 - 2]; lastR = out[got * 2 - 1]; }
    } else if (m_running && m_audioOn) {
        int avail = ngba_audio_avail();
        if (avail > frames * 6) {                        // latensi terlalu besar: buang yang lama
            short skip[512]; int drop = avail - frames * 3;
            while (drop > 0) { int n = drop > 256 ? 256 : drop; ngba_audio_read(skip, n); drop -= n; }
            avail = ngba_audio_avail();
        }
        if (!primed && avail >= frames * 2) primed = true;
        if (primed) {
            got = avail < frames ? avail : frames;
            if (got > 0) ngba_audio_read(out, got);
            ApplyVolume(out, got);
            if (got > 0) { lastL = out[got * 2 - 2]; lastR = out[got * 2 - 1]; }
            if (got < frames) primed = false;            // habis: kumpulkan cadangan lagi
        }
    }
    for (int i = got; i < frames; ++i) {                 // redam pelan ke nol supaya tidak "klik"
        lastL = (short)(lastL * 15 / 16); lastR = (short)(lastR * 15 / 16);
        out[i * 2] = lastL; out[i * 2 + 1] = lastR;
    }
    return got;
}
