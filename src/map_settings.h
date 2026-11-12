// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QObject>
#include "geo.h"
class MapSettings:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(double latitude READ latitude NOTIFY changed)
    Q_PROPERTY(double longitude READ longitude NOTIFY changed)
    Q_PROPERTY(QString label READ label NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool online READ online WRITE setOnline NOTIFY changed)
public:
    explicit MapSettings(bool testing=false,QObject*parent=nullptr);
    bool configured()const{return m_configured;}
    double latitude()const{return m_lat;}
    double longitude()const{return m_lon;}
    QString label()const{return m_label;}
    QString error()const{return m_error;}
    bool online()const{return m_online;}
    bool testing()const{return m_testing;}
    QPointF location()const{return {m_lon,m_lat};}
    void setOnline(bool value);
    Q_INVOKABLE bool setLocation(double latitude,double longitude,const QString&label);
    Q_INVOKABLE double distanceTo(double latitude,double longitude)const;
    Q_INVOKABLE double bearingTo(double latitude,double longitude)const;
signals:
    void changed();
    void locationChanged();
private:
    bool m_configured=false,m_online=true,m_testing=false;
    double m_lat=0,m_lon=0;
    QString m_label,m_error;
};
