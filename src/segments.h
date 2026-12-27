#pragma once

#include <cstddef>

// How a sentence is cut up for streaming synthesis, and when enough of it exists to start playing.
// Plain arithmetic, kept apart from core.cpp so the unit tests can exercise it.

namespace voicevox {

/** One frame of the core's intermediate form is 256 samples: 24000 Hz / 93.75 frames per second. */
constexpr size_t kSamplesPerFrame = 256;
constexpr size_t kBytesPerFrame = kSamplesPerFrame * 2;  // 16-bit mono

/** How long `frames` play for. */
double FramesToMs(size_t frames);

/**
 * How many frames to render next.
 *
 * <p>28, 56, then 112 at a time (0.3 s, 0.6 s, 1.2 s). Every segment is rendered with a margin on
 * both sides that is thrown away, so small ones are expensive: a 9.5 s sentence takes 2.0 s in one
 * piece, 2.3 s in 112s and 3.5 s in 28s. Only the first one has to be small, because it is the one
 * somebody is waiting for. A tail too short to be worth its margins joins the segment before it.
 *
 * @param index     0 for the first segment of the sentence
 * @param remaining frames not rendered yet; the result never exceeds it
 */
size_t NextSegmentFrames(size_t index, size_t remaining);

/**
 * True when playback can start without running dry before the sentence is complete.
 *
 * <p>Starting on the first segment is only right on a machine that renders faster than it plays.
 * On a slower one the listener would hear a word, a gap, a word — worse than the wait streaming is
 * meant to remove. So the audio is held back until it covers the next segment's render time, and,
 * when rendering barely keeps up or does not, the whole shortfall of what is left plus a margin.
 *
 * @param held      frames rendered and not handed over yet
 * @param next      frames in the segment rendered next (0 when there is none)
 * @param remaining frames not rendered yet, `next` included
 * @param rate      render time / play time so far; below 1 is faster than real time
 */
bool CanStartPlaying(size_t held, size_t next, size_t remaining, double rate);

}  // namespace voicevox
