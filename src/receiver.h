// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "aircraft.h"
#include "iq_frames.h"
#include "radio_engine.h"
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <algorithm>
// Owns the RTL-SDR: a dump1090 child in aircraft mode, or the qindasdr-rtl
// helper plus a DSP engine thread in radio mode. One mode has the USB device
// at a time; no other program is ever stopped to obtain it.
class Receiver : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString diagnostic READ diagnostic NOTIFY changed)
    Q_PROPERTY(double frequency READ frequency NOTIFY changed)
    Q_PROPERTY(QVariantList aircraft READ aircraft NOTIFY changed)
    Q_PROPERTY(int located READ located NOTIFY changed)
    Q_PROPERTY(int discovered READ discovered NOTIFY changed)
    Q_PROPERTY(qint64 messages READ messages NOTIFY changed)
    Q_PROPERTY(double messageRate READ messageRate NOTIFY changed)
    Q_PROPERTY(QString selected READ selected WRITE setSelected NOTIFY changed)
    Q_PROPERTY(QVariantMap selectedAircraft READ selectedAircraft NOTIFY changed)
    // tuner hardware
    Q_PROPERTY(double gain READ gain NOTIFY changed)
    Q_PROPERTY(QVariantList gains READ gains NOTIFY changed)
    Q_PROPERTY(bool autoGain READ autoGain WRITE setAutoGain NOTIFY changed)
    Q_PROPERTY(bool gainAssist READ gainAssist WRITE setGainAssist NOTIFY changed)
    Q_PROPERTY(double sampleRate READ sampleRate WRITE setSampleRate NOTIFY changed)
    Q_PROPERTY(QVariantList sampleRates READ sampleRates CONSTANT)
    Q_PROPERTY(int ppm READ ppm WRITE setPpm NOTIFY changed)
    Q_PROPERTY(int directSampling READ directSampling WRITE setDirectSampling NOTIFY changed)
    Q_PROPERTY(bool rtlAgc READ rtlAgc WRITE setRtlAgc NOTIFY changed)
    Q_PROPERTY(bool biasTee READ biasTee WRITE setBiasTee NOTIFY changed)
    Q_PROPERTY(bool offsetTuning READ offsetTuning WRITE setOffsetTuning NOTIFY changed)
    Q_PROPERTY(QString tuner READ tuner NOTIFY changed)
    // tuned channel
    Q_PROPERTY(double vfo READ vfo NOTIFY changed)
    Q_PROPERTY(double vfoOffset READ vfoOffset NOTIFY changed)
    Q_PROPERTY(QString demod READ demod WRITE setDemod NOTIFY changed)
    Q_PROPERTY(double bandwidth READ bandwidth WRITE setBandwidth NOTIFY changed)
    Q_PROPERTY(double bandwidthMin READ bandwidthMin NOTIFY changed)
    Q_PROPERTY(double bandwidthMax READ bandwidthMax NOTIFY changed)
    Q_PROPERTY(double step READ step WRITE setStep NOTIFY changed)
    Q_PROPERTY(bool autoMode READ autoMode WRITE setAutoMode NOTIFY changed)
    Q_PROPERTY(QVariantMap band READ band NOTIFY changed)
    Q_PROPERTY(int squelchMode READ squelchMode WRITE setSquelchMode NOTIFY changed)
    Q_PROPERTY(double squelchLevel READ squelchLevel WRITE setSquelchLevel NOTIFY changed)
    Q_PROPERTY(double squelchMargin READ squelchMargin WRITE setSquelchMargin NOTIFY changed)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY changed)
    Q_PROPERTY(int deemphasis READ deemphasis WRITE setDeemphasis NOTIFY changed)
    Q_PROPERTY(bool stereo READ stereo WRITE setStereo NOTIFY changed)
    Q_PROPERTY(bool voiceFilter READ voiceFilter WRITE setVoiceFilter NOTIFY changed)
    Q_PROPERTY(double cwPitch READ cwPitch WRITE setCwPitch NOTIFY changed)
    // analysis
    Q_PROPERTY(int fftSize READ fftSize WRITE setFftSize NOTIFY changed)
    Q_PROPERTY(int window READ window WRITE setWindow NOTIFY changed)
    Q_PROPERTY(int frameRate READ frameRate WRITE setFrameRate NOTIFY changed)
    Q_PROPERTY(bool decodeRds READ decodeRds WRITE setDecodeRds NOTIFY changed)
    Q_PROPERTY(bool decodePackets READ decodePackets WRITE setDecodePackets NOTIFY changed)
    Q_PROPERTY(bool decodeSame READ decodeSame WRITE setDecodeSame NOTIFY changed)
    // live measurements (ten per second while receiving)
    Q_PROPERTY(double peakFrequency READ peakFrequency NOTIFY levelsChanged)
    Q_PROPERTY(double peakPower READ peakPower NOTIFY levelsChanged)
    Q_PROPERTY(double signalDb READ signalDb NOTIFY levelsChanged)
    Q_PROPERTY(double noiseDb READ noiseDb NOTIFY levelsChanged)
    Q_PROPERTY(double snrDb READ snrDb NOTIFY levelsChanged)
    Q_PROPERTY(double floorDb READ floorDb NOTIFY levelsChanged)
    Q_PROPERTY(bool squelchOpen READ squelchOpen NOTIFY levelsChanged)
    Q_PROPERTY(bool stereoLocked READ stereoLocked NOTIFY levelsChanged)
    Q_PROPERTY(double audioPeakDb READ audioPeakDb NOTIFY levelsChanged)
    Q_PROPERTY(double overload READ overload NOTIFY levelsChanged)
    Q_PROPERTY(qint64 lostBlocks READ lostBlocks NOTIFY levelsChanged)
    Q_PROPERTY(QVariantMap rds READ rds NOTIFY rdsChanged)
    Q_PROPERTY(QVariantList decoded READ decoded NOTIFY decodedChanged)
    Q_PROPERTY(QVariantMap recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(QString recordingDirectory READ recordingDirectory CONSTANT)
public:
    explicit Receiver(QObject *parent = nullptr, AudioRing *audio = nullptr);
    ~Receiver() override;
    static constexpr double minMHz = 0.5, maxMHz = 1766;
    QString mode() const { return m_mode; }
    bool running() const { return m_running; }
    QString status() const { return m_status; }
    QString diagnostic() const { return m_diagnostic; }
    double frequency() const { return m_frequency; }
    QVariantList aircraft() const { return m_store.rows(); }
    int located() const { return m_store.located(); }
    int discovered() const { return m_seen.size(); }
    qint64 messages() const { return m_store.messages; }
    double messageRate() const { return m_messageRate; }
    QString selected() const { return m_selected; }
    QVariantMap selectedAircraft() const;
    const AircraftStore &store() const { return m_store; }
    void setSelected(const QString &hex);

    double gain() const { return m_gain; }
    QVariantList gains() const { return m_gains; }
    bool autoGain() const { return m_autoGain; }
    bool gainAssist() const { return m_gainAssist; }
    double sampleRate() const { return m_sampleRate; }
    QVariantList sampleRates() const;
    int ppm() const { return m_ppm; }
    int directSampling() const { return m_direct; }
    bool rtlAgc() const { return m_rtlAgc; }
    bool biasTee() const { return m_biasTee; }
    bool offsetTuning() const { return m_offsetTuning; }
    QString tuner() const { return m_tuner; }
    void setAutoGain(bool on);
    void setGainAssist(bool on);
    void setSampleRate(double hz);
    void setPpm(int ppm);
    void setDirectSampling(int mode);
    void setRtlAgc(bool on);
    void setBiasTee(bool on);
    void setOffsetTuning(bool on);

    double vfo() const { return m_frequency + m_vfoOffset / 1e6; }
    double vfoOffset() const { return m_vfoOffset; }
    QString demod() const { return Sdr::modeName(m_config.demod.mode); }
    double bandwidth() const { return m_config.demod.bandwidthHz; }
    double bandwidthMin() const { return Sdr::bandwidthLimits(m_config.demod.mode).first; }
    double bandwidthMax() const { return Sdr::bandwidthLimits(m_config.demod.mode).second; }
    double step() const { return m_step; }
    bool autoMode() const { return m_autoMode; }
    QVariantMap band() const;
    int squelchMode() const { return m_config.squelchMode; }
    double squelchLevel() const { return m_config.squelchDb; }
    double squelchMargin() const { return m_config.squelchMarginDb; }
    double volume() const { return m_config.volume; }
    bool muted() const { return m_config.muted; }
    int deemphasis() const { return m_config.demod.deemphasisUs; }
    bool stereo() const { return m_config.demod.stereo; }
    bool voiceFilter() const { return m_config.demod.voiceFilter; }
    double cwPitch() const { return m_config.demod.cwPitchHz; }
    int fftSize() const { return m_config.fftSize; }
    int window() const { return m_config.window; }
    int frameRate() const { return m_config.frameRate; }
    bool decodeRds() const { return m_config.decodeRds; }
    bool decodePackets() const { return m_config.decodePackets; }
    bool decodeSame() const { return m_config.decodeSame; }
    void setDemod(const QString &name);
    void setBandwidth(double hz);
    void setStep(double hz);
    void setAutoMode(bool on);
    void setSquelchMode(int mode);
    void setSquelchLevel(double db);
    void setSquelchMargin(double db);
    void setVolume(double volume);
    void setMuted(bool muted);
    void setDeemphasis(int microseconds);
    void setStereo(bool on);
    void setVoiceFilter(bool on);
    void setCwPitch(double hz);
    void setFftSize(int size);
    void setWindow(int window);
    void setFrameRate(int fps);
    void setDecodeRds(bool on);
    void setDecodePackets(bool on);
    void setDecodeSame(bool on);

    double peakFrequency() const { return m_peakFrequency; }
    double peakPower() const { return m_peakPower; }
    double signalDb() const { return m_levels.value("channelDb", -120).toDouble(); }
    double noiseDb() const { return m_levels.value("noiseDb", -120).toDouble(); }
    double snrDb() const { return demod() == "off" ? 0 : std::max(0.0, signalDb() - noiseDb()); }
    double floorDb() const { return m_levels.value("floorDb", -120).toDouble(); }
    bool squelchOpen() const { return m_levels.value("squelchOpen").toBool(); }
    bool stereoLocked() const { return m_levels.value("stereo").toBool(); }
    double audioPeakDb() const { return m_levels.value("audioPeakDb", -120).toDouble(); }
    double overload() const { return m_levels.value("overload").toDouble(); }
    qint64 lostBlocks() const { return m_lostBlocks; }
    QVariantMap rds() const { return m_rds; }
    QVariantList decoded() const { return m_decoded; }
    QVariantMap recording() const { return m_recording; }
    QString recordingDirectory() const { return m_storage.isEmpty() ? QString() : m_storage + "/recordings"; }
    // Most recent spectrum, for the signal finder and scanner.
    const QVector<float> &lastBins() const { return m_lastBins; }
    double lastCentreHz() const { return m_lastCentreHz; }
    double lastRate() const { return m_lastRate; }
    // Recordings and the decoded-message log are written under this folder;
    // empty (tests, --check) disables persistent output.
    void setStorageDirectory(const QString &path) { m_storage = path; }

    Q_INVOKABLE void sky(bool receive = true);
    Q_INVOKABLE void tune(double mhz, bool receive = true);     // capture centre; tuned channel returns to centre
    Q_INVOKABLE void setVfo(double mhz);                         // tuned channel; recentres only when out of view
    Q_INVOKABLE void clickTune(double mhz);                      // snaps to the band's channel grid where one exists
    Q_INVOKABLE void nudge(int steps);
    Q_INVOKABLE void pan(double deltaHz);
    Q_INVOKABLE void setGain(double gain);
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void applyBandDefaults();
    Q_INVOKABLE QVariantList findSignals(double thresholdDb = 10) const;
    Q_INVOKABLE QVariantMap describeBand(double mhz) const;
    Q_INVOKABLE void startIqRecording(int seconds = 0);
    Q_INVOKABLE void stopIqRecording();
    Q_INVOKABLE void startAudioRecording();
    Q_INVOKABLE void stopAudioRecording();
    Q_INVOKABLE void openRecordings();
    Q_INVOKABLE void clearDecoded();
    Q_INVOKABLE QVariantMap snapshot() const;                    // complete state, for reports and the assistant
signals:
    void changed();
    void levelsChanged();
    void rdsChanged();
    void decodedChanged();
    void recordingChanged();
    void spectrumFrame(const QVector<float> &bins, double centerHz, double sampleRate);
    void iqChunk(const QByteArray &bytes);
    void resetPlot();
    void retuned();      // capture centre or sample rate changed while running
private:
    void readAircraft();
    void readHelper();
    void helperEvent(const QJsonObject &event);
    void command(const QByteArray &key, const QByteArray &value);
    void pushConfig();
    void save();
    void bandChanged();
    void restoreChosenGain();
    QProcess m_process;
    QTimer m_poll, m_watchdog;
    QTemporaryDir m_json;
    QThread m_thread;
    RadioEngine *m_engine = nullptr;
    IqFrames::Parser m_parser;
    EngineConfig m_config;
    QByteArray m_stderr;
    QString m_mode = "sky", m_status = "Ready to receive", m_diagnostic, m_selected, m_tuner, m_storage, m_bandName;
    double m_frequency = 99.5, m_gain = 49.6, m_chosenGain = 49.6, m_sampleRate = 2048000, m_vfoOffset = 0, m_step = 100000;
    double m_messageRate = 0, m_lastJsonTime = 0, m_peakFrequency = 0, m_peakPower = -120, m_lastCentreHz = 0, m_lastRate = 0;
    int m_ppm = 0, m_direct = 0, m_overloadTicks = 0;
    bool m_running = false, m_stopping = false, m_autoGain = false, m_gainAssist = true, m_rtlAgc = false, m_biasTee = false, m_offsetTuning = false;
    bool m_autoMode = true, m_haveSequence = false;
    quint32 m_sequence = 0;
    qint64 m_lastSamples = 0, m_lastMessages = 0, m_lostBlocks = 0;
    AircraftStore m_store;
    QSet<QString> m_seen;
    QVariantList m_gains, m_decoded;
    QVariantMap m_levels, m_rds, m_recording;
    QVector<float> m_lastBins;
};
