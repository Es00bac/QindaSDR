// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "esp_protocol.h"
#include "radio_engine.h"
#include "serial_receiver.h"
#include <QElapsedTimer>
#include <QThread>
// One ESP-SDR session on an ESP32. Two views share the radio, one at a time:
// "spectrum" is the chip's own wideband FFT (16/40/80 MS/s); "stream" is the
// ESP32-S3's gap-free decimated I/Q (15.6-250 kS/s), analysed and demodulated
// on the host. Every binary frame is CRC checked before use.
class EspSpectrum:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString firmware READ firmware NOTIFY changed)
    Q_PROPERTY(QString family READ family NOTIFY changed)
    Q_PROPERTY(QStringList capabilities READ capabilities NOTIFY changed)
    Q_PROPERTY(QString savedCapture READ savedCapture NOTIFY changed)
    Q_PROPERTY(double frequency READ frequency NOTIFY changed)
    Q_PROPERTY(double minFrequency READ minFrequency NOTIFY changed)
    Q_PROPERTY(double maxFrequency READ maxFrequency NOTIFY changed)
    Q_PROPERTY(double sampleRate READ sampleRate NOTIFY changed)
    Q_PROPERTY(double coverage READ coverage NOTIFY changed)
    Q_PROPERTY(quint64 frames READ frames NOTIFY changed)
    Q_PROPERTY(quint64 crcErrors READ crcErrors NOTIFY changed)
    Q_PROPERTY(quint64 lostFrames READ lostFrames NOTIFY changed)
    Q_PROPERTY(double peak READ peak NOTIFY changed)
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY changed)
    // wideband spectrum
    Q_PROPERTY(QVariantList rates READ rates NOTIFY changed)
    Q_PROPERTY(QVariantList fftSizes READ fftSizes NOTIFY changed)
    Q_PROPERTY(int spectrumRate READ spectrumRate WRITE setSpectrumRate NOTIFY changed)
    Q_PROPERTY(int fftBins READ fftBins WRITE setFftBins NOTIFY changed)
    Q_PROPERTY(bool maxDetector READ maxDetector WRITE setMaxDetector NOTIFY changed)
    Q_PROPERTY(bool dcTracking READ dcTracking WRITE setDcTracking NOTIFY changed)
    Q_PROPERTY(QVariantList channels READ channels CONSTANT)
    Q_PROPERTY(QVariantList activity READ activity NOTIFY activityChanged)
    // receiver front end
    Q_PROPERTY(bool manualGain READ manualGain WRITE setManualGain NOTIFY changed)
    Q_PROPERTY(int gainIndex READ gainIndex WRITE setGainIndex NOTIFY changed)
    Q_PROPERTY(int gainMin READ gainMin NOTIFY changed)
    Q_PROPERTY(int gainMax READ gainMax NOTIFY changed)
    Q_PROPERTY(bool bandwidthAvailable READ bandwidthAvailable NOTIFY changed)
    Q_PROPERTY(double bandwidth READ bandwidth WRITE setBandwidth NOTIFY changed)
    Q_PROPERTY(double bandwidthMin READ bandwidthMin NOTIFY changed)
    Q_PROPERTY(double bandwidthMax READ bandwidthMax NOTIFY changed)
    Q_PROPERTY(QVariantList gpio READ gpio NOTIFY changed)
    // snapshots
    Q_PROPERTY(int captureSamples READ captureSamples WRITE setCaptureSamples NOTIFY changed)
    Q_PROPERTY(int maxCaptureSamples READ maxCaptureSamples NOTIFY changed)
    Q_PROPERTY(int captureRateCode READ captureRateCode WRITE setCaptureRateCode NOTIFY changed)
    Q_PROPERTY(bool captureTenBit READ captureTenBit WRITE setCaptureTenBit NOTIFY changed)
    // continuous I/Q stream
    Q_PROPERTY(int streamDecimation READ streamDecimation WRITE setStreamDecimation NOTIFY changed)
    Q_PROPERTY(bool streamOffsetLo READ streamOffsetLo WRITE setStreamOffsetLo NOTIFY changed)
    Q_PROPERTY(QVariantList streamRates READ streamRates CONSTANT)
    Q_PROPERTY(QString demod READ demod WRITE setDemod NOTIFY changed)
    Q_PROPERTY(double listenBandwidth READ listenBandwidth WRITE setListenBandwidth NOTIFY changed)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY changed)
    Q_PROPERTY(bool squelch READ squelch WRITE setSquelch NOTIFY changed)
    Q_PROPERTY(bool listening READ listening NOTIFY changed)
    Q_PROPERTY(double signalDb READ signalDb NOTIFY levelsChanged)
    Q_PROPERTY(double snrDb READ snrDb NOTIFY levelsChanged)
    Q_PROPERTY(bool squelchOpen READ squelchOpen NOTIFY levelsChanged)
    Q_PROPERTY(QVariantMap recording READ recording NOTIFY recordingChanged)
