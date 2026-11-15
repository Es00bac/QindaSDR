// SPDX-License-Identifier: LGPL-3.0-or-later
#include "radio_dsp.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace Sdr {
namespace {
constexpr double pi = std::numbers::pi;
double besselI0(double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 64; ++k) {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
        if (term < sum * 1e-12) break;
    }
    return sum;
}
double sinc(double x) { return std::abs(x) < 1e-9 ? 1.0 : std::sin(pi * x) / (pi * x); }
double kaiserBeta(double attenuation) {
    if (attenuation > 50) return 0.1102 * (attenuation - 8.7);
    if (attenuation >= 21) return 0.5842 * std::pow(attenuation - 21, 0.4) + 0.07886 * (attenuation - 21);
    return 0;
}
inline cf dotComplex(const cf *x, const float *h, int count) {
    const float *raw = reinterpret_cast<const float *>(x);
    float re = 0, im = 0;
#pragma omp simd reduction(+ : re, im)
    for (int k = 0; k < count; ++k) {
        re += h[k] * raw[2 * k];
        im += h[k] * raw[2 * k + 1];
    }
    return {re, im};
}
inline float dotReal(const float *x, const float *h, int count) {
    float sum = 0;
#pragma omp simd reduction(+ : sum)
    for (int k = 0; k < count; ++k) sum += h[k] * x[k];
    return sum;
}
}

Fft::Fft(int size) : m_n(size) {
    m_reverse.resize(m_n);
    for (int i = 1, j = 0; i < m_n; ++i) {
        int bit = m_n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        m_reverse[i] = j;
    }
    m_twiddle.resize(m_n / 2);
    for (int k = 0; k < m_n / 2; ++k) m_twiddle[k] = std::polar(1.0f, float(-2 * pi * k / m_n));
}
void Fft::forward(cf *a) const {
    for (int i = 1; i < m_n; ++i)
        if (i < m_reverse[i]) std::swap(a[i], a[m_reverse[i]]);
    for (int len = 2; len <= m_n; len <<= 1) {
        const int half = len / 2, step = m_n / len;
        for (int i = 0; i < m_n; i += len)
            for (int j = 0; j < half; ++j) {
                const cf u = a[i + j], v = a[i + j + half] * m_twiddle[j * step];
                a[i + j] = u + v;
                a[i + j + half] = u - v;
            }
    }
}

std::vector<float> makeWindow(Window type, int size) {
    std::vector<float> w(size, 1.0f);
    for (int i = 0; i < size; ++i) {
        const double x = 2 * pi * i / size;
        if (type == Window::Hann) w[i] = float(0.5 - 0.5 * std::cos(x));
        else if (type == Window::BlackmanHarris)
            w[i] = float(0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2 * x) - 0.01168 * std::cos(3 * x));
    }
    return w;
}

void SpectrumAnalyzer::configure(int fftSize, Window window, bool removeDc) {
    int n = 256;
    while (n < fftSize && n < 65536) n <<= 1;
    m_fft = Fft(n);
    m_window = makeWindow(window, n);
    double sum = 0, squares = 0;
    for (float v : m_window) { sum += v; squares += double(v) * v; }
    m_scale = 1.0 / (sum * sum);
    m_enbw = n * squares / (sum * sum);
    m_block.assign(n, {});
    m_work.assign(n, {});
    m_power.assign(n, 0.0);
    m_fill = 0;
    m_frames = 0;
    m_removeDc = removeDc;
}
void SpectrumAnalyzer::reset() {
    std::fill(m_power.begin(), m_power.end(), 0.0);
    m_fill = 0;
    m_frames = 0;
}
void SpectrumAnalyzer::feed(const cf *samples, size_t count) {
    const size_t n = m_block.size();
    if (!n) return;
    while (count) {
        const size_t take = std::min(count, n - m_fill);
        std::copy(samples, samples + take, m_block.begin() + m_fill);
        m_fill += take; samples += take; count -= take;
        if (m_fill < n) break;
        cf mean{};
        if (m_removeDc) {
            for (const cf &v : m_block) mean += v;
            mean /= float(n);
        }
        for (size_t i = 0; i < n; ++i) m_work[i] = (m_block[i] - mean) * m_window[i];
        m_fft.forward(m_work.data());
        for (size_t i = 0; i < n; ++i) m_power[i] += std::norm(m_work[i]);
        ++m_frames;
        m_fill = 0;
    }
}
QVector<float> SpectrumAnalyzer::take() {
    if (!m_frames) return {};
    const int n = int(m_power.size());
    QVector<float> out(n);
    const double scale = m_scale / m_frames;
    for (int i = 0; i < n; ++i) out[i] = float(10 * std::log10(std::max(1e-14, m_power[(i + n / 2) % n] * scale)));
    std::fill(m_power.begin(), m_power.end(), 0.0);
    m_frames = 0;
    return out;
}

