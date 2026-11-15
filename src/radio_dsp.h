// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QVector>
#include <complex>
#include <cstdint>
#include <vector>
// Building blocks shared by the RTL-SDR and ESP32 receive chains. Everything
// here is deterministic and free of hardware so ctest can verify it.
namespace Sdr {
using cf = std::complex<float>;

class Fft {
public:
    explicit Fft(int size = 2048);
    int size() const { return m_n; }
    void forward(cf *data) const;
private:
    int m_n;
    std::vector<cf> m_twiddle;
    std::vector<int> m_reverse;
};

enum class Window { Hann, BlackmanHarris, Rectangular };
std::vector<float> makeWindow(Window type, int size);

// Averaged, FFT-shifted power spectrum in dBFS per coherent bin: a full-scale
// complex tone reads 0 dB whatever the window or FFT length.
class SpectrumAnalyzer {
public:
    void configure(int fftSize, Window window, bool removeDc = true);
    int fftSize() const { return m_fft.size(); }
    double noiseBandwidthBins() const { return m_enbw; }
    void feed(const cf *samples, size_t count);
    int pending() const { return m_frames; }
    QVector<float> take();
    void reset();
private:
    Fft m_fft{2048};
    std::vector<float> m_window;
    std::vector<cf> m_block, m_work;
    std::vector<double> m_power;
    size_t m_fill = 0;
    int m_frames = 0;
    double m_scale = 1, m_enbw = 1.5;
    bool m_removeDc = true;
};

// RTL-SDR unsigned 8-bit I/Q, and the ESP-SDR signed (I,-Q) convention.
void convertCu8(const uint8_t *iq, size_t samples, cf *out);
void convertCs8Conjugate(const int8_t *iq, size_t samples, cf *out);

// Kaiser-window low pass. Frequencies are cycles per input sample (0..0.5).
// The transition band is centred on `cutoff`. Odd length, unity DC gain.
std::vector<float> designLowpass(double cutoff, double transition, double attenuationDb = 60, int maxTaps = 1535);

// Complex FIR with real taps, optional mixer ahead of it, integer decimation.
class FirDecimator {
public:
    void configure(std::vector<float> taps, int decimation);
    void setMix(double cyclesPerSample);   // multiplies input by exp(-j2*pi*f*n)
    void process(const cf *in, size_t count, std::vector<cf> &out);
    void reset();
    int decimation() const { return m_decim; }
private:
    std::vector<float> m_taps;
    std::vector<cf> m_buffer;
    cf m_phase{1, 0}, m_step{1, 0};
    size_t m_skip = 0;
    int m_decim = 1;
    bool m_mix = false;
};

class RealFirDecimator {
public:
    void configure(std::vector<float> taps, int decimation);
    void process(const float *in, size_t count, std::vector<float> &out);
    void reset();
private:
    std::vector<float> m_taps, m_buffer;
    size_t m_skip = 0;
    int m_decim = 1;
};

// Arbitrary-ratio polyphase resampler for interleaved audio frames.
class Resampler {
public:
    void configure(double inRate, double outRate, int channels = 1);
    void setTrim(double ratio) { m_trim = ratio; }   // 1.0 nominal; small clock corrections
    void process(const float *in, size_t frames, std::vector<float> &out);
    void reset();
private:
    static constexpr int phases = 64, span = 16;
    std::vector<float> m_table, m_buffer;
    double m_step = 1, m_trim = 1, m_position = span / 2 - 1;
    int m_channels = 1;
};

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad lowpass(double rate, double cutoff, double q = 0.7071);
    static Biquad highpass(double rate, double cutoff, double q = 0.7071);
    inline float process(float x) {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

struct DetectedSignal {
    double centerHz = 0, bandwidthHz = 0, peakDb = -200, snrDb = 0;
};
// 30th-percentile bin level: a robust floor when part of the span is occupied.
double noiseFloor(const QVector<float> &bins);
// Contiguous runs above the floor. Reports energy, never a modulation claim.
QVector<DetectedSignal> detectSignals(const QVector<float> &bins, double centerHz, double sampleRate,
                                      double thresholdDb = 10, int maxSignals = 32);
}
