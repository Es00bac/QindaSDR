// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "audio_ring.h"
#include "demod.h"
#include "packet_decoders.h"
#include "rds.h"
#include <QFile>
#include <QJsonArray>
#include <QObject>
#include <QVariantMap>
#include <atomic>
struct EngineConfig {
    Sdr::DemodConfig demod;
    int fftSize = 2048, window = 0, frameRate = 25;
    bool removeDc = true;
    int squelchMode = 0;                 // 0 off, 1 automatic above the noise floor, 2 fixed level
    double squelchDb = -50, squelchMarginDb = 9;
    double volume = 0.6;
    bool muted = false, decodeRds = true, decodePackets = false, decodeSame = false;
    bool operator==(const EngineConfig &) const = default;
};
Q_DECLARE_METATYPE(EngineConfig)

// Runs in its own thread: spectrum analysis, one demodulated channel, audio,
// data decoders and recordings for one I/Q source.
class RadioEngine : public QObject {
    Q_OBJECT
public:
    enum Format { Cu8 = 0, Cs8Conjugate = 1 };   // RTL-SDR bytes; ESP-SDR (I,-Q) bytes
    explicit RadioEngine(AudioRing *audio = nullptr, QObject *parent = nullptr);
    ~RadioEngine() override;
    // Thread-safe admission control: false means the engine is more than a
    // second behind and the caller must count the block as lost.
    bool reserve(qsizetype bytes, quint32 sampleRate);
    static constexpr qint64 recordingBudget = 4LL * 1024 * 1024 * 1024;
public slots:
    void setConfig(const EngineConfig &config);
    void process(const QByteArray &payload, quint64 centerHz, quint32 sampleRate, int format, bool settling);
    void resetStream();
    void startIqRecording(const QString &directory, const QString &hardware, qint64 maxBytes);
    void stopIqRecording();
    void startAudioRecording(const QString &directory);
    void stopAudioRecording();
signals:
    void spectrum(const QVector<float> &bins, double centerHz, double sampleRate);
    void levels(const QVariantMap &values);
    void rds(const QVariantMap &station);
    void decoded(const QVariantMap &message);
    void recording(const QVariantMap &state);
private:
    void reconfigure();
    void finishIq(const QString &reason);
    void finishAudio(const QString &reason);
    void emitRecording();
    double tunedHz() const { return double(m_centerHz) + m_config.demod.offsetHz; }
    EngineConfig m_config;
    AudioRing *m_audio;
    Sdr::SpectrumAnalyzer m_analyzer;
    Sdr::Demodulator m_demod;
    Rds::Decoder m_rds;
    Ax25::Decoder m_packets;
    Same::Decoder m_same;
    std::vector<Sdr::cf> m_samples;
    std::vector<float> m_audioBlock;
    std::atomic<qint64> m_pending{0};
    quint64 m_centerHz = 0, m_overloaded = 0, m_levelSamples = 0, m_rawSamples = 0;
    quint32 m_rate = 0;
    int m_format = Cu8, m_hang = 0;
    qint64 m_sinceFrame = 0, m_sinceLevels = 0;
    double m_floorDb = -120, m_channelDb = -120, m_noiseDb = -120, m_binHz = 1000, m_audioPeak = 0;
    float m_gate = 0;
    bool m_open = false, m_haveFloor = false;
    // recordings
    QFile m_iqFile, m_wavFile;
    QString m_iqMeta, m_iqHardware, m_iqStarted, m_recordNote, m_pendingDirectory, m_pendingHardware;
    qint64 m_pendingLimit = 0;
    QJsonArray m_iqCaptures;
    qint64 m_iqBytes = 0, m_iqLimit = 0, m_wavFrames = 0;
    quint64 m_iqCenter = 0;
    quint32 m_iqRate = 0;
};
