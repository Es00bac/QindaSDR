// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "audio_ring.h"
#include <QAudioSink>
#include <QIODevice>
#include <QMediaDevices>
#include <memory>
// Plays the mixed output of the receivers' audio rings on the default sound
// device. Opened only while something is listening.
class AudioOutput : public QIODevice {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
public:
    explicit AudioOutput(QObject *parent = nullptr);
    ~AudioOutput() override;
    void addSource(AudioRing *ring) { m_sources.append(ring); }
    QString status() const { return m_status; }
    bool active() const { return bool(m_sink); }
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return 1 << 20; }
signals:
    void changed();
protected:
    qint64 readData(char *data, qint64 maxSize) override;
    qint64 writeData(const char *, qint64) override { return -1; }
private:
    QList<AudioRing *> m_sources;
    std::unique_ptr<QAudioSink> m_sink;
    std::unique_ptr<QMediaDevices> m_devices;      // created on first use: --check and tests never touch audio
    QString m_status = "Audio output is idle";
};
