#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "pcm_queue.h"
#include "voicevox_core.h"

namespace voicevox {

/**
 * The VOICEVOX C API, wrapped so the COM layer never sees a result code.
 *
 * <p>Everything is serialized on one mutex: SAPI objects are registered as ThreadingModel=Both,
 * so Chrome may call Speak from any thread, and the synthesizer is not safe to share.
 *
 * <p>The core is brought up on first use rather than at DllMain — DllMain runs under the loader
 * lock, and loading ONNX Runtime there is a good way to deadlock the host process.
 */
class Core {
public:
    static Core& Instance();

    /**
     * Synthesizes to 24 kHz / 16-bit / mono PCM, handing it to `sink` as it is rendered.
     *
     * <p>The first piece arrives after about 0.3 s of audio has been rendered, or later on a
     * machine too slow to keep ahead of playback (see CanStartPlaying). `sink` runs on another
     * thread while this one waits, with the synthesizer locked. The same input renders to the same
     * number of bytes every time, which is what lets a caller resume a sentence that broke off.
     *
     * <p>All three scales are VOICEVOX's, not SAPI's — the two APIs disagree about where
     * "normal" is, and passing one into the other is what broke the first build.
     *
     * @param speed   speedScale: 1.0 = normal. (SAPI rate is 0 = normal.)
     * @param pitch   pitchScale: 0.0 = normal, usable range about ±0.15. (SAPI pitch is
     *                -10..10 with 0 = normal.)
     * @param volume  volumeScale: 1.0 = normal, 0 = silent. (SAPI volume is 0..100.)
     * @param error   why it failed, when it returns false; may be null
     * @return false on failure, which may come after some audio, and when `sink` asked to stop
     */
    bool Synthesize(int styleId, const std::string& utf8Text, float speed, float pitch,
                    float volume, const PcmSink& sink, std::string* error = nullptr);

    /** A copy, taken under the lock: another thread may be failing at the same moment. */
    std::string LastError() const;

    /**
     * Runtime files: %ProgramData%\VoicevoxSapi. Holds voicevox_core.dll,
     * voicevox_onnxruntime.dll, dict\ and models\.
     *
     * <p>Debug builds also honour %VOICEVOX_SAPI_HOME%. Release builds do not: this DLL runs
     * inside every process that speaks, including elevated ones, and an environment variable is
     * something a less privileged process can set for them (HKCU\Environment). Letting it pick the
     * directory a DLL is loaded from would turn the voice into a way to run code elsewhere.
     */
    static std::wstring HomeDir();

    /** Where the engine writes its log: a subdirectory standard users may write to. */
    static std::wstring LogDir();

private:
    Core() = default;

    /**
     * The body of Synthesize, run on the worker thread it creates.
     *
     * <p>Split out only so the work can move to a thread with a bigger stack; it locks the same
     * mutex and reports through the same arguments either way.
     */
    bool SynthesizeInline(int styleId, const std::string& utf8Text, float speed, float pitch,
                          float volume, const PcmSink& sink, std::string* error);

    /** How RenderSegments ended. `Unsupported` means nothing was rendered and nothing is wrong. */
    enum class Rendered { Ok, Failed, Unsupported };

    /** Renders an audio query segment by segment. */
    Rendered RenderSegments(int styleId, const std::string& queryJson, const PcmSink& sink);

    /** Records that the sink refused more audio. */
    Rendered Stopped();

    /** Renders an audio query in one piece, for model packs that cannot be streamed. */
    bool RenderWhole(int styleId, const std::string& queryJson, const PcmSink& sink);

    /** Entry point of that thread. Declared with the plain ABI so this header needs no windows.h. */
    static unsigned long __stdcall WorkerMain(void* param);

    bool EnsureReady();
    bool EnsureModel(int styleId);
    void EvictPacks(const std::wstring& keep);
    bool Fail(const char* what, int resultCode);

    /** One loaded model pack, with the id the core needs to unload it again. */
    struct LoadedPack {
        uint8_t id[16] = {};
        uint64_t lastUsed = 0;
    };

    mutable std::mutex mutex_;
    bool coreLoaded_ = false;
    bool ready_ = false;
    uint64_t lastAttempt_ = 0;
    bool attempted_ = false;
    const VoicevoxOnnxruntime* onnxruntime_ = nullptr;
    OpenJtalkRc* openJtalk_ = nullptr;
    VoicevoxSynthesizer* synthesizer_ = nullptr;
    std::map<std::wstring, LoadedPack> packs_;
    uint64_t clock_ = 0;
    std::string lastError_;
};

}  // namespace voicevox
