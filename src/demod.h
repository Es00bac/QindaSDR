// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "radio_dsp.h"
#include <QString>
#include <functional>
#include <utility>
namespace Sdr {
enum class Mode { Off, Wfm, Nfm, Am, Usb, Lsb, Cw };
Mode modeFromName(const QString &name);
QString modeName(Mode mode);
double defaultBandwidth(Mode mode);
// Narrowest and widest channel filter each mode accepts, in Hz.
std::pair<double, double> bandwidthLimits(Mode mode);

struct DemodConfig {
    Mode mode = Mode::Off;
    double inputRate = 2048000;   // complex samples per second
    double offsetHz = 0;          // tuned carrier relative to the capture centre
    double bandwidthHz = 200000;
    int deemphasisUs = 75;        // broadcast FM time constant; 0 disables
    bool stereo = true;
    bool voiceFilter = true;      // narrow FM / AM speech shaping
    double cwPitchHz = 700;
    bool operator==(const DemodConfig &) const = default;
};

// One tuned channel: mixer, channel filter, demodulator and 48 kHz stereo
// audio. Squelch is decided by the caller from channelPower().
class Demodulator {
public:
    static constexpr double audioRate = 48000;
    void configure(const DemodConfig &config);
    const DemodConfig &config() const { return m_config; }
    void setOffset(double hz);
    void setAudioTrim(double ratio) { m_resampler.setTrim(ratio); }
    // Appends interleaved stereo float frames at 48 kHz.
    void process(const cf *in, size_t count, std::vector<float> &audio);
    // Mean power of the filtered channel since the last call, linear full scale.
    double takeChannelPower();
    bool stereoLocked() const { return m_stereoLocked; }
    double ifRate() const { return m_ifRate; }
    // Complex baseband centred on the 57 kHz RDS subcarrier (broadcast FM only).
    std::function<void(const cf *, size_t, double rate)> rdsTap;
    // Unfiltered mono discriminator audio at 48 kHz for data decoders (narrow FM).
    std::function<void(const float *, size_t)> dataTap;
private:
    void demodWfm(std::vector<float> &audio);
    void demodNarrow(std::vector<float> &audio);
    DemodConfig m_config;
    FirDecimator m_channelizer, m_channelFilter, m_rdsFilter;
    RealFirDecimator m_sumFilter, m_diffFilter;
    Resampler m_resampler;
    Biquad m_lowpass[2], m_highpass[2];
    std::vector<cf> m_if, m_filtered, m_pilotPhase, m_rdsIn, m_rdsOut;
    std::vector<float> m_mpx, m_diffIn, m_sum, m_diff, m_stage, m_mono;
    cf m_previous{1, 0}, m_pilot{1, 0}, m_pilotStep{1, 0}, m_pilotEstimate{}, m_weaver{1, 0}, m_weaverStep{1, 0};
    double m_ifRate = 0, m_power = 0, m_fmGain = 1, m_deemphasis = 0, m_rdsRate = 0;
    size_t m_powerCount = 0;
    float m_deemphState[2] = {0, 0}, m_carrier = 0, m_agc = 0;
    int m_lockCount = 0;
    bool m_stereoLocked = false;
};
}
