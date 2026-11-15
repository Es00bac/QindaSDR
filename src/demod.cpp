// SPDX-License-Identifier: LGPL-3.0-or-later
#include "demod.h"
#include <QString>
#include <algorithm>
#include <cmath>
#include <numbers>
namespace Sdr {
namespace { constexpr double pi = std::numbers::pi; }

Mode modeFromName(const QString &name) {
    const auto n = name.toLower();
    if (n == "wfm" || n == "fm") return Mode::Wfm;
    if (n == "nfm") return Mode::Nfm;
    if (n == "am") return Mode::Am;
    if (n == "usb") return Mode::Usb;
    if (n == "lsb") return Mode::Lsb;
    if (n == "cw") return Mode::Cw;
    return Mode::Off;
}
QString modeName(Mode mode) {
    switch (mode) {
    case Mode::Wfm: return "wfm";
    case Mode::Nfm: return "nfm";
    case Mode::Am: return "am";
    case Mode::Usb: return "usb";
    case Mode::Lsb: return "lsb";
    case Mode::Cw: return "cw";
    default: return "off";
    }
}
double defaultBandwidth(Mode mode) {
    switch (mode) {
    case Mode::Wfm: return 200000;
    case Mode::Nfm: return 12500;
    case Mode::Am: return 8000;
    case Mode::Usb: case Mode::Lsb: return 2700;
    case Mode::Cw: return 500;
    default: return 0;
    }
}
std::pair<double, double> bandwidthLimits(Mode mode) {
    switch (mode) {
    case Mode::Wfm: return {60000, 250000};
    case Mode::Nfm: return {5000, 50000};
    case Mode::Am: return {2000, 20000};
    case Mode::Usb: case Mode::Lsb: return {1200, 4500};
    case Mode::Cw: return {100, 1500};
    default: return {0, 0};
    }
}

void Demodulator::configure(const DemodConfig &config) {
    m_config = config;
    m_power = 0; m_powerCount = 0;
    m_stereoLocked = false; m_lockCount = 0;
    m_previous = {1, 0}; m_pilot = {1, 0}; m_pilotEstimate = {}; m_weaver = {1, 0};
    m_deemphState[0] = m_deemphState[1] = 0; m_carrier = 0; m_agc = 0;
    if (config.mode == Mode::Off || config.inputRate <= 0) { m_ifRate = 0; return; }
    const auto limits = bandwidthLimits(config.mode);
    const Mode mode = config.mode;
    const double target = mode == Mode::Wfm ? 250000 : mode == Mode::Nfm || mode == Mode::Am ? 64000 : 16000;
    int decim = std::max(1, int(std::floor(config.inputRate / target + 0.5)));
    double bandwidth = std::clamp(config.bandwidthHz, limits.first, limits.second);
    while (decim > 1 && config.inputRate / decim < bandwidth * 1.15) --decim;
    m_ifRate = config.inputRate / decim;
    bandwidth = std::min(bandwidth, m_ifRate * 0.9);
    m_config.bandwidthHz = bandwidth;
    const double half = bandwidth / 2;
    // Stage one only has to keep aliases out of the channel itself; the
    // channel filter at the lower rate sets the actual selectivity.
    if (decim > 1) {
        const double pass = half / config.inputRate, stop = (m_ifRate - half) / config.inputRate;
        m_channelizer.configure(designLowpass((pass + stop) / 2, stop - pass, 70), decim);
    } else m_channelizer.configure({1.0f}, 1);
    const double edge = std::min(0.2 * bandwidth, 2 * (m_ifRate / 2 - half) * 0.9) / m_ifRate;
    m_channelFilter.configure(designLowpass(half / m_ifRate, std::max(edge, 0.002), 60, 1023), 1);
    setOffset(config.offsetHz);
    for (auto &f : m_lowpass) f = Biquad{};
    for (auto &f : m_highpass) f = Biquad{};
    if (mode == Mode::Wfm) {
        m_fmGain = m_ifRate / (2 * pi * 75000);
        m_pilotStep = std::polar(1.0f, float(2 * pi * 19000 / m_ifRate));
        const int audioDecim = std::max(1, int(m_ifRate / 60000 + 0.01));
        const auto taps = designLowpass(17000 / m_ifRate, 4000 / m_ifRate, 60);
        m_sumFilter.configure(taps, audioDecim);
        m_diffFilter.configure(taps, audioDecim);
        m_resampler.configure(m_ifRate / audioDecim, audioRate, 2);
        const int rdsDecim = std::max(1, int(std::lround(m_ifRate / 19000)));
        m_rdsRate = m_ifRate / rdsDecim;
        // RDS occupies +-2.4 kHz around 57 kHz; the stereo difference signal
        // reaches 53 kHz, only 4 kHz away, so this filter has to be steep.
        m_rdsFilter.configure(designLowpass(2400 / m_ifRate, 1600 / m_ifRate, 60), rdsDecim);
        m_deemphasis = config.deemphasisUs > 0 ? 1 - std::exp(-1 / (audioRate * config.deemphasisUs * 1e-6)) : 1;
        return;
    }
    m_resampler.configure(m_ifRate, audioRate, 1);
    m_deemphasis = 1;
    if (mode == Mode::Nfm) {
        // Peak deviation is roughly a fifth of the channel width (2.5 kHz in
        // 12.5 kHz channels, 5 kHz in 25 kHz channels).
        m_fmGain = m_ifRate / (2 * pi * std::clamp(bandwidth * 0.2, 1500.0, 8000.0));
        const double top = config.voiceFilter ? 3400 : std::min(half, 12000.0);
        m_lowpass[0] = Biquad::lowpass(audioRate, top, 0.54);
        m_lowpass[1] = Biquad::lowpass(audioRate, top, 1.31);
        m_highpass[0] = Biquad::highpass(audioRate, config.voiceFilter ? 250 : 30);
        if (config.voiceFilter) m_deemphasis = 1 - std::exp(-1 / (audioRate * 530e-6));
    } else if (mode == Mode::Am) {
        const double top = std::min(half, config.voiceFilter ? 5000.0 : 10000.0);
        m_lowpass[0] = Biquad::lowpass(audioRate, top, 0.54);
        m_lowpass[1] = Biquad::lowpass(audioRate, top, 1.31);
        m_highpass[0] = Biquad::highpass(audioRate, 80);
    } else {
        const double centre = mode == Mode::Cw ? config.cwPitchHz : 100 + half;
        m_weaverStep = std::polar(1.0f, float((mode == Mode::Lsb ? -1 : 1) * 2 * pi * centre / m_ifRate));
        m_lowpass[0] = Biquad::lowpass(audioRate, std::min(centre + half + 300, 7000.0), 0.7071);
        m_highpass[0] = Biquad::highpass(audioRate, 60);
    }
}
void Demodulator::setOffset(double hz) {
    m_config.offsetHz = hz;
    double shift = 0;
    const double half = m_config.bandwidthHz / 2;
    // Single sideband uses the Weaver method: centre the wanted sideband on
    // zero, low-pass it, then shift it back up to audio. CW keeps the carrier
    // on the dial and only the audio shift supplies the pitch.
    if (m_config.mode == Mode::Usb) shift = 100 + half;
    else if (m_config.mode == Mode::Lsb) shift = -(100 + half);
    if (m_config.inputRate > 0) m_channelizer.setMix((hz + shift) / m_config.inputRate);
}
double Demodulator::takeChannelPower() {
    const double value = m_powerCount ? m_power / m_powerCount : 0;
    m_power = 0; m_powerCount = 0;
    return value;
}
void Demodulator::process(const cf *in, size_t count, std::vector<float> &audio) {
    if (m_config.mode == Mode::Off || m_ifRate <= 0 || !count) return;
    m_if.clear();
    m_channelizer.process(in, count, m_if);
    m_filtered.clear();
    m_channelFilter.process(m_if.data(), m_if.size(), m_filtered);
    double power = 0;
    for (const cf &v : m_filtered) power += std::norm(v);
    m_power += power; m_powerCount += m_filtered.size();
    if (m_filtered.empty()) return;
    if (m_config.mode == Mode::Wfm) demodWfm(audio); else demodNarrow(audio);
}
void Demodulator::demodWfm(std::vector<float> &audio) {
    const size_t n = m_filtered.size();
    m_mpx.resize(n); m_pilotPhase.resize(n); m_diffIn.resize(n);
    cf previous = m_previous, phase = m_pilot;
    double energy = 0;
    cf pilot{};
    for (size_t i = 0; i < n; ++i) {
        const cf d = m_filtered[i] * std::conj(previous);
        previous = m_filtered[i];
        const float v = std::atan2(d.imag(), d.real()) * float(m_fmGain);
        m_mpx[i] = v;
        m_pilotPhase[i] = phase;
        pilot += v * std::conj(phase);
        energy += double(v) * v;
        phase *= m_pilotStep;
    }
    m_previous = previous;
    m_pilot = phase / std::abs(phase);
    const float blend = float(std::min(1.0, n / (m_ifRate * 0.05)));
    m_pilotEstimate += (pilot / float(n) - m_pilotEstimate) * blend;
    const double strength = std::norm(m_pilotEstimate);
    // A 19 kHz pilot at 8-10 % of deviation gives |estimate| near 0.045. It
    // must also stand clear of the discriminator noise before stereo engages.
    const bool present = m_ifRate >= 120000 && strength > 1e-4 && strength > 0.004 * energy / n;
    m_lockCount = std::clamp(m_lockCount + (present ? 1 : -1), 0, 40);
    if (m_lockCount >= 30) m_stereoLocked = true; else if (m_lockCount <= 5) m_stereoLocked = false;
    const bool stereo = m_stereoLocked && m_config.stereo;
    const float magnitude = std::abs(m_pilotEstimate);
    const cf unit = magnitude > 1e-9f ? m_pilotEstimate / magnitude : cf{1, 0};
    const cf doubled = unit * unit;
    // Pilot sin(p) mixes to -j/2*exp(j*theta), so the 38 kHz carrier sin(2p)
    // equals -Im(phase^2 * unit^2).
    for (size_t i = 0; i < n; ++i)
        m_diffIn[i] = stereo ? m_mpx[i] * -2.0f * (m_pilotPhase[i] * m_pilotPhase[i] * doubled).imag() : 0.0f;
    m_sum.clear(); m_diff.clear();
    m_sumFilter.process(m_mpx.data(), n, m_sum);
    m_diffFilter.process(m_diffIn.data(), n, m_diff);
    m_stage.clear();
    for (size_t i = 0; i < m_sum.size(); ++i) {
        const float difference = i < m_diff.size() ? m_diff[i] : 0.0f;
        m_stage.push_back(m_sum[i] + difference);
        m_stage.push_back(m_sum[i] - difference);
    }
    m_mono.clear();
    m_resampler.process(m_stage.data(), m_stage.size() / 2, m_mono);
    const float alpha = float(m_deemphasis);
    for (size_t i = 0; i + 1 < m_mono.size(); i += 2)
        for (int c = 0; c < 2; ++c) {
            m_deemphState[c] += (m_mono[i + c] - m_deemphState[c]) * alpha;
            audio.push_back(std::clamp(m_deemphState[c], -1.0f, 1.0f));
        }
    if (rdsTap && m_ifRate >= 130000) {
        m_rdsIn.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const cf p = m_pilotPhase[i];
            m_rdsIn[i] = m_mpx[i] * std::conj(p * p * p);
        }
        m_rdsOut.clear();
        m_rdsFilter.process(m_rdsIn.data(), n, m_rdsOut);
        if (!m_rdsOut.empty()) rdsTap(m_rdsOut.data(), m_rdsOut.size(), m_rdsRate);
    }
}
void Demodulator::demodNarrow(std::vector<float> &audio) {
    const size_t n = m_filtered.size();
    m_mpx.resize(n);
    const Mode mode = m_config.mode;
    if (mode == Mode::Nfm) {
        cf previous = m_previous;
        for (size_t i = 0; i < n; ++i) {
            const cf d = m_filtered[i] * std::conj(previous);
            previous = m_filtered[i];
            m_mpx[i] = std::atan2(d.imag(), d.real()) * float(m_fmGain);
        }
        m_previous = previous;
    } else if (mode == Mode::Am) {
        const float track = float(1 / (0.05 * m_ifRate));
        for (size_t i = 0; i < n; ++i) {
            const float magnitude = std::abs(m_filtered[i]);
            m_carrier += (magnitude - m_carrier) * track;
            m_mpx[i] = (magnitude - m_carrier) / std::max(m_carrier, 1e-4f);
        }
    } else {
        const float release = float(std::exp(-1 / (0.5 * m_ifRate)));
        cf shift = m_weaver;
        for (size_t i = 0; i < n; ++i) {
            const float v = (m_filtered[i] * shift).real();
            shift *= m_weaverStep;
            m_agc = std::max(std::abs(v), m_agc * release);
            m_mpx[i] = v * std::min(10000.0f, 0.4f / std::max(m_agc, 1e-6f));
        }
        m_weaver = shift / std::abs(shift);
    }
    m_stage.clear();
    m_resampler.process(m_mpx.data(), n, m_stage);
    if (dataTap && mode == Mode::Nfm && !m_stage.empty()) dataTap(m_stage.data(), m_stage.size());
    const float alpha = float(m_deemphasis), makeup = alpha < 1 ? 3.0f : 1.0f;
    for (float v : m_stage) {
        if (alpha < 1) { m_deemphState[0] += (v - m_deemphState[0]) * alpha; v = m_deemphState[0] * makeup; }
        v = m_highpass[0].process(m_lowpass[1].process(m_lowpass[0].process(v)));
        v = std::clamp(v, -1.0f, 1.0f);
        audio.push_back(v);
        audio.push_back(v);
    }
}
}
