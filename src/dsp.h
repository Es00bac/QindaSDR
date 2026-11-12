// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QByteArray>
#include <QVector>
namespace Sdr {
constexpr int fftSize = 2048;
constexpr double sampleRate = 2048000.0;
// FFT-shifted Hann-window spectrum, dBFS per coherent FFT bin.
QVector<double> spectrum(const QByteArray &iq);
}
