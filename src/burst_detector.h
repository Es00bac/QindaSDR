// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QByteArray>
#include <QVector>
struct RadioBurst { QByteArray iq; double aboveNoiseDb=0; bool truncated=false; };
class BurstDetector {
public:
    QVector<RadioBurst> feed(const QByteArray&iq);
    void reset();
    RadioBurst finish();
private:
    QByteArray m_pending,m_pre,m_capture;
    double m_noise=0,m_peak=0;
    int m_warmup=0,m_quiet=0,m_high=0,m_cooldown=0;
};
