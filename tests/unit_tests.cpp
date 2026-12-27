// Unit tests for the helpers that need neither voicevox_core nor the registry.
// Run by build.bat after every build; exit code is the number of failed checks.

#include <windows.h>

#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "audio_util.h"
#include "catalog.h"
#include "pcm_queue.h"
#include "pipe_io.h"
#include "segments.h"
#include "selection.h"
#include "sentences.h"
#include "text.h"

namespace {

int g_failed = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        ++g_failed;
        std::printf("FAIL: %s\n", what);
    }
}

}  // namespace

int main() {
    using namespace voicevox;

    // Sentences: punctuation-only tails fold into the previous sentence, offsets point back.
    {
        const std::vector<Sentence> s = SplitSentences(L"やった！！ 次へ。");
        Check(s.size() == 2, "split count");
        Check(s.size() == 2 && s[0].text == L"やった！！", "punctuation folded");
        Check(s.size() == 2 && s[1].offset == 6, "offset of second sentence");
    }
    {
        std::wstring longText(70, L'あ');
        longText[59] = 0xD842;  // high surrogate exactly at the hard cut
        longText[60] = 0xDFB7;
        const std::vector<Sentence> s = SplitSentences(longText);
        Check(s.size() == 2 && s[0].text.back() != 0xD842, "no cut inside a surrogate pair");
    }

    // AudioQuery patching.
    {
        std::string json = "{\"speedScale\":1.0,\"pitchScale\":0.0,\"outputSamplingRate\":44100}";
        Check(PatchNumber(&json, "speedScale", 1.5f), "patch speed");
        Check(PatchInt(&json, "outputSamplingRate", 24000), "patch rate");
        Check(json.find("\"speedScale\":1.500") != std::string::npos, "speed written");
        Check(json.find("24000") != std::string::npos, "rate written");
        Check(!PatchNumber(&json, "missing", 1.0f), "missing key reported");
    }

    // Scale conversions.
    Check(SpeedFromSapiRate(0) == 1.0f, "rate 0 is normal");
    Check(SpeedFromSapiRate(3) > 1.95f && SpeedFromSapiRate(3) <= 2.0f, "Chrome rate 2 -> 2x");
    Check(PitchFromSapi(0) == 0.0f && PitchFromSapi(10) > 0.149f, "pitch mapping");
    Check(VolumeFromSapi(50, 100) == 0.5f, "volume mapping");

    // WAV.
    {
        const unsigned char wav[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E',
                                     'd', 'a', 't', 'a', 2, 0, 0, 0, 7, 8};
        std::vector<uint8_t> pcm;
        Check(StripWav(wav, sizeof(wav), &pcm) && pcm.size() == 2, "strip wav");
    }

    // The rate is what lets core.cpp verify the 24 kHz it promised SAPI.
    {
        const unsigned char wav[] = {
            'R', 'I', 'F', 'F', 36, 0, 0, 0, 'W', 'A', 'V', 'E',
            'f', 'm', 't', ' ', 16, 0, 0, 0,
            1, 0, 1, 0, 0xC0, 0x5D, 0, 0,      // PCM, mono, 24000 Hz
            0x80, 0xBB, 0, 0, 2, 0, 16, 0,     // 48000 B/s, block align 2, 16 bit
            'd', 'a', 't', 'a', 2, 0, 0, 0, 7, 8};
        std::vector<uint8_t> pcm;
        unsigned rate = 0;
        Check(StripWav(wav, sizeof(wav), &pcm, &rate) && pcm.size() == 2 && rate == 24000,
              "wav sample rate");

        // No fmt chunk: unknown is reported as 0, which is not 24 kHz and so fails the check.
        const unsigned char bare[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E',
                                      'd', 'a', 't', 'a', 2, 0, 0, 0, 7, 8};
        rate = 12345;
        Check(StripWav(bare, sizeof(bare), &pcm, &rate) && rate == 0, "wav without fmt");
    }

    // voices.txt: UTF-16 with BOM decodes, comments-only means everything.
    {
        const std::string utf16("\xFF\xFE" "1\0" "0\0", 6);
        Check(DecodeText(utf16) == L"10", "utf-16 decode");
        Check(ParseSelection(L"# only a comment\r\n").everything, "comments mean everything");
        const Selection s = ParseSelection(L"﻿10006 = 10004\n");
        Check(!s.everything && s.lines.size() == 1 && s.lines[0].display == L"10004", "override");
    }

    // Segments: they cover the sentence exactly, start small and leave no sliver at the end.
    for (size_t total = 1; total < 1200; ++total) {
        size_t at = 0;
        size_t index = 0;
        bool sane = true;
        while (at < total && sane) {
            const size_t frames = NextSegmentFrames(index, total - at);
            sane = frames > 0 && frames <= total - at && (index == 0 || frames >= 28);
            at += frames;
            ++index;
        }
        Check(sane && at == total, "segments cover the sentence");
    }
    Check(NextSegmentFrames(0, 890) == 28 && NextSegmentFrames(1, 862) == 56 &&
              NextSegmentFrames(2, 806) == 112, "segments grow");

    // Pacing: a fast machine starts at once, a slow one waits until it cannot run dry.
    Check(CanStartPlaying(28, 56, 862, 0.4), "fast: play the first segment");
    Check(!CanStartPlaying(28, 56, 862, 0.7), "next segment would come too late");
    Check(!CanStartPlaying(196, 112, 694, 2.0), "slower than real time: keep collecting");
    Check(!CanStartPlaying(500, 112, 390, 2.0), "slower than real time: no margin yet");
    Check(CanStartPlaying(600, 112, 290, 2.0), "slower than real time: shortfall covered");
    Check(CanStartPlaying(28, 0, 0, 9.0), "complete is always playable");

    // The queue: order kept, end after the data, cancel stops the producer.
    {
        PcmQueue queue;
        std::thread producer([&queue] {
            for (int i = 0; i < 1000; ++i) {
                const uint8_t bytes[2] = {(uint8_t)(i & 0xFF), (uint8_t)(i >> 8)};
                queue.Push(bytes, sizeof(bytes));
            }
            queue.Finish(true, "");
        });
        std::vector<uint8_t> all;
        std::vector<uint8_t> piece;
        for (;;) {
            const PcmQueue::Status status = queue.Pop(&piece, 1000);
            if (status != PcmQueue::Status::Data) {
                Check(status == PcmQueue::Status::End, "queue ends");
                break;
            }
            all.insert(all.end(), piece.begin(), piece.end());
        }
        producer.join();
        bool ordered = all.size() == 2000;
        for (size_t i = 0; ordered && i < 1000; ++i) {
            ordered = all[i * 2] == (uint8_t)(i & 0xFF) && all[i * 2 + 1] == (uint8_t)(i >> 8);
        }
        Check(ordered && queue.ok(), "queue keeps order");
    }
    {
        PcmQueue queue;
        std::vector<uint8_t> piece;
        const uint8_t byte[2] = {1, 2};
        Check(queue.Pop(&piece, 1) == PcmQueue::Status::Timeout, "empty queue times out");
        queue.Push(byte, 2);
        queue.Finish(false, "why");
        Check(queue.Pop(&piece, 1) == PcmQueue::Status::Data && piece.size() == 2, "data before end");
        Check(queue.Pop(&piece, 1) == PcmQueue::Status::End && !queue.ok() && queue.error() == "why",
              "error reported");
        queue.Cancel();
        Check(!queue.Push(byte, 2), "cancel refuses more audio");
    }

    // Pipe deadlines: an operation that ran out of time must be over when the call returns. One left
    // pending writes into the buffer, and into a dead stack frame, whenever the peer gets around to it.
    {
        const std::wstring name = L"\\\\.\\pipe\\VoicevoxUnitTest-" + std::to_wstring(GetCurrentProcessId());
        remote::Pipe server(CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                                             PIPE_TYPE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, nullptr));
        remote::Pipe client(CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                        OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr));
        Check(server.valid() && client.valid(), "test pipe opens");
        char late[4] = {'-', '-', '-', '-'};
        Check(!client.ReadExact(late, 4, 0), "read with no time left fails");
        Check(server.WriteExact("data", 4, 1000), "peer writes afterwards");
        Sleep(50);
        Check(late[0] == '-' && late[3] == '-', "timed out read leaves its buffer alone");
        char next[4] = {};
        Check(client.ReadExact(next, 4, 1000) && next[0] == 'd' && next[3] == 'a',
              "the data goes to the next read");
    }

    // Every voice in the catalog has a name to show in each language; a new model pack that brings
    // a character or a style without a translation stops here instead of in the voice list.
    for (const VoiceEntry& voice : Voices()) {
        const bool known = FindCharacter(voice.character) != nullptr && FindStyleName(voice.style) != nullptr;
        if (!known) std::printf("no translation for style id %d\n", voice.styleId);
        Check(known, "voice names are translated");
    }

    std::printf(g_failed == 0 ? "unit tests passed\n" : "%d unit test(s) failed\n", g_failed);
    return g_failed;
}
