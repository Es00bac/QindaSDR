// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QObject>
#include <QVariantList>
// Saved frequencies. Stored as JSON in the user's data directory; an empty
// path keeps them in memory only (tests and --check).
class Bookmarks : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
public:
    explicit Bookmarks(const QString &path = {}, QObject *parent = nullptr);
    QVariantList items() const { return m_items; }
    Q_INVOKABLE bool add(const QString &name, double mhz, const QString &mode, double bandwidthHz);
    Q_INVOKABLE void remove(int index);
    // Well-known United States channels (weather radio, calling frequencies…).
    Q_INVOKABLE int addCommonChannels();
signals:
    void changed();
private:
    void load();
    void save();
    QString m_path;
    QVariantList m_items;
};
