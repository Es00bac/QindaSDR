// SPDX-License-Identifier: LGPL-3.0-or-later
#include "audio_output.h"
#include <QAudioDevice>
#include <QAudioFormat>
#include <algorithm>
#include <cstring>
AudioOutput::AudioOutput(QObject *parent) : QIODevice(parent) {}
AudioOutput::~AudioOutput() { stop(); }
void AudioOutput::start() {
    if (m_sink) return;
    if (!m_devices) {
        m_devices = std::make_unique<QMediaDevices>();
        // Follow the user's default device when headphones or speakers change.
        connect(m_devices.get(), &QMediaDevices::audioOutputsChanged, this, [this] { if (m_sink) { stop(); start(); } });
    }
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull()) { m_status = "No sound output device is available"; emit changed(); return; }
    QAudioFormat format;
    format.setSampleRate(AudioRing::rate);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Float);
    if (!device.isFormatSupported(format)) { m_status = "The sound device does not accept 48 kHz stereo"; emit changed(); return; }
    for (auto *ring : m_sources) ring->clear();
    if (!isOpen()) open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    m_sink = std::make_unique<QAudioSink>(device, format);
    m_sink->setBufferSize(AudioRing::rate * 8 / 20);       // 50 ms
    m_sink->start(this);
    m_status = m_sink->error() == QAudio::NoError ? "Playing on " + device.description() : "The sound device could not be opened";
    if (m_sink->error() != QAudio::NoError) m_sink.reset();
    emit changed();
}
void AudioOutput::stop() {
    if (!m_sink) return;
    m_sink->stop();
    m_sink.reset();
    m_status = "Audio output is idle";
    emit changed();
}
qint64 AudioOutput::readData(char *data, qint64 maxSize) {
    const qint64 frames = maxSize / qint64(2 * sizeof(float));
    if (frames <= 0) return 0;
    std::memset(data, 0, size_t(frames) * 2 * sizeof(float));
    auto *out = reinterpret_cast<float *>(data);
    for (auto *ring : m_sources) ring->mixInto(out, size_t(frames));
    for (qint64 i = 0; i < frames * 2; ++i) out[i] = std::clamp(out[i], -1.0f, 1.0f);
    return frames * qint64(2 * sizeof(float));
}
