// SPDX-License-Identifier: LGPL-3.0-or-later
#include "bookmarks.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
Bookmarks::Bookmarks(const QString &path, QObject *parent) : QObject(parent), m_path(path) { load(); }
void Bookmarks::load() {
    if (m_path.isEmpty()) return;
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly)) return;
    for (const auto &entry : QJsonDocument::fromJson(file.read(1024 * 1024)).array()) {
        const auto item = entry.toObject().toVariantMap();
        const double mhz = item.value("mhz").toDouble();
        if (std::isfinite(mhz) && mhz > 0 && mhz < 7000 && m_items.size() < 1000) m_items.append(item);
    }
}
void Bookmarks::save() {
    if (m_path.isEmpty()) return;
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) return;
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    file.write(QJsonDocument(QJsonArray::fromVariantList(m_items)).toJson());
    file.commit();
}
bool Bookmarks::add(const QString &name, double mhz, const QString &mode, double bandwidthHz) {
    if (!std::isfinite(mhz) || mhz <= 0 || mhz >= 7000 || m_items.size() >= 1000) return false;
    for (const auto &item : m_items) if (std::abs(item.toMap().value("mhz").toDouble() - mhz) < 0.0005) return false;
    const QString label = name.trimmed().left(48);
    m_items.append(QVariantMap{{"name", label.isEmpty() ? QString("%1 MHz").arg(mhz, 0, 'f', 4) : label}, {"mhz", mhz}, {"mode", mode},
        {"bandwidth", bandwidthHz}, {"label", label.isEmpty() ? QString::number(mhz, 'f', 3) : label}});
    std::sort(m_items.begin(), m_items.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value("mhz").toDouble() < b.toMap().value("mhz").toDouble(); });
    save();
    emit changed();
    return true;
}
void Bookmarks::remove(int index) {
    if (index < 0 || index >= m_items.size()) return;
    m_items.removeAt(index);
    save();
    emit changed();
}
int Bookmarks::addCommonChannels() {
    struct Channel { const char *name; double mhz; const char *mode; double bandwidth; };
    static const Channel channels[] = {
        {"NOAA weather 1", 162.400, "nfm", 16000}, {"NOAA weather 2", 162.425, "nfm", 16000}, {"NOAA weather 3", 162.450, "nfm", 16000},
        {"NOAA weather 4", 162.475, "nfm", 16000}, {"NOAA weather 5", 162.500, "nfm", 16000}, {"NOAA weather 6", 162.525, "nfm", 16000},
        {"NOAA weather 7", 162.550, "nfm", 16000}, {"APRS packet", 144.390, "nfm", 16000}, {"2 m FM calling", 146.520, "nfm", 16000},
        {"70 cm FM calling", 446.000, "nfm", 16000}, {"Aviation emergency", 121.500, "am", 8000}, {"Marine channel 16", 156.800, "nfm", 16000},
        {"ISS voice and SSTV", 145.800, "nfm", 16000}, {"ISS packet", 145.825, "nfm", 16000}, {"MURS 1", 151.820, "nfm", 12500},
        {"MURS 2", 151.880, "nfm", 12500}, {"MURS 3", 151.940, "nfm", 12500}, {"MURS 4", 154.570, "nfm", 16000}, {"MURS 5", 154.600, "nfm", 16000},
        {"FRS / GMRS 1", 462.5625, "nfm", 12500}, {"CB channel 19", 27.185, "am", 8000}, {"WWV time signal", 10.000, "am", 8000}};
    int added = 0;
    for (const auto &c : channels) added += add(QString::fromLatin1(c.name), c.mhz, QString::fromLatin1(c.mode), c.bandwidth) ? 1 : 0;
    return added;
}
