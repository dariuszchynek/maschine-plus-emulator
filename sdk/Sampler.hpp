#pragma once
#include <array>
#include <cmath>
#include <vector>
#include <cstdint>
#include <algorithm>

namespace mpe {
// One mono one-shot per pad. Prepare the bank before publishing it to audio.
struct Sampler {
    struct Voice {
        std::vector<float> pcm;
        size_t cursor = 0;
        float gain = 0;
    };
    std::array<Voice,16> voices{};
    void load(size_t slot, std::vector<float> pcm) {
        auto& v = voices.at(slot);
        v.pcm = std::move(pcm);
        v.cursor = v.pcm.size();
        v.gain = 0;
    }
    void hit(unsigned slot, unsigned velocity) noexcept {
        if (slot >= voices.size()) return;
        auto& v = voices[slot];
        v.cursor = 0;
        v.gain = std::min(velocity,4095u) / 4095.f;
    }
    float next() noexcept {
        float mix = 0;
        for (auto& v : voices)
            if(v.cursor < v.pcm.size()) mix += v.pcm[v.cursor++] * v.gain;
        return mix;
    }
    void defaults() {
        for (size_t n=0; n<voices.size(); ++n) {
            std::vector<float> pcm(8400);
            for (size_t i=0; i<pcm.size(); ++i)
                pcm[i] = .055 * std::sin(i * 6.283185307179586 * (180+n*32)/48000.) * std::exp(-.001301*i);
            load(n, std::move(pcm));
        }
    }
};
}
