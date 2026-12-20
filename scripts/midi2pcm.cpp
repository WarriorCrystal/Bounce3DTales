// Renders a MIDI file with a soundfont, as mono PCM16 and as the 3DS DSP's ADPCM.
// usage: midi2pcm soundfont.sf2 in.mid out.pcm out.dsp
// out.dsp: u32 sample count, s16 coefficients[16], then 8-byte frames of 14 samples.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#define TSF_IMPLEMENTATION
#include "tsf.h"
#define TML_IMPLEMENTATION
#include "tml.h"

namespace {
const int FRAME = 14;

// Autocorrelation terms of one frame for a second order predictor.
struct Stats {
    double r11 = 0, r12 = 0, r22 = 0, r01 = 0, r02 = 0;
    void add(const Stats& o) { r11 += o.r11; r12 += o.r12; r22 += o.r22; r01 += o.r01; r02 += o.r02; }
};
struct Predictor {
    double a = 0, b = 0;
};
Predictor solve(const Stats& s) {
    double det = s.r11 * s.r22 - s.r12 * s.r12;
    if (std::fabs(det) < 1e-6) return {};
    Predictor p{(s.r01 * s.r22 - s.r02 * s.r12) / det, (s.r02 * s.r11 - s.r01 * s.r12) / det};
    p.a = std::max(-2.0, std::min(2.0, p.a));
    p.b = std::max(-1.0, std::min(1.0, p.b));
    return p;
}
// Prediction error of p on a frame, up to a constant that does not depend on p.
double cost(const Stats& s, const Predictor& p) {
    return p.a * p.a * s.r11 + p.b * p.b * s.r22 + 2 * p.a * p.b * s.r12 - 2 * p.a * s.r01 - 2 * p.b * s.r02;
}

// Picks eight predictors that suit this track's frames (k-means).
std::vector<Predictor> train(const std::vector<short>& pcm) {
    std::vector<Stats> frames;
    for (size_t at = 0; at < pcm.size(); at += FRAME) {
        Stats s;
        for (size_t i = at; i < at + FRAME && i < pcm.size(); i++) {
            double x = pcm[i], y = i > 0 ? pcm[i - 1] : 0, z = i > 1 ? pcm[i - 2] : 0;
            s.r11 += y * y; s.r12 += y * z; s.r22 += z * z; s.r01 += x * y; s.r02 += x * z;
        }
        frames.push_back(s);
    }
    std::vector<Predictor> book = {{0, 0},      {0.9, 0},    {1.8, -0.82}, {1.5, -0.6},
                                   {1.2, -0.4}, {1.9, -0.95}, {0.5, 0},    {1.0, -0.2}};
    for (int round = 0; round < 30; round++) {
        std::vector<Stats> sums(book.size());
        for (const Stats& f : frames) {
            size_t best = 0;
            for (size_t k = 1; k < book.size(); k++)
                if (cost(f, book[k]) < cost(f, book[best])) best = k;
            sums[best].add(f);
        }
        for (size_t k = 0; k < book.size(); k++)
            if (sums[k].r11 > 0) book[k] = solve(sums[k]);
    }
    return book;
}

int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

bool write_dsp(const char* path, const std::vector<short>& pcm) {
    std::vector<Predictor> book = train(pcm);
    int16_t coefs[16];
    for (int k = 0; k < 8; k++) {
        coefs[2 * k] = int16_t(clamp16(int(std::lround(book[k].a * 2048))));
        coefs[2 * k + 1] = int16_t(clamp16(int(std::lround(book[k].b * 2048))));
    }
    std::vector<uint8_t> data;
    int h1 = 0, h2 = 0;
    double signal = 0, noise = 0;
    for (size_t at = 0; at < pcm.size(); at += FRAME) {
        uint8_t best[8] = {};
        double best_error = -1;
        int best_h1 = 0, best_h2 = 0;
        // Try every predictor at every scale, decoding exactly as the DSP will.
        for (int k = 0; k < 8; k++)
            for (int shift = 0; shift <= 12; shift++) {
                uint8_t frame[8] = {uint8_t(k << 4 | shift)};
                int a = h1, b = h2;
                double error = 0;
                for (int i = 0; i < FRAME; i++) {
                    int want = at + i < pcm.size() ? pcm[at + i] : 0;
                    int predicted = coefs[2 * k] * a + coefs[2 * k + 1] * b;
                    double step = double(1 << shift) * 2048;
                    int n = int(std::lround((want * 2048.0 - predicted) / step));
                    n = n < -8 ? -8 : n > 7 ? 7 : n;
                    int got = clamp16((n * (1 << shift) * 2048 + 1024 + predicted) >> 11);
                    frame[1 + i / 2] |= uint8_t((n & 15) << (i & 1 ? 0 : 4));
                    error += double(want - got) * (want - got);
                    b = a;
                    a = got;
                }
                if (best_error < 0 || error < best_error) {
                    best_error = error;
                    std::copy(frame, frame + 8, best);
                    best_h1 = a;
                    best_h2 = b;
                }
            }
        h1 = best_h1;
        h2 = best_h2;
        noise += best_error;
        for (size_t i = at; i < at + FRAME && i < pcm.size(); i++) signal += double(pcm[i]) * pcm[i];
        data.insert(data.end(), best, best + 8);
    }
    FILE* out = std::fopen(path, "wb");
    if (!out) return false;
    uint32_t count = uint32_t(pcm.size());
    std::fwrite(&count, 4, 1, out);
    std::fwrite(coefs, 2, 16, out);
    std::fwrite(data.data(), 1, data.size(), out);
    std::printf("adpcm signal/noise %.1f dB\n", 10 * std::log10(signal / (noise > 0 ? noise : 1)));
    return !std::fclose(out);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    const int rate = 22050;
    tsf* synth = tsf_load_filename(argv[1]);
    tml_message* song = tml_load_filename(argv[2]);
    if (!synth || !song) return 1;
    tsf_set_output(synth, TSF_MONO, rate, -3.0f);
    tsf_channel_set_bank_preset(synth, 9, 128, 0);

    unsigned end_ms = 0;
    tml_get_info(song, 0, 0, 0, 0, &end_ms);
    std::vector<short> pcm;
    double ms = 0;
    const int chunk = 64;
    for (tml_message* m = song; ms < end_ms;) {
        for (; m && m->time <= ms; m = m->next) {
            switch (m->type) {
                case TML_PROGRAM_CHANGE: tsf_channel_set_presetnumber(synth, m->channel, m->program, m->channel == 9); break;
                case TML_NOTE_ON: tsf_channel_note_on(synth, m->channel, m->key, m->velocity / 127.0f); break;
                case TML_NOTE_OFF: tsf_channel_note_off(synth, m->channel, m->key); break;
                case TML_PITCH_BEND: tsf_channel_set_pitchwheel(synth, m->channel, m->pitch_bend); break;
                case TML_CONTROL_CHANGE: tsf_channel_midi_control(synth, m->channel, m->control, m->control_value); break;
            }
        }
        size_t at = pcm.size();
        pcm.resize(at + chunk);
        tsf_render_short(synth, pcm.data() + at, chunk, 0);
        ms += chunk * 1000.0 / rate;
    }
    FILE* out = std::fopen(argv[3], "wb");
    if (!out) return 1;
    std::fwrite(pcm.data(), 2, pcm.size(), out);
    if (std::fclose(out)) return 1;
    return write_dsp(argv[4], pcm) ? 0 : 1;
}
