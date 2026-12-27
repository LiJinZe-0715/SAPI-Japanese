#include "segments.h"

#include <algorithm>

namespace voicevox {
namespace {

constexpr size_t kFirstSegment = 28;
constexpr size_t kLargestSegment = 112;

// A machine that cannot keep up is usually one that is busy, and its speed varies. Assuming the
// rest takes a quarter longer than measured keeps a slowdown after the start from being audible.
constexpr double kSlowdownMargin = 1.25;

}  // namespace

double FramesToMs(size_t frames) {
    return (double)(frames * kSamplesPerFrame) / 24.0;
}

size_t NextSegmentFrames(size_t index, size_t remaining) {
    const size_t want = index == 0 ? kFirstSegment
                      : index == 1 ? kFirstSegment * 2
                                   : kLargestSegment;
    if (remaining < want + kFirstSegment) return remaining;
    return want;
}

bool CanStartPlaying(size_t held, size_t next, size_t remaining, double rate) {
    if (remaining == 0) return true;
    const double nextRender = (double)next * rate;
    const double shortfall = (double)remaining * (rate * kSlowdownMargin - 1.0);
    return (double)held >= std::max(nextRender, shortfall);
}

}  // namespace voicevox
