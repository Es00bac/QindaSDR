// SPDX-License-Identifier: LGPL-3.0-or-later
#include "bandplan.h"
#include <cmath>
namespace Bandplan {
const QVector<Band> &bands() {
    // Narrower, more specific entries come first so they win a lookup.
    static const QVector<Band> table{
        {0.530e6, 1.705e6, "AM broadcast", "am", 10000, 10000, "broadcast"},
        {1.8e6, 2.0e6, "160 m amateur", "lsb", 2700, 100, "amateur"},
        {3.5e6, 4.0e6, "80 m amateur", "lsb", 2700, 100, "amateur"},
        {5.9e6, 6.2e6, "49 m shortwave broadcast", "am", 8000, 5000, "broadcast"},
        {7.0e6, 7.3e6, "40 m amateur", "lsb", 2700, 100, "amateur"},
        {9.4e6, 9.9e6, "31 m shortwave broadcast", "am", 8000, 5000, "broadcast"},
        {10.1e6, 10.15e6, "30 m amateur", "cw", 500, 10, "amateur"},
        {11.6e6, 12.1e6, "25 m shortwave broadcast", "am", 8000, 5000, "broadcast"},
        {14.0e6, 14.35e6, "20 m amateur", "usb", 2700, 100, "amateur"},
        {15.1e6, 15.8e6, "19 m shortwave broadcast", "am", 8000, 5000, "broadcast"},
        {18.068e6, 18.168e6, "17 m amateur", "usb", 2700, 100, "amateur"},
        {21.0e6, 21.45e6, "15 m amateur", "usb", 2700, 100, "amateur"},
        {24.89e6, 24.99e6, "12 m amateur", "usb", 2700, 100, "amateur"},
        {26.965e6, 27.405e6, "Citizens band", "am", 8000, 10000, "mobile", 26.965e6},
        {28.0e6, 29.7e6, "10 m amateur", "usb", 2700, 100, "amateur"},
        {50.0e6, 54.0e6, "6 m amateur", "usb", 2700, 100, "amateur"},
        {87.9e6, 108.0e6, "FM broadcast", "wfm", 200000, 200000, "broadcast", 87.9e6},
        {108.0e6, 117.975e6, "Aviation navigation", "am", 8000, 50000, "aviation"},
        {117.975e6, 137.0e6, "Aviation voice", "am", 8000, 25000, "aviation"},
        {137.0e6, 138.0e6, "Weather satellite downlinks", "off", 40000, 5000, "satellite"},
        {144.0e6, 148.0e6, "2 m amateur", "nfm", 16000, 5000, "amateur"},
        {150.8e6, 156.0e6, "VHF land mobile", "nfm", 12500, 7500, "mobile"},
        {156.0e6, 157.45e6, "Marine VHF", "nfm", 16000, 25000, "marine"},
        {157.45e6, 160.2e6, "VHF land mobile", "nfm", 12500, 7500, "mobile"},
        {160.2e6, 161.6e6, "Railroad", "nfm", 12500, 7500, "mobile", 160.215e6},
        {161.6e6, 162.0375e6, "Marine VHF and AIS", "nfm", 16000, 25000, "marine"},
        {162.3875e6, 162.5625e6, "NOAA Weather Radio", "nfm", 16000, 25000, "weather"},
        {222.0e6, 225.0e6, "1.25 m amateur", "nfm", 16000, 5000, "amateur"},
        {225.0e6, 400.0e6, "Military aviation", "am", 8000, 25000, "aviation"},
        {314.0e6, 316.0e6, "315 MHz remotes and sensors", "off", 0, 25000, "devices"},
        {433.05e6, 434.79e6, "433 MHz devices", "off", 0, 25000, "devices"},
        {420.0e6, 450.0e6, "70 cm amateur", "nfm", 16000, 5000, "amateur"},
        {462.5375e6, 462.7375e6, "FRS / GMRS", "nfm", 12500, 12500, "mobile", 462.55e6},
        {467.5375e6, 467.7375e6, "FRS / GMRS", "nfm", 12500, 12500, "mobile", 467.5625e6},
        {450.0e6, 470.0e6, "UHF land mobile", "nfm", 12500, 12500, "mobile"},
        {470.0e6, 608.0e6, "Digital television", "off", 0, 6000000, "broadcast"},
        {902.0e6, 928.0e6, "915 MHz devices", "off", 0, 25000, "devices"},
        {960.0e6, 1215.0e6, "Aeronautical navigation and ADS-B", "off", 0, 1000000, "navigation"},
        {1240.0e6, 1300.0e6, "23 cm amateur", "nfm", 16000, 25000, "amateur"},
        {1525.0e6, 1559.0e6, "L-band satellite downlinks", "off", 0, 5000, "satellite"},
        {1559.0e6, 1610.0e6, "Satellite navigation", "off", 0, 1000000, "navigation"},
        {1670.0e6, 1710.0e6, "Weather satellite downlinks", "off", 0, 100000, "satellite"},
        {2390.0e6, 2400.0e6, "13 cm amateur", "nfm", 16000, 25000, "amateur"},
        {2400.0e6, 2483.5e6, "2.4 GHz Wi-Fi and Bluetooth", "off", 0, 1000000, "devices"},
    };
    return table;
}
const Band *find(double hz) {
    for (const auto &band : bands()) if (hz >= band.lowHz && hz <= band.highHz) return &band;
    return nullptr;
}
static QVariantMap toMap(const Band &b) {
    return {{"name", QString::fromLatin1(b.name)}, {"mode", QString::fromLatin1(b.mode)}, {"bandwidth", b.bandwidthHz}, {"step", b.stepHz},
        {"kind", QString::fromLatin1(b.kind)}, {"low", b.lowHz / 1e6}, {"high", b.highHz / 1e6}};
}
QVariantMap describe(double hz) {
    const Band *band = find(hz);
    return band ? toMap(*band) : QVariantMap{};
}
QVariantList inRange(double lowHz, double highHz) {
    QVariantList out;
    for (const auto &band : bands()) if (band.highHz > lowHz && band.lowHz < highHz) out.append(toMap(band));
    return out;
}
double snap(double hz) {
    const Band *band = find(hz);
    if (!band || band->stepHz <= 0) return hz;
    const double origin = band->rasterHz;
    return origin + std::round((hz - origin) / band->stepHz) * band->stepHz;
}
}
