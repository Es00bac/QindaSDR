// SPDX-License-Identifier: LGPL-3.0-or-later
// Synthetic, clearly artificial test signals exercise the receive chain end
// to end: modulated I/Q in, audio and decoded data out. No radio is opened.
#include "radio_dsp.h"
#include "demod.h"
#include "rds.h"
#include "packet_decoders.h"
#include <QCoreApplication>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
using Sdr::cf;
namespace {
constexpr double pi = std::numbers::pi;
int failures = 0;
void require(bool ok, const char *message) { if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); } }

// Quantizes to the RTL-SDR's unsigned 8-bit format and back, with noise.
std::vector<cf> throughRadio(const std::vector<cf> &clean, double noise = 0.004) {
    std::mt19937 rng(12345);
    std::normal_distribution<float> gauss(0, float(noise));
    std::vector<uint8_t> raw(clean.size() * 2);
    for (size_t i = 0; i < clean.size(); ++i) {
        raw[2 * i] = uint8_t(std::clamp(std::lround(127.5 + 127.5 * (clean[i].real() + gauss(rng))), 0L, 255L));
        raw[2 * i + 1] = uint8_t(std::clamp(std::lround(127.5 + 127.5 * (clean[i].imag() + gauss(rng))), 0L, 255L));
    }
    std::vector<cf> out(clean.size());
    Sdr::convertCu8(raw.data(), clean.size(), out.data());
    return out;
}
// message is in units of peak deviation (+-1 = +-deviation).
std::vector<cf> fmModulate(const std::vector<float> &message, double rate, double deviation, double offset, float amplitude = 0.5f) {
    std::vector<cf> out(message.size());
    double phase = 0;
    for (size_t i = 0; i < message.size(); ++i) {
        phase += 2 * pi * (offset + deviation * message[i]) / rate;
        out[i] = std::polar(amplitude, float(phase));
        if (phase > 1e6) phase = std::fmod(phase, 2 * pi);
    }
    return out;
}
std::vector<float> demodulate(Sdr::Demodulator &demod, const std::vector<cf> &iq, size_t chunk = 8192) {
    std::vector<float> audio;
    for (size_t at = 0; at < iq.size(); at += chunk) demod.process(iq.data() + at, std::min(chunk, iq.size() - at), audio);
    return audio;
}
// Amplitude of a tone in one channel of interleaved stereo, ignoring the first `skip` frames.
double toneAmplitude(const std::vector<float> &stereo, int channel, double hz, size_t skip) {
    std::complex<double> sum{};
    size_t count = 0;
    for (size_t frame = skip; frame * 2 + 1 < stereo.size(); ++frame, ++count)
        sum += double(stereo[frame * 2 + channel]) * std::polar(1.0, -2 * pi * hz * double(frame) / 48000);
    return count ? 2 * std::abs(sum) / count : 0;
}
double rms(const std::vector<float> &stereo, int channel, size_t skip) {
    double sum = 0; size_t count = 0;
    for (size_t frame = skip; frame * 2 + 1 < stereo.size(); ++frame, ++count) sum += double(stereo[frame * 2 + channel]) * stereo[frame * 2 + channel];
    return count ? std::sqrt(sum / count) : 0;
}
double response(const std::vector<float> &taps, double frequency) {
    std::complex<double> sum{};
    for (size_t k = 0; k < taps.size(); ++k) sum += double(taps[k]) * std::polar(1.0, -2 * pi * frequency * double(k));
    return 20 * std::log10(std::max(1e-12, std::abs(sum)));
}
std::vector<float> fskAudio(const std::vector<bool> &bits, double baud, double trueHz, double falseHz, double lead = 0.05) {
    std::vector<float> audio(size_t(lead * 48000), 0.0f);
    double phase = 0, position = 0;
    const double perBit = 48000 / baud;
    for (const bool bit : bits) {
        position += perBit;
        while (double(audio.size()) - lead * 48000 < position) {
            phase += 2 * pi * (bit ? trueHz : falseHz) / 48000;
            audio.push_back(float(0.6 * std::sin(phase)));
        }
    }
    audio.resize(audio.size() + 4800, 0.0f);
    return audio;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // --- spectrum analyzer: frequency sense, normalization, every window -------
    for (const auto window : {Sdr::Window::Hann, Sdr::Window::BlackmanHarris, Sdr::Window::Rectangular}) {
        Sdr::SpectrumAnalyzer analyzer;
        analyzer.configure(4096, window);
        std::vector<cf> tone(4096 * 8);
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = std::polar(0.5f, float(2 * pi * 213 * double(i) / 4096));
        analyzer.feed(tone.data(), tone.size());
        require(analyzer.pending() == 8, "analyzer consumes whole frames");
        const auto bins = analyzer.take();
        const int peak = int(std::max_element(bins.begin(), bins.end()) - bins.begin());
        require(peak == 4096 / 2 + 213, "positive complex tone lands above centre");
        require(std::abs(bins[peak] - 20 * std::log10(0.5)) < 0.05, "tone reads its amplitude in dBFS for every window");
        require(analyzer.take().isEmpty(), "no spectrum without new samples");
    }
    {
        Sdr::SpectrumAnalyzer analyzer;
        analyzer.configure(1000, Sdr::Window::Hann);
        require(analyzer.fftSize() == 1024, "FFT size rounds up to a power of two");
        std::vector<cf> dc(1024, cf{0.25f, -0.1f});
        analyzer.feed(dc.data(), dc.size());
        const auto bins = analyzer.take();
        require(*std::max_element(bins.begin(), bins.end()) < -100, "constant offset is removed, not shown as a carrier");
    }
    // --- filter design ---------------------------------------------------------
    {
        const auto taps = Sdr::designLowpass(0.1, 0.04, 60);
        require(taps.size() % 2 == 1, "odd-length linear-phase filter");
        require(std::abs(response(taps, 0)) < 0.01, "unity gain at DC");
        require(std::abs(response(taps, 0.07)) < 0.1, "flat passband");
        require(response(taps, 0.125) < -55 && response(taps, 0.3) < -55, "stopband attenuation");
    }
    // --- resampler ---------------------------------------------------------------
    {
        Sdr::Resampler resampler;
        resampler.configure(64000, 48000, 2);
        std::vector<float> in(64000 * 2), out;
        for (size_t i = 0; i < 64000; ++i) { in[2 * i] = float(0.5 * std::sin(2 * pi * 1000 * double(i) / 64000)); in[2 * i + 1] = 0; }
        resampler.process(in.data(), 64000, out);
        require(std::abs(long(out.size() / 2) - 48000) < 40, "resampler output rate");
        require(std::abs(toneAmplitude(out, 0, 1000, 2000) - 0.5) < 0.01, "resampler preserves tone amplitude and frequency");
        require(rms(out, 1, 2000) < 1e-4, "resampler keeps channels separate");
    }
    // --- narrow FM at a non-integer rate ratio ----------------------------------
    {
        const double rate = 2400000, offset = 310000;
        std::vector<float> message(size_t(rate * 0.6));
        for (size_t i = 0; i < message.size(); ++i) message[i] = float(std::sin(2 * pi * 1000 * double(i) / rate));
        const auto iq = throughRadio(fmModulate(message, rate, 1250, offset));
        Sdr::Demodulator demod;
        Sdr::DemodConfig config;
        config.mode = Sdr::Mode::Nfm; config.inputRate = rate; config.offsetHz = offset; config.bandwidthHz = 12500; config.voiceFilter = false;
        demod.configure(config);
        const auto audio = demodulate(demod, iq);
        require(std::abs(long(audio.size() / 2) - long(0.6 * 48000)) < 400, "narrow FM audio is 48 kHz");
        require(std::abs(toneAmplitude(audio, 0, 1000, 9600) - 0.5) < 0.03, "narrow FM recovers tone at half deviation");
        require(std::abs(toneAmplitude(audio, 1, 1000, 9600) - toneAmplitude(audio, 0, 1000, 9600)) < 1e-6, "mono audio on both channels");
        const double power = demod.takeChannelPower();
        require(std::abs(10 * std::log10(power) - 20 * std::log10(0.5)) < 0.5, "channel power is the carrier level in dBFS");
        // The same carrier 60 kHz off tune must be rejected by the channel filter.
        config.offsetHz = offset + 60000;
        demod.configure(config);
        demodulate(demod, iq);
        require(10 * std::log10(std::max(1e-12, demod.takeChannelPower())) < -55, "adjacent signal rejected by channel filter");
    }
    // --- broadcast FM, mono then stereo -----------------------------------------
    {
        const double rate = 2048000, offset = -250000;
        std::vector<float> message(size_t(rate * 0.5));
        for (size_t i = 0; i < message.size(); ++i) message[i] = float(0.5 * std::sin(2 * pi * 1000 * double(i) / rate));
        Sdr::Demodulator demod;
        Sdr::DemodConfig config;
        config.mode = Sdr::Mode::Wfm; config.inputRate = rate; config.offsetHz = offset; config.bandwidthHz = 200000;
        demod.configure(config);
        auto audio = demodulate(demod, throughRadio(fmModulate(message, rate, 75000, offset)));
        const double deemphasis = 1 / std::sqrt(1 + std::pow(2 * pi * 1000 * 75e-6, 2));
        require(std::abs(toneAmplitude(audio, 0, 1000, 9600) - 0.5 * deemphasis) < 0.02, "broadcast FM level with 75 us de-emphasis");
        require(!demod.stereoLocked(), "no pilot means no stereo indication");
        // Left-only programme: 0.45(L+R) + 0.1 pilot + 0.45(L-R) on 38 kHz.
        for (size_t i = 0; i < message.size(); ++i) {
            const double t = double(i) / rate, left = 0.8 * std::sin(2 * pi * 1000 * t), p = 2 * pi * 19000 * t + 0.7;
            message[i] = float(0.45 * left + 0.1 * std::sin(p) + 0.45 * left * std::sin(2 * p));
        }
        demod.configure(config);
        audio = demodulate(demod, throughRadio(fmModulate(message, rate, 75000, offset)));
        require(demod.stereoLocked(), "19 kHz pilot detected");
        const double left = toneAmplitude(audio, 0, 1000, 12000), right = toneAmplitude(audio, 1, 1000, 12000);
        require(std::abs(left - 0.9 * 0.8 * deemphasis) < 0.04, "stereo left channel level");
        require(right < left * 0.05, "stereo separation better than 26 dB");
        config.stereo = false;
        demod.configure(config);
        audio = demodulate(demod, throughRadio(fmModulate(message, rate, 75000, offset)));
        require(std::abs(toneAmplitude(audio, 0, 1000, 12000) - toneAmplitude(audio, 1, 1000, 12000)) < 1e-6, "forced mono ignores the pilot");
    }
    // --- AM ---------------------------------------------------------------------
    {
        const double rate = 2048000, offset = 180000;
        std::vector<cf> iq(size_t(rate * 0.5));
        for (size_t i = 0; i < iq.size(); ++i) {
            const double t = double(i) / rate;
            iq[i] = std::polar(float(0.3 * (1 + 0.8 * std::sin(2 * pi * 1000 * t))), float(2 * pi * offset * t));
        }
        Sdr::Demodulator demod;
        Sdr::DemodConfig config;
        config.mode = Sdr::Mode::Am; config.inputRate = rate; config.offsetHz = offset; config.bandwidthHz = 8000;
        demod.configure(config);
        const auto audio = demodulate(demod, throughRadio(iq));
        require(std::abs(toneAmplitude(audio, 0, 1000, 12000) - 0.8) < 0.06, "AM audio equals modulation depth");
    }
    // --- single sideband --------------------------------------------------------
    {
        const double rate = 1024000, dial = -90000;
        std::vector<cf> iq(size_t(rate * 0.6));
        for (size_t i = 0; i < iq.size(); ++i) iq[i] = std::polar(0.2f, float(2 * pi * (dial + 1500) * double(i) / rate));
        const auto radio = throughRadio(iq);
        Sdr::Demodulator demod;
        Sdr::DemodConfig config;
        config.mode = Sdr::Mode::Usb; config.inputRate = rate; config.offsetHz = dial; config.bandwidthHz = 2700;
        demod.configure(config);
        auto audio = demodulate(demod, radio);
        const double upper = toneAmplitude(audio, 0, 1500, 14400);
        require(upper > 0.2, "upper sideband tone appears at its audio pitch");
        config.mode = Sdr::Mode::Lsb;
        demod.configure(config);
        audio = demodulate(demod, radio);
        // The AGC raises whatever is left, so compare against the noise it amplified.
        require(toneAmplitude(audio, 0, 1500, 14400) < 0.1 * rms(audio, 0, 14400) + 0.02, "opposite sideband is suppressed");
        config.mode = Sdr::Mode::Cw; config.bandwidthHz = 500; config.cwPitchHz = 700;
        demod.configure(config);
        std::vector<cf> carrier(iq.size());
        for (size_t i = 0; i < carrier.size(); ++i) carrier[i] = std::polar(0.2f, float(2 * pi * dial * double(i) / rate));
        audio = demodulate(demod, throughRadio(carrier));
        require(toneAmplitude(audio, 0, 700, 14400) > 0.2, "CW carrier on the dial frequency sounds at the pitch");
    }
    // --- RDS: blocks, groups, then a complete synthetic broadcast --------------
    {
        const quint16 programId = 0x3C25;   // not named pi: that is the circle constant here
        require(Rds::callSign(programId) == "KQSR" && Rds::callSign(0x54A8) == "WAAA" && Rds::callSign(0x0123).isEmpty(), "RBDS call letters");
        for (int type = 0; type < 5; ++type) {
            const quint32 block = Rds::encodeBlock(0xBEEF, type);
            require(Rds::blockType(block) == type, "checkword identifies each offset");
            require(Rds::blockType(block ^ 0x40) != type, "single bit error is detected");
        }
        // 0A carries the station name, 2A the radio text.
        const QByteArray name = "QINDA FM", text = "ctest synthetic broadcast, not a real station\r";
        std::vector<quint32> blocks;
        auto group = [&](quint16 b, quint16 c, quint16 d) {
            blocks.push_back(Rds::encodeBlock(programId, 0)); blocks.push_back(Rds::encodeBlock(b, 1));
            blocks.push_back(Rds::encodeBlock(c, 2)); blocks.push_back(Rds::encodeBlock(d, 3));
        };
        const quint16 pty = 15 << 5;
        for (int repeat = 0; repeat < 2; ++repeat) {
            for (int s = 0; s < 4; ++s) group(quint16(pty | s), 0xE0E0, quint16((quint8(name[2 * s]) << 8) | quint8(name[2 * s + 1])));
            for (int s = 0; s * 4 < text.size(); ++s) {
                auto ch = [&](int i) { return quint8(i < text.size() ? text[i] : ' '); };
                group(quint16((2 << 12) | pty | s), quint16((ch(4 * s) << 8) | ch(4 * s + 1)), quint16((ch(4 * s + 2) << 8) | ch(4 * s + 3)));
            }
        }
        std::vector<bool> bits;
        for (const quint32 block : blocks) for (int i = 25; i >= 0; --i) bits.push_back((block >> i) & 1);
        Rds::GroupParser parser;
        parser.reset();
        for (size_t i = 0; i < blocks.size(); ++i) parser.block(quint16(blocks[i] >> 10), int(i % 4), true);
        require(parser.station().name == "QINDA FM" && parser.station().text.startsWith("ctest synthetic"), "group parser assembles name and text");
        require(parser.station().programType == 15 && Rds::programType(15, true) == "Classical", "programme type");
        {
            // A station alternating two texts, with one block lost in the middle:
            // only complete names may ever be shown.
            Rds::GroupParser alternating;
            alternating.reset();
            const QByteArray texts[2] = {"KTEST FM", "  99.9  "};
            QStringList shown;
            for (int pass = 0; pass < 12; ++pass)
                for (int s = 0; s < 4; ++s) {
                    const QByteArray &t = texts[pass % 2];
                    alternating.block(programId, 0, true);
                    alternating.block(quint16(pty | s), 1, true);
                    alternating.block(0xE0E0, 2, true);
                    alternating.block(quint16((quint8(t[2 * s]) << 8) | quint8(t[2 * s + 1])), 3, !(pass == 5 && s == 2));
                    if (shown.isEmpty() || shown.last() != alternating.station().name) shown << alternating.station().name;
                }
            bool whole = true;
            for (const auto &name : shown) whole = whole && (name.isEmpty() || name == "KTEST FM" || name == "99.9");
            require(whole && shown.contains("KTEST FM") && shown.contains("99.9"), "alternating station names are never shown mixed");
        }
        // Differential + biphase encoding on a 57 kHz subcarrier, 4 % injection.
        const double rate = 1024000, offset = 120000;
        const size_t samples = size_t(bits.size() / Rds::bitRate * rate);
        std::vector<bool> encoded(bits.size());
        bool state = false;
        for (size_t i = 0; i < bits.size(); ++i) { state = state != bits[i]; encoded[i] = state; }
        std::vector<float> message(samples);
        for (size_t i = 0; i < samples; ++i) {
            const double t = double(i) / rate, bitTime = t * Rds::bitRate;
            const size_t index = std::min(size_t(bitTime), encoded.size() - 1);
            const double symbol = (encoded[index] ? 1 : -1) * std::sin(2 * pi * (bitTime - double(index)));
            const double p = 2 * pi * 19000 * t;
            message[i] = float(0.4 * std::sin(2 * pi * 440 * t) + 0.09 * std::sin(p) + 0.04 * symbol * std::cos(3 * p + 0.4));
        }
        Sdr::Demodulator demod;
        Sdr::DemodConfig config;
        config.mode = Sdr::Mode::Wfm; config.inputRate = rate; config.offsetHz = offset; config.bandwidthHz = 200000;
        demod.configure(config);
        Rds::Decoder decoder;
        decoder.reset();
        demod.rdsTap = [&](const cf *data, size_t count, double r) { decoder.process(data, count, r); };
        demodulate(demod, throughRadio(fmModulate(message, rate, 75000, offset)));
        const auto &station = decoder.station();
        require(station.havePi && station.pi == programId, "RDS programme identification from modulated I/Q");
        require(station.name == "QINDA FM", "RDS station name from modulated I/Q");
        require(station.text.startsWith("ctest synthetic broadcast"), "RDS radio text from modulated I/Q");
        require(station.blocks > 80 && station.blockErrors * 10 < station.blocks, "RDS block error rate on a clean signal");
        if (failures) std::fprintf(stderr, "  RDS: pi=%04x name='%s' text='%s' blocks=%llu errors=%llu\n", station.pi, qPrintable(station.name),
            qPrintable(station.text), (unsigned long long)station.blocks, (unsigned long long)station.blockErrors);
        // Noise alone must never produce station data.
        Rds::Decoder idle;
        idle.reset();
        std::mt19937 rng(7);
        std::normal_distribution<float> gauss(0, 0.3f);
        std::vector<cf> noise(200000);
        for (auto &v : noise) v = {gauss(rng), gauss(rng)};
        idle.process(noise.data(), noise.size(), 19000);
        require(!idle.station().havePi && idle.station().name.isEmpty(), "noise yields no RDS data");
    }
    // --- AX.25 / APRS -----------------------------------------------------------
    {
        const QByteArray info = "!3948.00N/10505.00W>QindaSDR ctest frame";
        const auto frame = Ax25::encodeUi("N0CALL-9", "APZQDA", {"WIDE1-1", "WIDE2-1"}, info);
        require(Ax25::fcs("123456789") == 0x906e, "X.25 frame check sequence test vector");
        const auto audio = fskAudio(Ax25::toNrziBits(frame), 1200, 1200, 2200);
        Ax25::Decoder decoder;
        auto frames = decoder.process(audio.data(), audio.size());
        require(frames.size() == 1 && frames[0].summary() == "N0CALL-9>APZQDA,WIDE1-1,WIDE2-1:" + QString::fromLatin1(info), "AX.25 frame from Bell 202 audio");
        // One flipped data bit must fail the checksum rather than be reported.
        Ax25::Decoder strict;
        QVector<Ax25::Frame> none;
        auto bitsWithError = Ax25::toNrziBits(frame);
        bitsWithError[400] = !bitsWithError[400];
        for (const bool level : bitsWithError) strict.bit(level, none);
        require(none.isEmpty() && strict.badFrames() >= 1, "corrupt packet is rejected");
        // Through the radio: 3 kHz deviation narrow FM at 2.048 MS/s.
        const double rate = 2048000, offset = 400000;
        std::vector<float> message(size_t(audio.size() * rate / 48000));
        for (size_t i = 0; i < message.size(); ++i) message[i] = audio[std::min(audio.size() - 1, size_t(double(i) * 48000 / rate))] / 0.6f;
        Sdr::Demodulator demod;
        Sdr::DemodConfig config;
        config.mode = Sdr::Mode::Nfm; config.inputRate = rate; config.offsetHz = offset; config.bandwidthHz = 12500;
        demod.configure(config);
        Ax25::Decoder radioDecoder;
        QVector<Ax25::Frame> received;
        demod.dataTap = [&](const float *data, size_t count) { received += radioDecoder.process(data, count); };
        demodulate(demod, throughRadio(fmModulate(message, rate, 3000, offset, 0.3f), 0.01));
        require(received.size() == 1 && received[0].source == "N0CALL-9" && received[0].info == QString::fromLatin1(info), "APRS packet through the FM receive chain");
    }
    // --- NOAA weather radio SAME ------------------------------------------------
    {
        const QString header = "ZCZC-WXR-RWT-008059-008031-008000+0030-3191500-KTEST/WX-";
        Same::Message parsed;
        require(Same::parse(header, parsed) && parsed.event == "RWT" && parsed.eventName == "Required Weekly Test", "SAME event");
        require(parsed.areas.size() == 3 && parsed.areas[0].startsWith("CO county 059") && parsed.areas[2].startsWith("CO statewide"), "SAME area codes");
        require(parsed.duration == "0 h 30 min" && parsed.issued == "day 319 15:00 UTC" && parsed.station == "KTEST/WX", "SAME times and station");
        require(!Same::parse("ZCZC-WXR-RWT-00805+0030-3191500-KTEST/WX-", parsed), "malformed SAME header rejected");
        std::vector<bool> bits;
        for (int burst = 0; burst < 3; ++burst) {
            const auto one = Same::toBits(header);
            bits.insert(bits.end(), one.begin(), one.end());
            bits.insert(bits.end(), 520, false);    // one second of space tone stands in for the pause
        }
        const auto end = Same::toBits("NNNN");
        bits.insert(bits.end(), end.begin(), end.end());
        bits.insert(bits.end(), 100, false);
        const auto audio = fskAudio(bits, 520.83, 2083.3, 1562.5);
        Same::Decoder decoder;
        const auto messages = decoder.process(audio.data(), audio.size());
        require(messages.size() == 2 && messages[0].raw == header && messages[1].endOfMessage, "SAME header decoded once from three bursts, then end of message");
    }
    // --- signal finder ----------------------------------------------------------
    {
        QVector<float> bins(2048, -92.0f);
        for (int i = 0; i < 2048; ++i) bins[i] += float((i * 37 % 11) * 0.3);
        for (int i = 600; i < 800; ++i) bins[i] = -48;     // 200 kHz wide station
        for (int i = 1500; i < 1506; ++i) bins[i] = -60;   // narrow carrier
        bins[1024] = -30;                                    // centre spike must be ignored
        const auto found = Sdr::detectSignals(bins, 100e6, 2048000, 10);
        require(found.size() == 2, "two signals found, DC spike ignored");
        require(found.size() == 2 && std::abs(found[0].centerHz - (100e6 + (699.5 - 1024) * 1000)) < 1500 && std::abs(found[0].bandwidthHz - 200000) < 2000, "wide signal centre and width");
        require(found.size() == 2 && std::abs(found[1].centerHz - (100e6 + (1502.5 - 1024) * 1000)) < 1500 && found[1].snrDb > 25, "narrow signal centre and strength");
        require(Sdr::detectSignals(QVector<float>(2048, -90.0f), 100e6, 2048000).isEmpty(), "flat noise has no signals");
    }
    std::printf("DSP and decoder verification: %s\n", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
