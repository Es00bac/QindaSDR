// SPDX-License-Identifier: LGPL-3.0-or-later
#include "radio_engine.h"
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cmath>
namespace {
qint64 directoryBytes(const QString &path) {
    qint64 total = 0;
    QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) { it.next(); if (!it.fileInfo().isSymLink()) total += it.fileInfo().size(); }
    return total;
}
QString utcNow() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
QByteArray wavHeader(quint32 frames) {
    QByteArray h(44, 0);
    const quint32 dataBytes = frames * 4;
    std::memcpy(h.data(), "RIFF", 4); qToLittleEndian<quint32>(36 + dataBytes, h.data() + 4);
    std::memcpy(h.data() + 8, "WAVEfmt ", 8); qToLittleEndian<quint32>(16, h.data() + 16);
    qToLittleEndian<quint16>(1, h.data() + 20); qToLittleEndian<quint16>(2, h.data() + 22);
    qToLittleEndian<quint32>(48000, h.data() + 24); qToLittleEndian<quint32>(48000 * 4, h.data() + 28);
    qToLittleEndian<quint16>(4, h.data() + 32); qToLittleEndian<quint16>(16, h.data() + 34);
    std::memcpy(h.data() + 36, "data", 4); qToLittleEndian<quint32>(dataBytes, h.data() + 40);
    return h;
}
}

