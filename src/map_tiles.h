// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QObject>
#include <QCache>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QSet>
class MapTiles:public QObject {
    Q_OBJECT
public:
    explicit MapTiles(QObject*parent=nullptr);
    void setVisible(const QSet<QString>&keys,bool online);
    QImage image(const QString&key)const;
    QString status()const;
    QString attribution()const{return m_attribution;}
    void retry();
signals:
    void changed();
private:
    void pump();
    QUrl url(const QString&key)const;
    QImage decode(QByteArray bytes)const;
    QNetworkAccessManager m_network;
    QNetworkDiskCache*m_disk=nullptr;
    mutable QCache<QString,QImage>m_images;
    QHash<QString,QNetworkReply*>m_pending;
    QSet<QString>m_visible,m_failed;
    bool m_online=false;
    QString m_template,m_attribution;
};
