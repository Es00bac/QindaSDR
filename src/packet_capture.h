// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "receiver.h"
#include "burst_detector.h"
#include <QFile>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>
class PacketCapture:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString diagnostic READ diagnostic NOTIFY changed)
    Q_PROPERTY(QVariantList captures READ captures NOTIFY changed)
    Q_PROPERTY(QVariantList packets READ packets NOTIFY changed)
    Q_PROPERTY(qint64 usedBytes READ usedBytes NOTIFY changed)
    Q_PROPERTY(int decodedCount READ decodedCount NOTIFY changed)
    Q_PROPERTY(QString directory READ directory CONSTANT)
    Q_PROPERTY(double frequency READ frequency WRITE setFrequency NOTIFY changed)
    Q_PROPERTY(int captureCount READ captureCount NOTIFY changed)
public:
    explicit PacketCapture(Receiver*receiver,const QString&directory,QObject*parent=nullptr);
    ~PacketCapture()override;
    bool active()const{return m_active;}
    QString status()const{return m_status;}
    QString diagnostic()const{return m_diagnostic;}
    QVariantList captures()const{return m_captures;}
    QVariantList packets()const{return m_packets;}
    qint64 usedBytes()const{return m_usedBytes;}
    int decodedCount()const{return m_decodedCount;}
    QString directory()const{return m_directory;}
    double frequency()const{return m_frequency;}
    int captureCount()const{return m_captureCount;}
    void setFrequency(double value);
    static bool valid(double mhz);
    Q_INVOKABLE void start(double frequency=0);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void captureNow();
    Q_INVOKABLE void openDirectory();
    Q_INVOKABLE void refresh();
    void ingest(const QByteArray&iq);
signals:
    void changed();
private:
    void stopWithStatus(const QString&text);
    void decodedOutput();
    void saveBurst(const RadioBurst&burst,const QString&detector);
    bool writeJson(const QString&path,const QJsonObject&object);
    Receiver*m_receiver;
    QString m_directory,m_session,m_status="Device capture is stopped",m_diagnostic;
    bool m_active=false,m_stopping=false;
    QProcess m_decoder;
    QTimer m_scan;
    BurstDetector m_detector;
    QByteArray m_stdout,m_manual;
    int m_manualRemaining=0,m_sequence=0,m_decodedCount=0;
    int m_captureCount=0;
    double m_frequency=915.0;
    qint64 m_usedBytes=0;
    QVariantList m_captures,m_packets;
    QFile m_jsonl;
    static constexpr qint64 budget=512LL*1024*1024;
};