void convertCu8(const uint8_t *iq, size_t samples, cf *out) {
    static const auto table = [] {
        std::vector<float> t(256);
        for (int i = 0; i < 256; ++i) t[i] = float((i - 127.5) / 127.5);
        return t;
    }();
    for (size_t i = 0; i < samples; ++i) out[i] = {table[iq[2 * i]], table[iq[2 * i + 1]]};
}
void convertCs8Conjugate(const int8_t *iq, size_t samples, cf *out) {
    // The firmware sends (I,-Q); the transmitted second byte already is the
    // conjugate, so reading it as Q and negating restores standard I/Q.
    for (size_t i = 0; i < samples; ++i) out[i] = {iq[2 * i] / 128.0f, -iq[2 * i + 1] / 128.0f};
}

std::vector<float> designLowpass(double cutoff, double transition, double attenuationDb, int maxTaps) {
    cutoff = std::clamp(cutoff, 1e-5, 0.5);
    transition = std::clamp(transition, 1e-5, 0.5);
    int taps = int(std::ceil((attenuationDb - 7.95) / (2.285 * 2 * pi * transition))) + 1;
    taps = std::clamp(taps | 1, 3, maxTaps | 1);
    const double beta = kaiserBeta(attenuationDb), middle = (taps - 1) / 2.0, norm = besselI0(beta);
    std::vector<float> h(taps);
    double sum = 0;
    for (int i = 0; i < taps; ++i) {
        const double x = (i - middle) / middle;
        const double v = 2 * cutoff * sinc(2 * cutoff * (i - middle)) * besselI0(beta * std::sqrt(std::max(0.0, 1 - x * x))) / norm;
        h[i] = float(v);
        sum += v;
    }
    for (float &v : h) v = float(v / sum);
    return h;
}

void FirDecimator::configure(std::vector<float> taps, int decimation) {
    m_taps = std::move(taps);
    if (m_taps.empty()) m_taps = {1.0f};
    m_decim = std::max(1, decimation);
    reset();
}
void FirDecimator::reset() {
    m_buffer.assign(m_taps.size() - 1, {});
    m_skip = 0;
    m_phase = {1, 0};
}
void FirDecimator::setMix(double cyclesPerSample) {
    m_mix = cyclesPerSample != 0;
    m_step = std::polar(1.0f, float(-2 * pi * std::fmod(cyclesPerSample, 1.0)));
}
void FirDecimator::process(const cf *in, size_t count, std::vector<cf> &out) {
    const size_t history = m_taps.size() - 1;
    m_buffer.resize(history + count);
    cf *fresh = m_buffer.data() + history;
    if (m_mix) {
        cf phase = m_phase;
        const cf step = m_step;
        for (size_t i = 0; i < count; ++i) {
            fresh[i] = in[i] * phase;
            phase *= step;
        }
        m_phase = phase / std::abs(phase);
    } else std::copy(in, in + count, fresh);
    size_t i = m_skip;
    const int taps = int(m_taps.size());
    for (; i < count; i += m_decim) out.push_back(dotComplex(m_buffer.data() + i, m_taps.data(), taps));
    m_skip = i - count;
    std::copy(m_buffer.end() - history, m_buffer.end(), m_buffer.begin());
    m_buffer.resize(history);
}

void RealFirDecimator::configure(std::vector<float> taps, int decimation) {
    m_taps = std::move(taps);
    if (m_taps.empty()) m_taps = {1.0f};
    m_decim = std::max(1, decimation);
    reset();
}
void RealFirDecimator::reset() {
    m_buffer.assign(m_taps.size() - 1, 0.0f);
    m_skip = 0;
}
void RealFirDecimator::process(const float *in, size_t count, std::vector<float> &out) {
    const size_t history = m_taps.size() - 1;
    m_buffer.resize(history + count);
    std::copy(in, in + count, m_buffer.begin() + history);
    size_t i = m_skip;
    const int taps = int(m_taps.size());
    for (; i < count; i += m_decim) out.push_back(dotReal(m_buffer.data() + i, m_taps.data(), taps));
    m_skip = i - count;
    std::copy(m_buffer.end() - history, m_buffer.end(), m_buffer.begin());
    m_buffer.resize(history);
}

