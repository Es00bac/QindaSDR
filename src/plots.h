// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "receiver.h"
#include <QQuickPaintedItem>
#include <QImage>
class RadioPlot : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Receiver* receiver READ receiver WRITE setReceiver NOTIFY receiverChanged)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY paletteChanged)
    Q_PROPERTY(QColor foreground MEMBER m_foreground NOTIFY paletteChanged)
    Q_PROPERTY(QColor background MEMBER m_background NOTIFY paletteChanged)
    Q_PROPERTY(QColor gridColor MEMBER m_grid NOTIFY paletteChanged)
public:
    explicit RadioPlot(QQuickItem*parent=nullptr);
    Receiver*receiver()const{return m_receiver;}
    void setReceiver(Receiver*receiver);
    void paint(QPainter *p) override;
signals:
    void receiverChanged();
    void paletteChanged();
protected:
    void mousePressEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
private:
    void paintSky(QPainter *p);
    void paintSpectrum(QPainter *p);
    Receiver*m_receiver=nullptr;
    QVector<double> m_bins;
    QImage m_waterfall;
    QColor m_accent, m_foreground, m_background, m_grid;
    QHash<QString,QPointF> m_targets;
    double m_zoom=1;
    double m_colorFloor=-120;
};
