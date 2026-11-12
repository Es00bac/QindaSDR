// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "esp_protocol.h"
#include "serial_receiver.h"
#include <QElapsedTimer>
class EspSpectrum:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString firmware READ firmware NOTIFY changed)
    Q_PROPERTY(QString savedCapture READ savedCapture NOTIFY changed)
    Q_PROPERTY(double frequency READ frequency NOTIFY changed)
    Q_PROPERTY(double sampleRate READ sampleRate NOTIFY changed)
    Q_PROPERTY(double coverage READ coverage NOTIFY changed)
    Q_PROPERTY(quint64 frames READ frames NOTIFY changed)
    Q_PROPERTY(quint64 crcErrors READ crcErrors NOTIFY changed)
    Q_PROPERTY(quint64 lostFrames READ lostFrames NOTIFY changed)
    Q_PROPERTY(double peak READ peak NOTIFY changed)
public:
    explicit EspSpectrum(SerialReceiver*serial,QObject*parent=nullptr);
    ~EspSpectrum()override;
    bool available()const{return m_available;}
    bool running()const{return m_running;}
    QString status()const{return m_status;}
    QString firmware()const{return m_firmware;}
    QString savedCapture()const{return m_saved;}
    double frequency()const{return m_frequency;}
    double sampleRate()const{return m_rate;}
    double coverage()const{return m_coverage;}
    quint64 frames()const{return m_frames;}
    quint64 crcErrors()const{return m_decoder.crcErrors();}
    quint64 lostFrames()const{return m_lost;}
    double peak()const{return m_peak;}
    const QVector<double>&bins()const{return m_bins;}
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void tune(double mhz);
    Q_INVOKABLE void captureSnapshot();
    Q_INVOKABLE void openCaptures();
signals:
    void changed();
    void spectrumFrame(const QVector<double>&bins);
    void resetPlot();
private:
    void opened();
    void receive(const QByteArray&data);
    void line(const QString&text);
    void command(const QString&phase,const QByteArray&command);
    void configure();
    void beginSpectrum();
    void requestStop(const QString&next);
    void capture();
    void save(const EspProtocol::Event&event);
    void fail(const QString&message);
    SerialReceiver*m_serial;
    EspProtocol::Decoder m_decoder;
    QTimer m_timer;
    QString m_phase="disconnected",m_next,m_nonce,m_status="Connect an ESP32-S3 running ESP-SDR firmware",m_firmware,m_saved;
    bool m_available=false,m_running=false,m_wanted=true,m_dirty=false,m_stats=false,m_continuous=false;
    int m_attempts=0,m_code=1,m_fft=1024,m_stride=1,m_units=1;
    qint64 m_deadline=0,m_lastFrame=0;
    double m_frequency=2437,m_desiredFrequency=2437,m_rate=40000000,m_coverage=-1,m_peak=-100;
    quint64 m_frames=0,m_lost=0;
    quint32 m_sequence=0;
    bool m_haveSequence=false;
    QVector<double>m_bins;
};