void Resampler::configure(double inRate, double outRate, int channels) {
    m_channels = std::max(1, channels);
    m_step = inRate / outRate;
    const double cutoff = 0.5 * std::min(1.0, outRate / inRate), beta = 6.0, norm = besselI0(beta), half = span / 2.0;
    m_table.assign((phases + 1) * span, 0.0f);
    for (int k = 0; k <= phases; ++k) {
        double sum = 0;
        std::vector<double> row(span);
        for (int m = 0; m < span; ++m) {
            const double t = double(k) / phases + m - half, x = t / half;
            row[m] = std::abs(x) >= 1 ? 0.0 : 2 * cutoff * sinc(2 * cutoff * t) * besselI0(beta * std::sqrt(1 - x * x)) / norm;
            sum += row[m];
        }
        for (int m = 0; m < span; ++m) m_table[k * span + m] = float(row[m] / sum);
    }
    reset();
}
void Resampler::reset() {
    m_buffer.clear();
    m_position = span / 2 - 1;
}
void Resampler::process(const float *in, size_t frames, std::vector<float> &out) {
    m_buffer.insert(m_buffer.end(), in, in + frames * m_channels);
    const long available = long(m_buffer.size() / m_channels), half = span / 2;
    const double step = m_step * m_trim;
    for (;;) {
        const long index = long(std::floor(m_position));
        if (index + half >= available) break;
        const double phase = (m_position - index) * phases;
        const int k = std::min(int(phase), phases - 1);
        const float blend = float(phase - k);
        const float *row0 = &m_table[k * span], *row1 = &m_table[(k + 1) * span];
        for (int c = 0; c < m_channels; ++c) {
            float sum = 0;
            for (int m = 0; m < span; ++m)
                sum += m_buffer[(index + half - m) * m_channels + c] * (row0[m] + blend * (row1[m] - row0[m]));
            out.push_back(sum);
        }
        m_position += step;
    }
    const long drop = long(std::floor(m_position)) - half + 1;
    if (drop > 0) {
        const long erase = std::min(drop, available);
        m_buffer.erase(m_buffer.begin(), m_buffer.begin() + erase * m_channels);
        m_position -= erase;
    }
}

Biquad Biquad::lowpass(double rate, double cutoff, double q) {
    const double w = 2 * pi * std::clamp(cutoff, 1.0, rate * 0.49) / rate, c = std::cos(w), alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
    Biquad f;
    f.b0 = float((1 - c) / 2 / a0); f.b1 = float((1 - c) / a0); f.b2 = f.b0;
    f.a1 = float(-2 * c / a0); f.a2 = float((1 - alpha) / a0);
    return f;
}
Biquad Biquad::highpass(double rate, double cutoff, double q) {
    const double w = 2 * pi * std::clamp(cutoff, 1.0, rate * 0.49) / rate, c = std::cos(w), alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
    Biquad f;
    f.b0 = float((1 + c) / 2 / a0); f.b1 = float(-(1 + c) / a0); f.b2 = f.b0;
    f.a1 = float(-2 * c / a0); f.a2 = float((1 - alpha) / a0);
    return f;
}

double noiseFloor(const QVector<float> &bins) {
    if (bins.isEmpty()) return -120;
    auto sorted = bins;
    const int index = int(sorted.size() * 3 / 10);
    std::nth_element(sorted.begin(), sorted.begin() + index, sorted.end());
    return sorted[index];
}
QVector<DetectedSignal> detectSignals(const QVector<float> &bins, double centerHz, double sampleRate, double thresholdDb, int maxSignals) {
    QVector<DetectedSignal> found;
    const int n = int(bins.size());
    if (n < 64 || sampleRate <= 0) return found;
    const double floor = noiseFloor(bins), binHz = sampleRate / n, limit = floor + thresholdDb;
    const int edge = std::max(2, n / 50), dc = std::max(2, n / 512), gap = std::max(2, n / 400);
    auto usable = [&](int i) { return i >= edge && i < n - edge && std::abs(i - n / 2) > dc; };
    int start = -1, last = -1;
    auto close = [&] {
        if (start < 0) return;
        double weight = 0, moment = 0, peak = -200;
        for (int i = start; i <= last; ++i) {
            const double linear = std::pow(10.0, bins[i] / 10.0);
            weight += linear; moment += linear * i; peak = std::max<double>(peak, bins[i]);
        }
        const double centre = weight > 0 ? moment / weight : (start + last) / 2.0;
        found.append({centerHz + (centre - n / 2.0) * binHz, (last - start + 1) * binHz, peak, peak - floor});
        start = -1;
    };
    for (int i = 0; i < n; ++i) {
        // The DC notch must not split a carrier into two reports, so it only
        // pauses the run instead of ending it.
        if (!usable(i)) { if (i < edge || i >= n - edge) close(); continue; }
        if (bins[i] > limit) {
            if (start >= 0 && i - last > gap) close();
            if (start < 0) start = i;
            last = i;
        }
    }
    close();
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.peakDb > b.peakDb; });
    if (found.size() > maxSignals) found.resize(maxSignals);
    return found;
}
}