public:
    explicit EspSpectrum(EspLink*link,QObject*parent=nullptr,AudioRing*audio=nullptr);
    ~EspSpectrum()override;
    bool available()const{return m_available;}
    bool running()const{return m_running;}
    QString status()const{return m_status;}
    QString firmware()const{return m_firmware;}
    QString family()const{return m_family;}
    QStringList capabilities()const{return m_caps;}
    QString savedCapture()const{return m_saved;}
    double frequency()const{return m_frequency;}
    double minFrequency()const{return m_minMhz;}
    double maxFrequency()const{return m_maxMhz;}
    double sampleRate()const{return m_view=="stream"?m_streamRate:m_rate;}
    double coverage()const{return m_coverage;}
    quint64 frames()const{return m_frames;}
    quint64 crcErrors()const{return m_decoder.crcErrors();}
    quint64 lostFrames()const{return m_lost;}
    double peak()const{return m_peak;}
    QString view()const{return m_view;}
    QVariantList rates()const;
    QVariantList fftSizes()const;
    int spectrumRate()const{return m_wantRate;}
    int fftBins()const{return m_wantFft;}
    bool maxDetector()const{return m_maxDetector;}
    bool dcTracking()const{return m_dcTracking;}
    QVariantList channels()const;
    QVariantList activity()const{return m_activity;}
    bool manualGain()const{return m_manualGain;}
    int gainIndex()const{return m_gainIndex;}
    int gainMin()const{return m_limits.gainMin;}
    int gainMax()const{return m_limits.gainMax;}
    bool bandwidthAvailable()const{return m_limits.hasBandwidth;}
    double bandwidth()const{return m_bandwidth;}
    double bandwidthMin()const{return m_limits.bandwidthMin;}
    double bandwidthMax()const{return m_limits.bandwidthMax;}
    QVariantList gpio()const{return m_gpio;}
    int captureSamples()const{return m_captureSamples;}
    int maxCaptureSamples()const{return m_maxCapture;}
    int captureRateCode()const{return m_captureCode;}
    bool captureTenBit()const{return m_captureTenBit;}
    int streamDecimation()const{return m_decimation;}
    bool streamOffsetLo()const{return m_offsetLo;}
    QVariantList streamRates()const;
    QString demod()const{return Sdr::modeName(m_config.demod.mode);}
    double listenBandwidth()const{return m_config.demod.bandwidthHz;}
    double volume()const{return m_config.volume;}
    bool muted()const{return m_config.muted;}
    bool squelch()const{return m_config.squelchMode==1;}
    bool listening()const{return m_running&&m_view=="stream"&&m_config.demod.mode!=Sdr::Mode::Off;}
    double signalDb()const{return m_levels.value("channelDb",-120).toDouble();}
    double snrDb()const{return std::max(0.0,signalDb()-m_levels.value("noiseDb",-120).toDouble());}
    bool squelchOpen()const{return m_levels.value("squelchOpen").toBool();}
    QVariantMap recording()const{return m_recording;}
    void setView(const QString&view);
    void setSpectrumRate(int hz);
    void setFftBins(int bins);
    void setMaxDetector(bool on);
    void setDcTracking(bool on);
    void setManualGain(bool on);
    void setGainIndex(int index);
    void setBandwidth(double mhz);
    void setCaptureSamples(int samples);
    void setCaptureRateCode(int code);
    void setCaptureTenBit(bool on);
    void setStreamDecimation(int decimation);
    void setStreamOffsetLo(bool on);
    void setDemod(const QString&name);
    void setListenBandwidth(double hz);
    void setVolume(double volume);
    void setMuted(bool muted);
    void setSquelch(bool on);
    void setStorageDirectory(const QString&path){m_storage=path;}
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void tune(double mhz);
    Q_INVOKABLE void captureSnapshot();
    Q_INVOKABLE void openCaptures();
    Q_INVOKABLE void setGpio(int pin,const QString&state);
    Q_INVOKABLE void startIqRecording(int seconds=0);
    Q_INVOKABLE void stopIqRecording();
    Q_INVOKABLE void startAudioRecording();
    Q_INVOKABLE void stopAudioRecording();
    Q_INVOKABLE QVariantMap snapshot()const;
