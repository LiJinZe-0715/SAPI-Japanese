#pragma once

#include <cstdint>
#include <string>

#include "pcm_queue.h"

namespace voicevox {
namespace remote {

/**
 * What a call to the resident engine means for the caller.
 *
 * <p>The difference between `Failed` and `Unavailable` is worth a whole type: on `Failed` the
 * server already tried and reported why, so synthesizing again locally would spend 13 seconds
 * to fail the same way. On `Unavailable` nobody tried for us, and the local path is exactly what
 * this engine did before the server existed.
 *
 * <p>Both can come after some audio has already gone to the sink. After `Unavailable` the caller
 * continues the sentence locally by skipping that many bytes: Core renders the same input to the
 * same length, wherever it runs.
 */
enum class Result {
    Ok,
    Failed,       /**< The server answered, and refused. Its reason is in `error`. */
    Unavailable,  /**< No server, a wedged one, or a protocol we do not speak. */
    Cancelled,    /**< `sink` asked to stop. */
};

/**
 * Synthesizes through VoicevoxSapiServer.exe, which already has the model loaded, and hands the
 * audio to `sink` as it arrives.
 *
 * <p>Never throws and never blocks for longer than its timeouts; a false answer is a hint to use
 * the local path, not an error to report. Starts the server in the background when it is missing,
 * at most once every 30 seconds.
 */
Result Synthesize(int styleId, const std::string& utf8Text, float speed, float pitch, float volume,
                  const PcmSink& sink, std::string* error);

/**
 * Records the style that just spoke, so the server can preload it at the next login.
 *
 * <p>Per user (HKCU), not per machine: the engine runs inside processes owned by the person
 * listening, and a shared value would have two users fighting over which voice to warm up.
 */
void RememberStyle(int styleId);

}  // namespace remote
}  // namespace voicevox
