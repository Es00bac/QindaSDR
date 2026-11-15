// SPDX-License-Identifier: LGPL-3.0-or-later
// ctest fixture standing in for qindasdr-rtl. It speaks the same framed
// protocol and emits clearly synthetic FM carriers at fixed "radio"
// frequencies, so retuning, scanning and recording can be verified without
// hardware. It is never installed.
#include "iq_frame_layout.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <poll.h>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>
struct Station { double hz, amplitude, deviation, tone; double carrier = 0, modulation = 0; };
int main(int argc, char **argv) {
    double centre = 100e6, rate = 2048000;
    int gain = 496;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string key = argv[i];
        if (key == "--freq") centre = std::atof(argv[i + 1]);
        else if (key == "--rate") rate = std::atof(argv[i + 1]);
        else if (key == "--gain") gain = std::string(argv[i + 1]) == "auto" ? 0 : std::atoi(argv[i + 1]);
    }
    // Tone frequencies are deliberately not multiples of the analyser's bin
    // spacing, so every spectrum frame sees a different part of the cycle.
    std::vector<Station> stations{{100.3e6, 0.30, 60000, 1370}, {101.9e6, 0.08, 60000, 730}, {104.5e6, 0.20, 60000, 410},
        {162.550e6, 0.25, 2500, 1130}, {162.400e6, 0.04, 2500, 610}};
    std::fprintf(stderr, "QRTL {\"event\":\"ready\",\"name\":\"ctest fixture\",\"tuner\":\"TEST\",\"gains\":[0,100,207,300,402,496],\"rate\":%.0f,\"freq\":%.0f,\"biast\":false,\"offset\":false}\n", rate, centre);
    std::fflush(stderr);
    const int samples = 8192;
    std::vector<uint8_t> frame(IqLayout::headerSize + samples * 2);
    std::string line;
    uint32_t sequence = 0, seed = 1;
    int settle = 0;
    auto start = std::chrono::steady_clock::now();
    double emitted = 0;
    for (;;) {
        pollfd input{STDIN_FILENO, POLLIN, 0};
        while (::poll(&input, 1, 0) > 0) {
            char c;
            const ssize_t got = ::read(STDIN_FILENO, &c, 1);
            if (got <= 0) return 0;
            if (c != '\n') { line.push_back(c); continue; }
            const auto space = line.find(' ');
            const std::string key = line.substr(0, space), value = space == std::string::npos ? "" : line.substr(space + 1);
            if (key == "quit") return 0;
            if (key == "freq") { centre = std::atof(value.c_str()); settle = 2; std::fprintf(stderr, "QRTL {\"event\":\"set\",\"key\":\"freq\",\"value\":%.0f}\n", centre); }
            else if (key == "rate") { rate = std::atof(value.c_str()); settle = 2; start = std::chrono::steady_clock::now(); emitted = 0; std::fprintf(stderr, "QRTL {\"event\":\"set\",\"key\":\"rate\",\"value\":%.0f}\n", rate); }
            else if (key == "gain") {
                const int wanted = value == "auto" ? 0 : std::atoi(value.c_str());
                int best = 0;
                for (int g : {0, 100, 207, 300, 402, 496}) if (std::abs(g - wanted) < std::abs(best - wanted)) best = g;
                gain = best;
                std::fprintf(stderr, "QRTL {\"event\":\"set\",\"key\":\"gain\",\"value\":%d}\n", gain);
            } else if (key == "biast") std::fprintf(stderr, "QRTL {\"event\":\"error\",\"message\":\"bias tee is not supported by this receiver\"}\n");
            else std::fprintf(stderr, "QRTL {\"event\":\"set\",\"key\":\"%s\",\"value\":0}\n", key.c_str());
            std::fflush(stderr);
            line.clear();
        }
        IqLayout::Header header;
        header.sequence = sequence++; header.centerHz = uint64_t(centre); header.sampleRate = uint32_t(rate);
        header.gainTenthDb = int16_t(gain); header.payloadBytes = samples * 2;
        if (settle > 0) { header.flags |= IqLayout::Settling; --settle; }
        IqLayout::write(header, frame.data());
        uint8_t *out = frame.data() + IqLayout::headerSize;
        for (int i = 0; i < samples; ++i) {
            double re = 0, im = 0;
            for (auto &s : stations) {
                if (std::abs(s.hz - centre) > rate * 0.49) continue;
                s.carrier += 2 * M_PI * (s.hz - centre) / rate;
                s.modulation += 2 * M_PI * s.tone / rate;
                if (s.carrier > 1e6) s.carrier = std::fmod(s.carrier, 2 * M_PI);
                const double phase = s.carrier + s.deviation / s.tone * std::sin(s.modulation);
                re += s.amplitude * std::cos(phase); im += s.amplitude * std::sin(phase);
            }
            seed = seed * 1664525u + 1013904223u; const double n1 = ((seed >> 16) & 0xff) / 255.0 - 0.5;
            seed = seed * 1664525u + 1013904223u; const double n2 = ((seed >> 16) & 0xff) / 255.0 - 0.5;
            out[2 * i] = uint8_t(std::clamp(std::lround(127.5 + 127.5 * re + n1 * 2), 0L, 255L));
            out[2 * i + 1] = uint8_t(std::clamp(std::lround(127.5 + 127.5 * im + n2 * 2), 0L, 255L));
        }
        size_t offset = 0;
        while (offset < frame.size()) {
            const ssize_t written = ::write(STDOUT_FILENO, frame.data() + offset, frame.size() - offset);
            if (written <= 0) return 0;
            offset += size_t(written);
        }
        emitted += samples;
        std::this_thread::sleep_until(start + std::chrono::duration<double>(emitted / rate));
    }
}
