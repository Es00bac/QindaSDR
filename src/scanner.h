// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "receiver.h"
#include <QTimer>
// Finds signals with the spectrum instead of stepping channel by channel: the
// receiver sees about 2 MHz at once, so each hop checks hundreds of channels.
// It reports energy that stands above the noise; it does not identify it.
class Scanner : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString task READ task NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    Q_PROPERTY(QVariantList activities READ activities CONSTANT)
public:
    explicit Scanner(Receiver *receiver, QObject *parent = nullptr);
    bool active() const { return m_task != Idle; }
    QString task() const;
    QString status() const { return m_status; }
    QVariantList results() const { return m_results; }
    QVariantList activities() const;
    Q_INVOKABLE void seek(int direction);                           // next signal in this band, then stop
    Q_INVOKABLE void scan(double lowMhz, double highMhz);           // pause on activity, move on when quiet
    Q_INVOKABLE void survey(double lowMhz, double highMhz);         // list every signal in a range
    Q_INVOKABLE void strongest(const QVariantList &channelsMhz);    // tune the strongest of these channels
    Q_INVOKABLE bool activity(const QString &id);                   // one-step listening setups
    Q_INVOKABLE void stop();
signals:
    void changed();
    void surveyFinished(const QVariantList &results);
private:
    enum Task { Idle, Seek, Scan, Survey, Strongest };
    void begin(Task task, double lowHz, double highHz, int direction);
    void frame(const QVector<float> &bins, double centreHz, double rate);
    bool findNext(const QVector<float> &bins, double centreHz, double rate);
    void hop(double centreHz, double rate);
    void finish(const QString &status);
    void listen();
    Receiver *m_receiver;
    QTimer m_listen;
    Task m_task = Idle;
    QString m_status = "Scanner idle";
    QVariantList m_results, m_channels;
    double m_lowHz = 0, m_highHz = 0, m_cursorHz = 0, m_homeCentre = 0, m_homeVfo = 0, m_startHz = 0;
    int m_direction = 1, m_wait = 0, m_hops = 0, m_quietMs = 0, m_savedSquelch = -1;
    bool m_listening = false, m_wrapped = false;
};
