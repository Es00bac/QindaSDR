// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "remote_id.h"
#include <QObject>
#include <QSqlDatabase>
#include <QVariantList>
class DroneLog : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)
    Q_PROPERTY(QVariantMap selected READ selected NOTIFY changed)
    Q_PROPERTY(QVariantList encounters READ encounters NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(qint64 observations READ observations NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString path READ path CONSTANT)
    Q_PROPERTY(QString exportStatus READ exportStatus NOTIFY changed)
public:
    explicit DroneLog(const QString &path,QObject *parent=nullptr);
    ~DroneLog() override;
    bool record(const RemoteId::Identity &identity,const QString &address,int rssi,qint64 timeMs);
    bool recordFrom(const RemoteId::Identity &identity,const QString &address,int rssi,qint64 timeMs,const QString&source);
    bool isOpen()const{return m_db.isOpen()&&m_error.isEmpty();}
    QVariantList rows()const;
    QString query()const{return m_query;}
    void setQuery(const QString &value);
    QVariantMap selected()const;
    QVariantList encounters()const;
    int total()const;
    qint64 observations()const;
    QString error()const{return m_error;}
    QString path()const{return m_path;}
    QString exportStatus()const{return m_exportStatus;}
    Q_INVOKABLE void select(int type,const QString &id);
    Q_INVOKABLE void copySelected();
    Q_INVOKABLE void exportCsv();
    Q_INVOKABLE void openComplianceSearch();
    static QString csvCell(QString value);
signals:
    void changed();
private:
    QSqlDatabase m_db;
    QString m_path,m_connection,m_error,m_query,m_selectedId,m_exportStatus;
    int m_selectedType=0;
};
