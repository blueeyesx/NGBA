#ifndef NGBA_EMU_H
#define NGBA_EMU_H
// Pembungkus core gpSP tanpa Qt (setara kelas Core versi Qt).
enum { PAD_B = 0, PAD_Y, PAD_SELECT, PAD_START, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_A, PAD_X, PAD_L, PAD_R };

class Emu {
public:
    static Emu& Get();
    bool Load(const char* rom, const char* biosDir, const char* saveDir);
    void Unload();
    bool Running() const { return m_running; }
    const char* Error() const { return m_err; }
    void RunFrame();
    const unsigned short* Frame() const;             // RGB565 240x160
    unsigned FrameCount() const;
    double Fps() const;
    void SetButton(int id, bool down);
    bool Pressed(int id) const;
    void SetSpeed(int percent);   int Speed() const { return m_speed; }
    void SetSkipBios(bool on) { m_skipBios = on; }
    void SetDynarec(bool on) { m_dynarec = on; }
    void SetAudioRate(int hz);
    void SetAudioOn(bool on);
    void SetWsola(bool on);
    void SetDiag(bool on) { m_diag = on; }   // catatan berkala ke ngba.log
    void SkipRender();           // frame berikutnya diemulasi tanpa digambar
    void SetVolume(int percent);
    void SetFrameskip(bool autoOn, int level, int fpsLock);
    void HintLate(bool late) { m_late = late; }
    bool LockCore() const;
    void StatePath(int slot, char* out, int cap) const;
    bool SaveState(int slot);
    bool LoadState(int slot);
    int  PullAudio(short* out, int frames);
    void ApplyVolume(short* out, int frames);
private:
    Emu();
    void ApplySkip();
    bool m_running; char m_err[160]; char m_rom[300]; char m_saveDir[300];
    int m_speed, m_rate, m_volume, m_level, m_lock, m_curSkip, m_boost, m_score; bool m_auto, m_late, m_wsola, m_audioOn, m_skipBios, m_dynarec, m_diag;
};
#endif
