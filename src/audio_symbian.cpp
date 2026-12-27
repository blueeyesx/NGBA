#ifdef __SYMBIAN32__
// Keluaran audio Symbian (S60 3rd Edition FP1/FP2) lewat CMdaAudioOutputStream: PCM 16-bit stereo.
// Dua buffer bergantian (~25 ms). Setiap buffer selesai -> diisi ulang dari ring core lewat Core::pullAudio.
// Bila data belum cukup satu blok penuh, yang dikirim adalah keheningan (bukan blok setengah terisi).
#include "audio.h"
#include "emu.h"
#include "ngba_glue.h"
#include <e32base.h>
#include <mda/common/audio.h>
#include <mdaaudiooutputstream.h>
#include <mdaaudiosampleplayer.h>

class CNgbaAudio : public CBase, public MMdaAudioOutputStreamCallback {
public:
    static CNgbaAudio* NewL(TInt aRate) {
        CNgbaAudio* s = new (ELeave) CNgbaAudio();
        CleanupStack::PushL(s);
        s->ConstructL(aRate);
        CleanupStack::Pop(s);
        return s;
    }
    ~CNgbaAudio() {
        iStopped = ETrue;
        if (iStream) { iStream->Stop(); delete iStream; }
        delete iBuf[0]; delete iBuf[1];
    }
    void MaoscOpenComplete(TInt aError) {
        if (aError != KErrNone || iStopped) return;
        if (!Negotiate()) return;
        iStream->SetVolume(iStream->MaxVolume());
        iStream->SetPriority(EPriorityNormal, EMdaPriorityPreferenceTime);
        Fill(0); Fill(1);
    }
    void MaoscBufferCopied(TInt aError, const TDesC8& aBuffer) {
        if (iStopped || aError != KErrNone) return;        // KErrAbort saat Stop()
        TInt idx = (aBuffer.Ptr() == iBuf[0]->Ptr()) ? 0 : 1;
        Fill(idx);
    }
    void MaoscPlayComplete(TInt aError) {
        // Emulator terlambat mengisi buffer -> stream berhenti; isi ulang agar suara lanjut.
        if (!iStopped && aError == KErrUnderflow) { Fill(0); Fill(1); }
    }
private:
    CNgbaAudio() : iStream(0), iStopped(EFalse) { iBuf[0] = iBuf[1] = 0; }
    void ConstructL(TInt aRate) {
        iRate = aRate;
        iBuf[0] = HBufC8::NewL(48000 / 25 * 4);              // cukup untuk laju tertinggi
        iBuf[1] = HBufC8::NewL(48000 / 25 * 4);
        iStream = CMdaAudioOutputStream::NewL(*this);
        TMdaAudioDataSettings settings;
        iStream->Open(&settings);
    }
    static TInt RateConst(TInt hz) {
        switch (hz) {
        case 8000:  return TMdaAudioDataSettings::ESampleRate8000Hz;
        case 11025: return TMdaAudioDataSettings::ESampleRate11025Hz;
        case 16000: return TMdaAudioDataSettings::ESampleRate16000Hz;
        case 22050: return TMdaAudioDataSettings::ESampleRate22050Hz;
        case 44100: return TMdaAudioDataSettings::ESampleRate44100Hz;
        case 48000: return TMdaAudioDataSettings::ESampleRate48000Hz;
        default:    return TMdaAudioDataSettings::ESampleRate32000Hz;
        }
    }
    // Tidak semua ponsel menerima 32 kHz stereo: coba format lain sampai ada yang diterima.
    TBool Negotiate() {
        const TInt rates[5] = { iRate, 44100, 22050, 16000, 8000 };
        for (TInt ch = 2; ch >= 1; --ch) {
            for (TInt i = 0; i < 5; ++i) {
                TRAPD(err, iStream->SetAudioPropertiesL(RateConst(rates[i]),
                    ch == 2 ? TMdaAudioDataSettings::EChannelsStereo : TMdaAudioDataSettings::EChannelsMono));
                if (err != KErrNone) continue;
                iChannels = ch;
                iChunk = rates[i] / 25;                      // ~40 ms, tahan jeda saat menggambar
                if (rates[i] != iRate) { iRate = rates[i]; ngba_set_audio_rate(iRate); }
                return ETrue;
            }
        }
        return EFalse;
    }
    void Fill(TInt aIdx) {
        TPtr8 p = iBuf[aIdx]->Des();
        p.SetLength(iChunk * 4);
        short* s = (short*)p.Ptr();
        Emu::Get().PullAudio(s, iChunk);
        if (iChannels == 1) {                                // gabungkan stereo -> mono di tempat
            for (TInt i = 0; i < iChunk; ++i) s[i] = (short)((s[i * 2] + s[i * 2 + 1]) / 2);
            p.SetLength(iChunk * 2);
        }
        TRAPD(err, iStream->WriteL(*iBuf[aIdx]));
        (void)err;
    }
    CMdaAudioOutputStream* iStream;
    HBufC8* iBuf[2];
    TInt iRate, iChunk, iChannels;
    TBool iStopped;
};

static CNgbaAudio* gAudio = 0;

void ngbaAudioStart(int rate) {
    ngbaAudioStop();
    TRAPD(err, gAudio = CNgbaAudio::NewL(rate));
    if (err != KErrNone) gAudio = 0;
}

void ngbaAudioStop() {
    delete gAudio;
    gAudio = 0;
}
#endif
