// Dead Space 2 United by Richard Hafer.
// Proximity voice chat (runtime_coop_voip.inc): the wire format, the codec and the talk gate.
// 16 kHz mono, 40 ms a packet (640 samples), IMA ADPCM at 4 bits a sample: 320 bytes of sound
// and a 16 byte header, 336 bytes (the side channel takes up to 512), 25 packets a second
// while someone talks and none in silence. Each packet carries the coder's state at its start,
// so a lost one is a 40 ms gap and never garbles the next.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cmath>

namespace coop_voip {
constexpr uint32_t kMagic = 0x43494F56u;   // 'VOIC'
constexpr uint8_t kVersion = 1;
constexpr unsigned kRate = 16000, kFrameSamples = 640, kFrameBytes = kFrameSamples / 2, kFrameMs = kFrameSamples * 1000 / kRate;

#pragma pack(push, 1)
struct Packet {
    uint32_t magic = kMagic;
    uint32_t token = 0;       // the sender's peer token
    uint8_t machine = 0;      // the sender's machine index: whose head the voice comes from
    uint8_t version = kVersion;
    uint16_t seq = 0;
    int16_t predictor = 0;    // the coder's state at the frame's start
    uint8_t index = 0;
    uint8_t level = 0;        // the frame's loudness, 0..255 (for a talking indicator)
    uint8_t data[kFrameBytes]{};
};
#pragma pack(pop)
static_assert(sizeof(Packet) == 336, "voice packet size");

inline bool Valid(const Packet& p) { return p.magic == kMagic && p.version == kVersion && p.index <= 88; }

// --- IMA ADPCM ---
inline const int* StepTable() {
    static const int kSteps[89] = {7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,    31,
                                   34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,   130,   143,
                                   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,   544,   598,   658,
                                   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,
                                   3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487, 12635, 13899,
                                   15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
    return kSteps;
}
inline int IndexStep(int nibble) {
    static const int kIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
    return kIndex[nibble & 15];
}
struct Coder { int predictor = 0; int index = 0; };
inline int Decode1(Coder& c, int nibble) {
    const int step = StepTable()[c.index];
    int diff = step >> 3;
    if (nibble & 4) diff += step;
    if (nibble & 2) diff += step >> 1;
    if (nibble & 1) diff += step >> 2;
    c.predictor += (nibble & 8) ? -diff : diff;
    if (c.predictor > 32767) c.predictor = 32767;
    if (c.predictor < -32768) c.predictor = -32768;
    c.index += IndexStep(nibble);
    if (c.index < 0) c.index = 0;
    if (c.index > 88) c.index = 88;
    return c.predictor;
}
inline int Encode1(Coder& c, int sample) {
    const int step = StepTable()[c.index];
    int diff = sample - c.predictor, nibble = 0;
    if (diff < 0) { nibble = 8; diff = -diff; }
    if (diff >= step) { nibble |= 4; diff -= step; }
    if (diff >= step >> 1) { nibble |= 2; diff -= step >> 1; }
    if (diff >= step >> 2) nibble |= 1;
    Decode1(c, nibble);   // the encoder follows what the decoder will hear
    return nibble;
}
// count samples (even) into count/2 bytes, low nibble first; the state goes on
inline void Encode(Coder& c, const int16_t* in, size_t count, uint8_t* out) {
    for (size_t i = 0; i + 1 < count; i += 2) {
        const int a = Encode1(c, in[i]), b = Encode1(c, in[i + 1]);
        out[i / 2] = static_cast<uint8_t>(a | (b << 4));
    }
}
inline void Decode(Coder c, const uint8_t* in, size_t bytes, int16_t* out) {
    for (size_t i = 0; i < bytes; ++i) {
        out[i * 2] = static_cast<int16_t>(Decode1(c, in[i] & 15));
        out[i * 2 + 1] = static_cast<int16_t>(Decode1(c, in[i] >> 4));
    }
}

// --- loudness and the talk gate ---
inline float Rms(const int16_t* s, size_t count) {
    if (!count) return 0.0f;
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i) sum += static_cast<double>(s[i]) * s[i];
    return static_cast<float>(std::sqrt(sum / static_cast<double>(count)));
}
// a mic gain in percent, clipped
inline void Amplify(int16_t* s, size_t count, int percent) {
    if (percent == 100) return;
    for (size_t i = 0; i < count; ++i) {
        const int v = s[i] * percent / 100;
        s[i] = static_cast<int16_t>(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}
inline uint8_t Level(float rms) {
    const float l = rms / 40.0f;   // about 10000 RMS (loud speech) at the top
    return static_cast<uint8_t>(l > 255.0f ? 255.0f : l < 0.0f ? 0.0f : l);
}
// Voice activation: open at `threshold`, held `hangMs` after the last loud frame (so words are
// not cut between syllables). Mode 0 off, 1 voice activation, 2 push to talk.
enum Mode : int { kOff = 0, kVoice = 1, kPushToTalk = 2 };
struct Gate {
    uint32_t openUntil = 0;
    bool Talk(int mode, float rms, float threshold, bool keyDown, uint32_t now, uint32_t hangMs) {
        if (mode == kPushToTalk) return keyDown;
        if (mode != kVoice) return false;
        if (rms >= threshold) openUntil = now + hangMs;
        return static_cast<int32_t>(openUntil - now) > 0;
    }
};

// Proximity: full up to `nearM`, fading to silence at `rangeM`; beyond it nothing is heard.
inline float RangeGain(float distance, float nearM, float rangeM) {
    if (rangeM <= 0.0f) return 1.0f;   // 0: everyone everywhere
    if (distance <= nearM) return 1.0f;
    if (distance >= rangeM) return 0.0f;
    const float t = (distance - nearM) / (rangeM - nearM);
    return (1.0f - t) * (1.0f - t);
}
}  // namespace coop_voip
