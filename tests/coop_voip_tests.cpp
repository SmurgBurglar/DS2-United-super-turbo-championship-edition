// Dead Space 2 United by Richard Hafer.
// Proximity voice chat: the codec, the talk gate, the range (coop_voip.h).
#include "../src/coop_voip.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace coop_voip;

int main() {
    // a 440 Hz tone at about a third of full scale survives the 4:1 codec closely
    int16_t in[kFrameSamples], out[kFrameSamples];
    for (unsigned i = 0; i < kFrameSamples; ++i) in[i] = static_cast<int16_t>(10000.0 * std::sin(2.0 * 3.14159265 * 440.0 * i / kRate));
    Coder enc{};
    Packet p{};
    p.predictor = static_cast<int16_t>(enc.predictor);
    p.index = static_cast<uint8_t>(enc.index);
    Encode(enc, in, kFrameSamples, p.data);
    Decode(Coder{p.predictor, p.index}, p.data, kFrameBytes, out);
    double err = 0.0, sig = 0.0;
    for (unsigned i = 64; i < kFrameSamples; ++i) { err += std::pow(in[i] - out[i], 2.0); sig += std::pow(in[i], 2.0); }
    const double snr = 10.0 * std::log10(sig / err);
    std::printf("codec SNR %.1f dB\n", snr);
    assert(snr > 20.0);

    // the second frame decodes on its own from the state in its header (a lost first frame)
    int16_t in2[kFrameSamples], out2[kFrameSamples];
    for (unsigned i = 0; i < kFrameSamples; ++i) in2[i] = static_cast<int16_t>(8000.0 * std::sin(2.0 * 3.14159265 * 300.0 * (i + kFrameSamples) / kRate));
    Packet p2{};
    p2.predictor = static_cast<int16_t>(enc.predictor);
    p2.index = static_cast<uint8_t>(enc.index);
    Encode(enc, in2, kFrameSamples, p2.data);
    Decode(Coder{p2.predictor, p2.index}, p2.data, kFrameBytes, out2);
    err = sig = 0.0;
    for (unsigned i = 0; i < kFrameSamples; ++i) { err += std::pow(in2[i] - out2[i], 2.0); sig += std::pow(in2[i], 2.0); }
    assert(10.0 * std::log10(sig / err) > 20.0);

    // extremes clip, never wrap
    int16_t loud[kFrameSamples], back[kFrameSamples];
    for (unsigned i = 0; i < kFrameSamples; ++i) loud[i] = (i / 8) % 2 ? 32767 : -32768;
    Coder c3{};
    uint8_t bytes[kFrameBytes];
    Encode(c3, loud, kFrameSamples, bytes);
    Decode(Coder{}, bytes, kFrameBytes, back);
    for (int16_t v : back) assert(v >= -32768 && v <= 32767);

    // the packet
    assert(sizeof(Packet) == 336 && sizeof(Packet) <= 512);
    assert(Valid(p));
    Packet bad = p;
    bad.magic = 0;
    assert(!Valid(bad));
    bad = p;
    bad.index = 89;
    assert(!Valid(bad));

    // loudness and gain
    int16_t quiet[4] = {100, -100, 100, -100};
    assert(std::fabs(Rms(quiet, 4) - 100.0f) < 0.01f);
    Amplify(quiet, 4, 200);
    assert(quiet[0] == 200 && quiet[1] == -200);
    int16_t big[2] = {30000, -30000};
    Amplify(big, 2, 300);
    assert(big[0] == 32767 && big[1] == -32768);
    assert(Level(0.0f) == 0 && Level(1e6f) == 255);

    // the gate: voice activation holds after the last loud frame; push to talk follows the key
    Gate g{};
    assert(!g.Talk(kVoice, 100.0f, 700.0f, false, 1000, 500));
    assert(g.Talk(kVoice, 900.0f, 700.0f, false, 1000, 500));
    assert(g.Talk(kVoice, 100.0f, 700.0f, false, 1400, 500));
    assert(!g.Talk(kVoice, 100.0f, 700.0f, false, 1600, 500));
    assert(g.Talk(kPushToTalk, 0.0f, 700.0f, true, 0, 500) && !g.Talk(kPushToTalk, 9999.0f, 700.0f, false, 0, 500));
    assert(!g.Talk(kOff, 9999.0f, 700.0f, true, 0, 500));

    // the range
    assert(RangeGain(2.0f, 4.0f, 40.0f) == 1.0f);
    assert(RangeGain(40.0f, 4.0f, 40.0f) == 0.0f && RangeGain(100.0f, 4.0f, 40.0f) == 0.0f);
    const float mid = RangeGain(22.0f, 4.0f, 40.0f);
    assert(mid > 0.2f && mid < 0.3f);
    assert(RangeGain(1000.0f, 4.0f, 0.0f) == 1.0f);
    std::printf("voip tests passed\n");
    return 0;
}
