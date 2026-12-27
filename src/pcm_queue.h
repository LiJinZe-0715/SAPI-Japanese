#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace voicevox {

/**
 * Receives one sentence's audio piece by piece: 24 kHz / 16-bit / mono PCM, in order, whole
 * samples only.
 *
 * <p>Returning false asks the producer to stop; it is not called again after that. It is called on
 * the producer's thread, possibly under the synthesizer's lock, so it must not block on playback.
 */
using PcmSink = std::function<bool(const uint8_t* data, size_t size)>;

/**
 * Hands audio from the thread that produces a sentence to the thread that plays it.
 *
 * <p>Unbounded on purpose. Playing takes as long as the sentence lasts, and a producer that waited
 * for it would hold the resident engine's only pipe instance (or Core's lock) for all that time,
 * sending every other speaker on the machine down the 13 second local path. One sentence is at
 * most a few MB.
 */
class PcmQueue {
public:
    enum class Status {
        Data,     /**< `out` holds everything that was waiting. */
        Timeout,  /**< Nothing yet. */
        End,      /**< Finished and drained; ok() and error() are final. */
    };

    /** Producer: false once the consumer has cancelled. */
    bool Push(const uint8_t* data, size_t size);

    /** Producer: no more audio. Must be called exactly once, whatever happened. */
    void Finish(bool ok, std::string error);

    /** Consumer: waits up to `timeoutMs` for audio or the end. */
    Status Pop(std::vector<uint8_t>* out, unsigned timeoutMs);

    /** Consumer: nobody will play the rest. */
    void Cancel();

    bool cancelled() const;
    bool ok() const;
    std::string error() const;

private:
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<uint8_t> pending_;
    bool finished_ = false;
    bool cancelled_ = false;
    bool ok_ = false;
    std::string error_;
};

}  // namespace voicevox
