// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <qindatk/geographic_map_canvas.h>
#include "receiver.h"
#include "map_settings.h"
#include "map_tiles.h"
#include <QTimer>
class AircraftMap:public QindaTK::GeographicMapCanvas {
    Q_OBJECT
    Q_PROPERTY(Receiver* receiver READ receiver WRITE setReceiver NOTIFY receiverChanged)
    Q_PROPERTY(MapSettings* settings READ settings WRITE setSettings NOTIFY settingsChanged)
    Q_PROPERTY(QString mapStatus READ mapStatus NOTIFY mapStatusChanged)
    Q_PROPERTY(QString attribution READ attribution CONSTANT)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY paletteChanged)
    Q_PROPERTY(QColor foreground MEMBER m_foreground NOTIFY paletteChanged)
    Q_PROPERTY(QColor labelBackground MEMBER m_labelBackground NOTIFY paletteChanged)
public:
    explicit AircraftMap(QQuickItem*parent=nullptr);
    Receiver*receiver()const{return m_receiver;}
    MapSettings*settings()const{return m_settings;}
    void setReceiver(Receiver*value);
    void setSettings(MapSettings*value);
    QString mapStatus()const;
    QString attribution()const{return m_tiles.attribution();}
    void paint(QPainter*painter)override;
    Q_INVOKABLE void centerReceiver();
    Q_INVOKABLE void fitAircraft();
    Q_INVOKABLE void retryTiles(){m_tiles.retry();}
signals:
    void receiverChanged();
    void settingsChanged();
    void mapStatusChanged();
    void paletteChanged();
protected:
    void geometryChange(const QRectF&now,const QRectF&before)override;
    void mousePressEvent(QMouseEvent*event)override;
    void mouseReleaseEvent(QMouseEvent*event)override;
private:
    void refreshTiles();
    void receiverUpdate();
    QPointF point(QPointF coordinates)const;
    void paintTracks(QPainter*painter);
    void paintStation(QPainter*painter);
    void label(QPainter*painter,QPointF at,const QString&text,const QString&secondary={});
    Receiver*m_receiver=nullptr;
    MapSettings*m_settings=nullptr;
    MapTiles m_tiles;
    QTimer m_saveCamera,m_refresh;
    bool m_viewReady=false;
    struct Tile{QString key;QRectF rect;};
    QList<Tile>m_visible;
    QHash<QString,QPointF>m_targets;
    QPointF m_press;
    QColor m_accent,m_foreground,m_labelBackground;
};
