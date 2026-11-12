// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "aircraft.h"
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
class Receiver : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString diagnostic READ diagnostic NOTIFY changed)
    Q_PROPERTY(double frequency READ frequency NOTIFY changed)
    Q_PROPERTY(double gain READ gain NOTIFY changed)
    Q_PROPERTY(QVariantList aircraft READ aircraft NOTIFY changed)
    Q_PROPERTY(int located READ located NOTIFY changed)
    Q_PROPERTY(int discovered READ discovered NOTIFY changed)
    Q_PROPERTY(qint64 messages READ messages NOTIFY changed)
    Q_PROPERTY(double messageRate READ messageRate NOTIFY changed)
    Q_PROPERTY(double peakFrequency READ peakFrequency NOTIFY changed)
    Q_PROPERTY(double peakPower READ peakPower NOTIFY changed)
    Q_PROPERTY(QString selected READ selected WRITE setSelected NOTIFY changed)
    Q_PROPERTY(QVariantMap selectedAircraft READ selectedAircraft NOTIFY changed)
public:
    explicit Receiver(QObject *parent=nullptr);
    ~Receiver() override;
    QString mode()const{return m_mode;}
    bool running()const{return m_running;}
    QString status()const{return m_status;}
    QString diagnostic()const{return m_diagnostic;}
    double frequency()const{return m_frequency;}
    double gain()const{return m_gain;}
    QVariantList aircraft()const{return m_store.rows();}
    int located()const{return m_store.located();}
    int discovered()const{return m_seen.size();}
    qint64 messages()const{return m_store.messages;}
    double messageRate()const{return m_rate;}
    double peakFrequency()const{return m_peakFrequency;}
    double peakPower()const{return m_peakPower;}
    QString selected()const{return m_selected;}
    QVariantMap selectedAircraft()const;
    const AircraftStore &store()const{return m_store;}
    void setSelected(const QString &hex);
    Q_INVOKABLE void sky(bool receive=true);
    Q_INVOKABLE void tune(double mhz, bool receive=true);
    Q_INVOKABLE void setGain(double gain);
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
signals:
    void changed();
    void spectrumFrame(const QVector<double>&bins);
    void iqChunk(const QByteArray&bytes);
    void resetPlot();
private:
    void readAircraft();
    void readSpectrum();
    QProcess m_process;
    QTimer m_poll, m_fft;
    QTemporaryDir m_json;
    QByteArray m_iq;
    QString m_mode="sky", m_status="Ready to receive", m_diagnostic, m_selected;
    double m_frequency=99.5, m_gain=49.6, m_rate=0, m_lastJsonTime=0;
    double m_peakFrequency=0, m_peakPower=-120;
    bool m_running=false, m_stopping=false;
    qint64 m_lastSamples=0, m_lastMessages=0;
    AircraftStore m_store;
    QSet<QString> m_seen;
};
