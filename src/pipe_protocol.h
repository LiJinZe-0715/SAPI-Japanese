#pragma once

// Wire format between the SAPI engine DLL and the resident engine process.
//
// <p>The DLL is loaded into whatever process asks for a voice — Chrome's browser process, a
// console tool, Narrator. Building the synthesizer there costs about 13 seconds on a cold
// machine (voicevox_synthesizer_load_voice_model creates an ONNX Runtime session), and every new
// host process pays it again: a browser restart, a new TTS process, a second application. The
// server pays it once per login instead; the DLL then asks it over this pipe.
//
// <p>One connection per sentence: a request, then a run of frames. Audio frames go out as they are
// rendered, so a long sentence starts playing after its first 0.3 seconds instead of its last; a
// Done or Error frame ends the run. A connection that closes without either means the server died
// mid-sentence, and the client renders the rest locally from where the audio broke off.

#include <cstdint>

namespace voicevox {
namespace remote {

// Both endpoints are local to the machine. A named pipe rather than a socket: no firewall prompt,
// no port to pick. The name itself lives in pipe_io.h (PipeName), because it carries the session
// id — one engine per desktop — and that is an IO-layer detail.

// Both of these are checked on both sides. A DLL from one build talking to a server from another
// is the normal state right after an upgrade — a running browser keeps the old DLL mapped until
// it exits — and a struct that gained a field would otherwise be read as garbage.
constexpr char kMagic[4] = {'V', 'S', 'A', 'P'};
//
// Version 1 answered with one header and the whole sentence's PCM.
constexpr uint32_t kVersion = 2;

enum Op : uint32_t {
    kOpSynth = 1,
};

/** Followed on the wire by `textBytes` of UTF-8, no terminator. */
struct Request {
    char magic[4];
    uint32_t version;
    uint32_t op;
    int32_t styleId;
    float speed;
    float pitch;
    float volume;
    uint32_t textBytes;
};

enum FrameKind : uint32_t {
    kFrameAudio = 1,  /**< 24 kHz / 16-bit / mono PCM, whole samples, exactly what Core produces. */
    kFrameDone = 2,   /**< The sentence is complete. No payload. */
    kFrameError = 3,  /**< Synthesis failed, possibly after some audio. Payload: UTF-8 message. */
};

/**
 * Followed on the wire by `bytes` of payload.
 *
 * <p>The message of an Error frame repeats what the server has already written to its log, because
 * the caller's log and the server's log are the same file and a support question should not need
 * both sides of the pipe to answer.
 */
struct Frame {
    char magic[4];
    uint32_t version;
    uint32_t kind;
    uint32_t bytes;
};

static_assert(sizeof(Request) == 32, "written to the pipe as-is");
static_assert(sizeof(Frame) == 16, "written to the pipe as-is");

// Upper bounds so that a malformed (or hostile) frame cannot make either side allocate a gigabyte.
// A sentence is never 64 KB: SAPI hands us a paragraph at most, and the engine splits it further.
constexpr uint32_t kMaxTextBytes = 64 * 1024;
constexpr uint32_t kMaxPcmBytes = 64 * 1024 * 1024;  // per sentence, over all its frames
constexpr uint32_t kMaxAudioFrameBytes = 256 * 1024;
constexpr uint32_t kMaxErrorBytes = 4 * 1024;

}  // namespace remote
}  // namespace voicevox