signals:
    void changed();
    void levelsChanged();
    void activityChanged();
    void recordingChanged();
    void spectrumFrame(const QVector<float>&bins,double centreHz,double spanHz);
    void resetPlot();
private:
    struct Profile{int rate=0,code=0,fft=0,stride=1,units=1;bool continuous=false;};
    struct Step{QByteArray command;bool optional=false;};
    void opened();
    void receive(const QByteArray&data);
    void line(const QString&text);
    void command(const QString&phase,const QByteArray&command);
    void discover();
    void configure();
    void runStep();
    void begin();
    void becomeIdle();
    void requestStop(const QString&next);
    void reconfigure();
    void capture();
    void save(const EspProtocol::Event&event);
    void fail(const QString&message);
    void pushConfig();
    void updateActivity(const QVector<double>&bins);
    const Profile*chosenProfile()const;
    EspLink*m_serial;
    EspProtocol::Decoder m_decoder;
    EspProtocol::Limits m_limits;
    QTimer m_timer;
    QThread m_thread;
    RadioEngine*m_engine=nullptr;
    EngineConfig m_config;
    QList<Profile>m_profiles;
    QList<Step>m_steps;
    QList<QByteArray>m_queries,m_oneshots;
    Profile m_active;
    QString m_phase="disconnected",m_next,m_nonce,m_status="Connect an ESP32-S3 running ESP-SDR firmware",m_firmware,m_family,m_saved,m_view="spectrum",m_storage;
    QStringList m_caps;
    QVariantList m_gpio,m_activity;
    QVariantMap m_levels,m_recording;
    QVector<double>m_bins,m_busy;
    bool m_available=false,m_running=false,m_wanted=true,m_dirty=false,m_stats=false,m_maxDetector=false,m_dcTracking=true;
    bool m_manualGain=false,m_offsetLo=true,m_captureTenBit=false,m_haveSequence=false,m_capturePending=false,m_reconfigurePending=false;
    int m_attempts=0,m_wantRate=40000000,m_wantFft=1024,m_gainIndex=0,m_decimation=64,m_captureSamples=16380,m_maxCapture=16380,m_captureCode=1,m_captureBits=16,m_fofs=0,m_activityTick=0;
    qint64 m_deadline=0,m_lastFrame=0;
    double m_frequency=2437,m_desiredFrequency=2437,m_loMhz=2437,m_rate=40000000,m_streamRate=250000,m_coverage=-1,m_peak=-100,m_bandwidth=0,m_minMhz=1850,m_maxMhz=2750;
    quint64 m_frames=0,m_lost=0;
    quint32 m_sequence=0;
};
