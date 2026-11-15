// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
// United States (ITU Region 2) allocations as listening hints. A band entry
// suggests how signals there are usually modulated; it never asserts that a
// particular signal is present or what it carries.
namespace Bandplan {
struct Band {
    double lowHz, highHz;
    const char *name;
    const char *mode;        // demodulator hint, "off" where nothing here is plain audio
    double bandwidthHz, stepHz;
    const char *kind;        // broadcast, aviation, amateur, mobile, weather, marine, devices, satellite, navigation
    double rasterHz = 0;     // channel grid origin when channels do not sit on multiples of the step
};
const QVector<Band> &bands();
const Band *find(double hz);
QVariantMap describe(double hz);
QVariantList inRange(double lowHz, double highHz);
// Nearest channel on the band's grid; the frequency itself outside any band.
double snap(double hz);
}