RadioEngine::RadioEngine(AudioRing *audio, QObject *parent) : QObject(parent), m_audio(audio) {
    qRegisterMetaType<EngineConfig>();
    m_analyzer.configure(m_config.fftSize, Sdr::Window::Hann, true);
    m_rds.reset();
    m_demod.rdsTap = [this](const Sdr::cf *data, size_t count, double rate) {
        if (!m_config.decodeRds) return;
        m_rds.process(data, count, rate);
        if (m_rds.takeChanged()) { auto map = m_rds.station().toMap(); map.insert("synced", m_rds.synced()); emit rds(map); }
    };
    m_demod.dataTap = [this](const float *audio48k, size_t count) {
        auto stamp = [this](QVariantMap map) {
            map.insert("time", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
            map.insert("frequency", tunedHz() / 1e6);
            emit decoded(map);
        };
        if (m_config.decodePackets) for (const auto &frame : m_packets.process(audio48k, count)) stamp(frame.toMap());
        if (m_config.decodeSame) for (const auto &message : m_same.process(audio48k, count)) stamp(message.toMap());
    };
}
RadioEngine::~RadioEngine() { finishIq("Application closed"); finishAudio("Application closed"); }

bool RadioEngine::reserve(qsizetype bytes, quint32 sampleRate) {
    const qint64 limit = std::max<qint64>(262144, qint64(sampleRate) * 2);   // one second of 8-bit I/Q
    if (m_pending.load() + bytes > limit) return false;
    m_pending += bytes;
    return true;
}
void RadioEngine::resetStream() {
    m_analyzer.reset();
    m_centerHz = 0; m_rate = 0; m_sinceFrame = 0; m_haveFloor = false; m_open = false; m_gate = 0;
    m_channelDb = -120;
    m_rds.reset(); m_packets.reset(); m_same.reset();
    if (m_audio) m_audio->clear();
    emit rds({});
}
void RadioEngine::reconfigure() {
    auto demod = m_config.demod;
    demod.inputRate = m_rate;
    m_demod.configure(demod);
    m_analyzer.reset();
    m_binHz = m_rate ? double(m_rate) / m_analyzer.fftSize() : 1000;
    m_open = false; m_gate = 0; m_channelDb = -120;
}
void RadioEngine::setConfig(const EngineConfig &config) {
    const EngineConfig old = m_config;
    const double before = tunedHz();
    m_config = config;
    if (old.fftSize != config.fftSize || old.window != config.window || old.removeDc != config.removeDc) {
        m_analyzer.configure(config.fftSize, Sdr::Window(std::clamp(config.window, 0, 2)), config.removeDc);
        m_binHz = m_rate ? double(m_rate) / m_analyzer.fftSize() : 1000;
        m_haveFloor = false;
    }
    auto wanted = config.demod, previous = old.demod;
    wanted.offsetHz = previous.offsetHz = 0;
    wanted.inputRate = previous.inputRate = 0;
    if (!(wanted == previous)) { if (m_rate) reconfigure(); }
    else if (old.demod.offsetHz != config.demod.offsetHz) m_demod.setOffset(config.demod.offsetHz);
    if (std::abs(tunedHz() - before) > 500 || old.demod.mode != config.demod.mode) {
        m_rds.reset(); m_packets.reset(); m_same.reset();
        emit rds({});
    }
}

void RadioEngine::process(const QByteArray &payload, quint64 centerHz, quint32 sampleRate, int format, bool settling) {
    m_pending -= payload.size();
    const size_t count = size_t(payload.size() / 2);
    if (!count || !sampleRate) return;
    if (sampleRate != m_rate || format != m_format) {
        if (m_iqFile.isOpen()) finishIq("Stopped: sample rate changed");
        m_rate = sampleRate; m_format = format;
        reconfigure();
    }
    if (centerHz != m_centerHz) {
        const double before = tunedHz();
        m_centerHz = centerHz;
        m_analyzer.reset(); m_sinceFrame = 0;
        if (std::abs(tunedHz() - before) > 500) { m_rds.reset(); m_packets.reset(); m_same.reset(); emit rds({}); }
        // SigMF describes a retune inside one recording as a new capture segment.
        if (m_iqFile.isOpen()) m_iqCaptures.append(QJsonObject{{"core:sample_start", m_iqBytes / 2}, {"core:frequency", double(centerHz)}, {"core:datetime", utcNow()}});
    }
    if (!m_pendingDirectory.isEmpty()) {
        const QString directory = m_pendingDirectory;
        m_pendingDirectory.clear();
        startIqRecording(directory, m_pendingHardware, m_pendingLimit);
    }
    m_samples.resize(count);
    const auto *raw = reinterpret_cast<const uint8_t *>(payload.constData());
    quint64 rails = 0;
    if (format == Cu8) {
        Sdr::convertCu8(raw, count, m_samples.data());
        for (size_t i = 0; i < count * 2; ++i) rails += raw[i] == 0 || raw[i] == 255;
    } else {
        Sdr::convertCs8Conjugate(reinterpret_cast<const int8_t *>(raw), count, m_samples.data());
        for (size_t i = 0; i < count * 2; ++i) rails += raw[i] == 0x7f || raw[i] == 0x80;
    }
    m_overloaded += rails; m_levelSamples += count * 2;
    if (m_iqFile.isOpen()) {
        QByteArray out = payload.left(qsizetype(count * 2));
        if (format == Cs8Conjugate)      // store standard I/Q, not the firmware's (I,-Q)
            for (qsizetype i = 1; i < out.size(); i += 2) out[i] = char(std::max(-127, -int(qint8(out[i]))));
        if (m_iqFile.write(out) != out.size()) finishIq("Stopped: could not write I/Q");
        else { m_iqBytes += out.size(); if (m_iqBytes >= m_iqLimit) finishIq("Recording limit reached · file kept"); }
    }
    if (!settling) m_analyzer.feed(m_samples.data(), count);
    m_sinceFrame += qint64(count);
    if (m_sinceFrame >= qint64(sampleRate) / std::clamp(m_config.frameRate, 1, 60)) {
        m_sinceFrame = 0;
        const auto bins = m_analyzer.take();
        if (!bins.isEmpty()) {
            m_floorDb = Sdr::noiseFloor(bins); m_haveFloor = true;
            emit spectrum(bins, double(centerHz), double(sampleRate));
        }
    }
    if (m_demod.config().mode != Sdr::Mode::Off) {
        m_audioBlock.clear();
        m_demod.process(m_samples.data(), count, m_audioBlock);
        const double db = 10 * std::log10(std::max(1e-14, m_demod.takeChannelPower()));
        m_channelDb = m_channelDb < -119 || db > m_channelDb ? db : m_channelDb + (db - m_channelDb) * 0.3;
        // Noise expected inside the channel, from the per-bin floor of the whole span.
        m_noiseDb = m_floorDb + 10 * std::log10(std::max(1.0, m_demod.config().bandwidthHz / m_binHz)) - 10 * std::log10(m_analyzer.noiseBandwidthBins());
        bool above = true;
        if (m_config.squelchMode == 1) above = m_haveFloor && db > m_noiseDb + m_config.squelchMarginDb - (m_open ? 3 : 0);
        else if (m_config.squelchMode == 2) above = db > m_config.squelchDb - (m_open ? 2 : 0);
        if (above) { m_open = true; m_hang = 200; }
        else if (m_hang > 0) m_hang -= int(1000.0 * count / sampleRate) + 1;
        else m_open = false;
        const size_t frames = m_audioBlock.size() / 2;
        // Broadcasters and handhelds routinely exceed nominal deviation; leave
        // 3 dB of headroom so peaks are not clipped in the output or recordings.
        const float target = m_open ? 1.0f : 0.0f, ramp = 1.0f / 384, headroom = 0.7f;      // 8 ms fade, no clicks
        float peak = 0;
        for (size_t i = 0; i < frames; ++i) {
            m_gate += std::clamp(target - m_gate, -ramp, ramp);
            m_audioBlock[2 * i] *= m_gate * headroom; m_audioBlock[2 * i + 1] *= m_gate * headroom;
            peak = std::max({peak, std::abs(m_audioBlock[2 * i]), std::abs(m_audioBlock[2 * i + 1])});
        }
        m_audioPeak = std::max<double>(m_audioPeak, peak);
        if (m_wavFile.isOpen() && frames) {
            QByteArray pcm(qsizetype(frames * 4), 0);
            auto *out = reinterpret_cast<qint16 *>(pcm.data());
            for (size_t i = 0; i < frames * 2; ++i) out[i] = qToLittleEndian(qint16(std::lround(std::clamp(m_audioBlock[i], -1.0f, 1.0f) * 32767)));
            if (m_wavFile.write(pcm) != pcm.size()) finishAudio("Stopped: could not write audio");
            else { m_wavFrames += qint64(frames); if (m_wavFrames >= 48000LL * 3600 * 2) finishAudio("Two-hour limit reached · file kept"); }
        }
        if (m_audio && frames) {
            const float volume = m_config.muted ? 0.0f : float(std::clamp(m_config.volume, 0.0, 1.5));
            for (float &v : m_audioBlock) v *= volume;
            m_audio->push(m_audioBlock.data(), frames);
            // The radio and the sound card run on different clocks; nudge the
            // resampler so the buffer hovers near 100 ms instead of drifting.
            const size_t fill = m_audio->frames();
            if (fill > 24000) m_audio->trimTo(4800);
            m_demod.setAudioTrim(1 + std::clamp((double(fill) - 4800) / 48000 * 0.05, -0.005, 0.005));
        }
    } else { m_channelDb = -120; m_open = false; }
    m_sinceLevels += qint64(count);
    if (m_sinceLevels >= qint64(sampleRate) / 10) {
        m_sinceLevels = 0;
        const bool active = m_demod.config().mode != Sdr::Mode::Off;
        emit levels({{"channelDb", m_channelDb}, {"noiseDb", active ? m_noiseDb : -120.0}, {"floorDb", m_floorDb},
            {"squelchOpen", active && m_open}, {"stereo", m_demod.stereoLocked()},
            {"audioPeakDb", 20 * std::log10(std::max(1e-6, m_audioPeak))}, {"ifRate", m_demod.ifRate()},
            {"overload", m_levelSamples ? 100.0 * m_overloaded / m_levelSamples : 0.0},
            {"backlogMs", sampleRate ? 500.0 * m_pending.load() / sampleRate : 0.0}});
        m_overloaded = 0; m_levelSamples = 0; m_audioPeak = 0;
        if (m_iqFile.isOpen() || m_wavFile.isOpen()) emitRecording();
    }
}

void RadioEngine::emitRecording() {
    emit recording({{"iqActive", m_iqFile.isOpen()}, {"iqPath", m_iqFile.fileName()}, {"iqBytes", m_iqBytes},
        {"audioActive", m_wavFile.isOpen()}, {"audioPath", m_wavFile.fileName()}, {"audioSeconds", m_wavFrames / 48000.0}, {"note", m_recordNote}});
}
void RadioEngine::startIqRecording(const QString &directory, const QString &hardware, qint64 maxBytes) {
    if (m_iqFile.isOpen()) return;
    if (!m_rate || !m_centerHz) {
        // Asked before the first samples arrived: begin with the first block.
        m_pendingDirectory = directory; m_pendingHardware = hardware; m_pendingLimit = maxBytes;
        m_recordNote = "Recording starts with the first samples"; emitRecording(); return;
    }
    QDir().mkpath(directory);
    QFile::setPermissions(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const qint64 room = recordingBudget - directoryBytes(directory);
    if (room < 1024 * 1024) { m_recordNote = "Recording storage reached 4 GiB · move files to free space"; emitRecording(); return; }
    const QString base = directory + "/" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz") + QString("-%1MHz-iq").arg(m_centerHz / 1e6, 0, 'f', 4);
    m_iqFile.setFileName(base + ".sigmf-data");
    if (!m_iqFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { m_recordNote = "Cannot create the I/Q recording"; emitRecording(); return; }
    m_iqFile.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    m_iqMeta = base + ".sigmf-meta"; m_iqHardware = hardware; m_iqStarted = utcNow();
    m_iqBytes = 0; m_iqLimit = std::min(maxBytes > 0 ? maxBytes : room, room); m_iqRate = m_rate; m_iqCenter = m_centerHz;
    m_iqCaptures = QJsonArray{QJsonObject{{"core:sample_start", 0}, {"core:frequency", double(m_centerHz)}, {"core:datetime", m_iqStarted}}};
    m_recordNote = "Recording raw I/Q";
    emitRecording();
}
void RadioEngine::stopIqRecording() { m_pendingDirectory.clear(); finishIq("I/Q recording saved"); }
void RadioEngine::finishIq(const QString &reason) {
    if (!m_iqFile.isOpen()) return;
    m_iqFile.close();
    const QJsonObject meta{
        {"global", QJsonObject{{"core:datatype", m_format == Cu8 ? "cu8" : "ci8"}, {"core:sample_rate", double(m_iqRate)}, {"core:version", "1.0.0"},
            {"core:hw", m_iqHardware}, {"core:recorder", "QindaSDR"},
            {"core:description", "Raw I/Q exactly as received. Level is relative to the converter's full scale, not calibrated power."}}},
        {"captures", m_iqCaptures}, {"annotations", QJsonArray{}}};
    QSaveFile file(m_iqMeta);
    bool saved = file.open(QIODevice::WriteOnly);
    if (saved) { file.setPermissions(QFile::ReadOwner | QFile::WriteOwner); const auto json = QJsonDocument(meta).toJson(); saved = file.write(json) == json.size() && file.commit(); }
    m_recordNote = saved ? reason : "I/Q saved, but its metadata could not be written";
    emitRecording();
}
void RadioEngine::startAudioRecording(const QString &directory) {
    if (m_wavFile.isOpen()) return;
    if (m_demod.config().mode == Sdr::Mode::Off || !m_rate) { m_recordNote = "Choose a listening mode before recording audio"; emitRecording(); return; }
    QDir().mkpath(directory);
    QFile::setPermissions(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    if (directoryBytes(directory) >= recordingBudget) { m_recordNote = "Recording storage reached 4 GiB · move files to free space"; emitRecording(); return; }
    m_wavFile.setFileName(directory + "/" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz") +
        QString("-%1MHz-%2.wav").arg(tunedHz() / 1e6, 0, 'f', 4).arg(Sdr::modeName(m_demod.config().mode)));
    if (!m_wavFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { m_recordNote = "Cannot create the audio recording"; emitRecording(); return; }
    m_wavFile.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    m_wavFile.write(wavHeader(0));
    m_wavFrames = 0;
    m_recordNote = "Recording audio";
    emitRecording();
}
void RadioEngine::stopAudioRecording() { finishAudio("Audio recording saved"); }
void RadioEngine::finishAudio(const QString &reason) {
    if (!m_wavFile.isOpen()) return;
    const bool ok = m_wavFile.seek(0) && m_wavFile.write(wavHeader(quint32(m_wavFrames))) == 44;
    m_wavFile.close();
    m_recordNote = ok ? reason : "Audio saved, but its header could not be finalized";
    emitRecording();
}
