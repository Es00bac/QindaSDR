// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "esp_spectrum.h"
#include <QQuickPaintedItem>
#include <QImage>
class EspPlot:public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(EspSpectrum* receiver READ receiver WRITE setReceiver NOTIFY receiverChanged)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY paletteChanged)
    Q_PROPERTY(QColor foreground MEMBER m_foreground NOTIFY paletteChanged)
    Q_PROPERTY(QColor background MEMBER m_background NOTIFY paletteChanged)
    Q_PROPERTY(QColor gridColor MEMBER m_grid NOTIFY paletteChanged)
public:
    explicit EspPlot(QQuickItem*parent=nullptr);
    EspSpectrum*receiver()const{return m_receiver;}
    void setReceiver(EspSpectrum*receiver);
    void paint(QPainter*p)override;
signals:
    void receiverChanged();
    void paletteChanged();
private:
    void frame(const QVector<double>&bins);
    EspSpectrum*m_receiver=nullptr;
    QVector<double>m_bins;
    QImage m_waterfall;
    QColor m_accent,m_foreground,m_background,m_grid;
    double m_floor=-80;
};
