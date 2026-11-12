// SPDX-License-Identifier: LGPL-3.0-or-later
#include "dsp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
namespace Sdr {
QVector<double> spectrum(const QByteArray &iq) {
    constexpr int n = fftSize;
    const int frames = std::min(16, int(iq.size() / (n * 2)));
    if (!frames) return {};
    std::array<double, n> powers{};
    for (int f = 0; f < frames; ++f) {
        std::array<std::complex<double>, n> a;
        std::complex<double> mean{};
        const auto *raw = reinterpret_cast<const unsigned char *>(iq.constData()) + f*n*2;
        for (int i=0; i<n; ++i) {
            a[i] = {(raw[2*i]-127.5)/127.5, (raw[2*i+1]-127.5)/127.5};
            mean += a[i];
        }
        mean /= n;
        for (int i=0; i<n; ++i)
            a[i] = (a[i]-mean) * (0.5-0.5*std::cos(2*std::numbers::pi*i/n));
        for (int i=1,j=0; i<n; ++i) {
            int bit=n>>1;
            for (; j&bit; bit>>=1) j^=bit;
            j^=bit;
            if (i<j) std::swap(a[i],a[j]);
        }
        for (int len=2; len<=n; len<<=1) {
            const auto step=std::polar(1.0,-2*std::numbers::pi/len);
            for (int i=0; i<n; i+=len) {
                std::complex<double> w=1;
                for (int j=0; j<len/2; ++j) {
                    auto u=a[i+j], v=a[i+j+len/2]*w;
                    a[i+j]=u+v; a[i+j+len/2]=u-v; w*=step;
                }
            }
        }
        for (int i=0; i<n; ++i) powers[i] += std::norm(a[(i+n/2)%n])/(n*n/4.0);
    }
    QVector<double> out(n);
    for (int i=0; i<n; ++i) out[i]=10*std::log10(std::max(1e-12,powers[i]/frames));
    return out;
}
}
