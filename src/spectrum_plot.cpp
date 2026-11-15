// SPDX-License-Identifier: LGPL-3.0-or-later
#include "spectrum_plot.h"
#include "bandplan.h"
#include <QDateTime>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
namespace {
constexpr int historyRows = 720, maxColumns = 4096;
QHash<QString, SpectrumPlot *> &registry() { static QHash<QString, SpectrumPlot *> plots; return plots; }
QColor kindColour(const QString &kind) {
    static const QHash<QString, QColor> colours{{"broadcast", "#e0a030"}, {"aviation", "#5aa0ff"}, {"amateur", "#5fd08a"}, {"mobile", "#c08cff"},
        {"weather", "#40d0d0"}, {"marine", "#4f8cff"}, {"devices", "#ff7a59"}, {"satellite", "#ffd166"}, {"navigation", "#9aa4b2"}};
    return colours.value(kind, QColor("#9aa4b2"));
}
double niceStep(double raw) {
    const double power = std::pow(10.0, std::floor(std::log10(std::max(raw, 1e-9)))), scaled = raw / power;
    return (scaled <= 1 ? 1 : scaled <= 2 ? 2 : scaled <= 5 ? 5 : 10) * power;
}
QColor gradient(const QList<QColor> &stops, double v) {
    const double position = std::clamp(v, 0.0, 1.0) * (stops.size() - 1);
    const int index = std::min(int(position), int(stops.size()) - 2);
    const double t = position - index;
    const QColor a = stops[index], b = stops[index + 1];
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t, a.blueF() + (b.blueF() - a.blueF()) * t);
}
}

SpectrumPlot::SpectrumPlot(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setFlag(ItemAcceptsInputMethod, false);
    setActiveFocusOnTab(true);
    connect(this, &SpectrumPlot::styleChanged, this, [this] { update(); });
}
SpectrumPlot::~SpectrumPlot() { if (registry().value(m_role) == this) registry().remove(m_role); }
SpectrumPlot *SpectrumPlot::find(const QString &role) { return registry().value(role, nullptr); }
void SpectrumPlot::setRole(const QString &role) {
    if (registry().value(m_role) == this) registry().remove(m_role);
    m_role = role;
    if (!role.isEmpty()) registry().insert(role, this);
}
void SpectrumPlot::setSource(QObject *source) {
    if (m_source == source) return;
    if (m_source) disconnect(m_source, nullptr, this, nullptr);
    m_source = source;
    if (source) {
        connect(source, SIGNAL(spectrumFrame(QVector<float>,double,double)), this, SLOT(frame(QVector<float>,double,double)));
        connect(source, SIGNAL(resetPlot()), this, SLOT(reset()));
    }
    emit sourceChanged();
    update();
}
void SpectrumPlot::setPeakHold(bool on) {
    if (on == m_peakHold) return;
    m_peakHold = on;
    m_peaks = m_bins;
    emit styleChanged();
}
void SpectrumPlot::reset() {
    m_bins.clear(); m_average.clear(); m_peaks.clear();
    m_waterfall = QImage(); m_row = 0; m_rowsFilled = 0; m_haveFloor = false; m_rowDebt = 0;
    update();
}
void SpectrumPlot::clearPeaks() { m_peaks = m_bins; update(); }
void SpectrumPlot::clearHistory() { if (!m_waterfall.isNull()) m_waterfall.fill(0); m_rowsFilled = 0; update(); }
void SpectrumPlot::resetView() { m_viewLow = 0; m_viewHigh = 1; emit viewChanged(); update(); }
void SpectrumPlot::zoomBy(double factor) { zoomAt(factor, (m_viewLow + m_viewHigh) / 2); }
void SpectrumPlot::zoomAt(double factor, double fraction) {
    const double current = m_viewHigh - m_viewLow, minimum = m_bins.isEmpty() ? 0.02 : std::max(0.004, 48.0 / m_bins.size());
    const double width = std::clamp(current / factor, minimum, 1.0), relative = (fraction - m_viewLow) / current;
    m_viewLow = std::clamp(fraction - relative * width, 0.0, 1.0 - width);
    m_viewHigh = m_viewLow + width;
    emit viewChanged();
    update();
}

void SpectrumPlot::frame(const QVector<float> &bins, double centreHz, double spanHz) {
    if (bins.isEmpty() || spanHz <= 0) return;
    const int n = int(bins.size()), columns = std::min(n, maxColumns);
    const bool resized = m_bins.size() != n || spanHz != m_spanHz || m_waterfall.width() != columns;
    if (resized) {
        m_waterfall = QImage(columns, historyRows, QImage::Format_Indexed8);
        m_waterfall.fill(0);
        m_average = bins; m_peaks = bins;
        m_rowMax = QVector<float>(columns, -200.0f);
        m_row = 0; m_rowsFilled = 0; m_haveFloor = false;
    } else if (centreHz != m_centreHz) {
        // Keep history aligned with frequency when the receiver is retuned:
        // slide what is still in view, and blank what is not.
        const double shift = (centreHz - m_centreHz) / spanHz;
        if (std::abs(shift) >= 1) { m_waterfall.fill(0); m_rowsFilled = 0; m_average = bins; m_peaks = bins; }
        else {
            const int binShift = int(std::lround(shift * n)), pixelShift = int(std::lround(shift * columns));
            auto slide = [&](QVector<float> &data) {
                QVector<float> moved = bins;
                for (int i = 0; i < n; ++i) { const int from = i + binShift; if (from >= 0 && from < n) moved[i] = data[from]; }
                data = moved;
            };
            slide(m_average); slide(m_peaks);
            for (int y = 0; y < historyRows && pixelShift; ++y) {
                uchar *line = m_waterfall.scanLine(y);
                if (pixelShift > 0) { std::memmove(line, line + pixelShift, size_t(columns - pixelShift)); std::memset(line + columns - pixelShift, 0, size_t(pixelShift)); }
                else { std::memmove(line - pixelShift, line, size_t(columns + pixelShift)); std::memset(line, 0, size_t(-pixelShift)); }
            }
            std::fill(m_rowMax.begin(), m_rowMax.end(), -200.0f);
        }
    }
    m_bins = bins; m_centreHz = centreHz; m_spanHz = spanHz;
    const float keep = float(std::clamp(m_smoothing, 0.0, 0.97));
    float peak = -200;
    for (int i = 0; i < n; ++i) {
        m_average[i] = keep * m_average[i] + (1 - keep) * bins[i];
        if (m_peakHold) m_peaks[i] = std::max(m_peaks[i], bins[i]);
        if (std::abs(i - n / 2) > 2) peak = std::max(peak, bins[i]);
        const int column = int(qint64(i) * columns / n);
        m_rowMax[column] = std::max(m_rowMax[column], bins[i]);
    }
    auto sorted = bins;
    const int fifth = n / 5;
    std::nth_element(sorted.begin(), sorted.begin() + fifth, sorted.end());
    m_floor = m_haveFloor ? m_floor * 0.92 + sorted[fifth] * 0.08 : sorted[fifth];
    const double wantBottom = std::floor((m_floor - 12) / 10) * 10, wantTop = std::min(10.0, std::max(wantBottom + 60, std::ceil((double(peak) + 8) / 10) * 10));
    if (!m_haveFloor) { m_bottom = wantBottom; m_top = wantTop; }
    else { m_bottom += (wantBottom - m_bottom) * 0.15; m_top += (wantTop - m_top) * 0.15; }
    m_haveFloor = true;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const double elapsed = m_lastFrameMs ? std::clamp((nowMs - m_lastFrameMs) / 1000.0, 0.0, 0.5) : 0.04;
    m_lastFrameMs = nowMs;
    m_frameInterval = m_frameInterval * 0.9 + elapsed * 0.1;
    m_rowDebt = std::min(4.0, m_rowDebt + std::clamp(m_speed, 1, 60) * elapsed);
    // A row is only ever written from frames that arrived since the last row.
    if (m_rowDebt >= 1) { pushRow(); m_rowDebt -= std::floor(m_rowDebt); }
    update();
}
void SpectrumPlot::pushRow() {
    m_row = (m_row + historyRows - 1) % historyRows;
    uchar *line = m_waterfall.scanLine(m_row);
    for (int c = 0; c < m_waterfall.width(); ++c) line[c] = uchar(std::clamp(255 + int(std::lround(m_rowMax[c] * 2)), 0, 255));
    std::fill(m_rowMax.begin(), m_rowMax.end(), -200.0f);
    m_rowsFilled = std::min(historyRows, m_rowsFilled + 1);
}
QVector<QRgb> SpectrumPlot::colourTable(double lowDb, double highDb) const {
    static const QList<QList<QColor>> palettes{
        {},
        {"#440154", "#414487", "#2a788e", "#22a884", "#7ad151", "#fde725"},
        {"#000004", "#320a5e", "#781c6d", "#bc3754", "#ed6925", "#fbb61a", "#fcffa4"},
        {"#02040a", "#0b2a5b", "#1567b5", "#3fb7e8", "#b9f0ff", "#ffffff"},
        {"#050505", "#ffffff"}};
    QVector<QRgb> table(256);
    const double span = std::max(1.0, highDb - lowDb);
    for (int i = 0; i < 256; ++i) {
        const double v = std::clamp(((i - 255) / 2.0 - lowDb) / span, 0.0, 1.0);
        table[i] = m_palette <= 0 || m_palette >= palettes.size() ? QColor::fromHsvF(0.69 - v * 0.60, 0.82, 0.08 + 0.92 * std::pow(v, 0.8)).rgb()
                                                                 : gradient(palettes[m_palette], v).rgb();
    }
    return table;
}

SpectrumPlot::Layout SpectrumPlot::layout(const QSizeF &size) const {
    const double left = 52, right = 12, top = 22, bottom = 22, axis = 22;
    const double usable = std::max(40.0, size.height() - top - bottom - axis), plotHeight = std::max(20.0, usable * std::clamp(m_split, 0.15, 0.85));
    Layout l;
    l.plot = QRectF(left, top, std::max(10.0, size.width() - left - right), plotHeight);
    l.axis = QRectF(left, l.plot.bottom(), l.plot.width(), axis);
    l.waterfall = QRectF(left, l.axis.bottom(), l.plot.width(), std::max(1.0, usable - plotHeight));
    return l;
}
double SpectrumPlot::fractionAt(double x, const QRectF &rect) const { return m_viewLow + (x - rect.left()) / rect.width() * (m_viewHigh - m_viewLow); }
double SpectrumPlot::xOf(double hz, const QRectF &rect) const {
    const double fraction = (hz - m_centreHz) / m_spanHz + 0.5;
    return rect.left() + (fraction - m_viewLow) / (m_viewHigh - m_viewLow) * rect.width();
}
double SpectrumPlot::hoverMhz() const {
    if (!hovering() || m_spanHz <= 0) return 0;
    return hzAt(fractionAt(m_hover.x(), layout(QSizeF(width(), height())).plot)) / 1e6;
}
double SpectrumPlot::hoverDb() const {
    if (!hovering() || m_bins.isEmpty()) return -200;
    const double fraction = fractionAt(m_hover.x(), layout(QSizeF(width(), height())).plot);
    const auto &data = m_smoothing > 0 ? m_average : m_bins;
    return data[std::clamp(int(fraction * data.size()), 0, int(data.size()) - 1)];
}
void SpectrumPlot::paint(QPainter *painter) { draw(painter, QSizeF(width(), height())); }
QImage SpectrumPlot::renderImage(const QSize &size) {
    QImage image(size, QImage::Format_RGB32);
    QPainter painter(&image);
    const QPointF hover = m_hover;
    m_hover = {-1, -1};
    draw(&painter, QSizeF(size));
    m_hover = hover;
    return image;
}
void SpectrumPlot::draw(QPainter *p, const QSizeF &size) {
    p->fillRect(QRectF(QPointF(0, 0), size), m_background);
    p->setRenderHint(QPainter::Antialiasing);
    QFont font = p->font();
    font.setPixelSize(11);
    p->setFont(font);
    const Layout l = layout(size);
    p->setPen(m_foreground);
    p->drawText(QRectF(l.plot.left(), 2, l.plot.width(), 18), Qt::AlignLeft | Qt::AlignVCenter, m_caption);
    if (zoom() > 1.01) p->drawText(QRectF(l.plot.left(), 2, l.plot.width(), 18), Qt::AlignRight | Qt::AlignVCenter, QString("zoom ×%1").arg(zoom(), 0, 'f', 1));
    if (m_bins.isEmpty() || m_spanHz <= 0) {
        p->drawText(QRectF(l.plot.left() + 16, l.plot.top(), l.plot.width() - 32, l.waterfall.bottom() - l.plot.top()), Qt::AlignCenter | Qt::TextWordWrap, m_emptyText);
        return;
    }
    const double top = m_autoRange ? m_top : m_referenceDb, bottom = m_autoRange ? m_bottom : m_referenceDb - std::max(20.0, m_rangeDb);
    auto yOf = [&](double db) { return l.plot.top() + (top - db) / (top - bottom) * l.plot.height(); };
    const double dbStep = l.plot.height() / ((top - bottom) / 10) < 16 ? 20 : 10;
    for (double db = std::ceil(bottom / dbStep) * dbStep; db <= top + 0.01; db += dbStep) {
        const double y = yOf(db);
        p->setPen(m_grid); p->drawLine(QPointF(l.plot.left(), y), QPointF(l.plot.right(), y));
        p->setPen(m_foreground); p->drawText(QRectF(0, y - 8, l.plot.left() - 6, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(db, 'f', 0));
    }
    // Waterfall: newest row on top, one history row per pixel.
    if (!m_waterfall.isNull()) {
        m_waterfall.setColorTable(colourTable(m_autoRange ? m_floor - 3 : bottom, m_autoRange ? m_floor - 3 + std::max(10.0, m_contrastDb) : top));
        const int columns = m_waterfall.width(), rows = std::min(historyRows, int(l.waterfall.height()));
        const double sx = m_viewLow * columns, sw = std::max(1.0, (m_viewHigh - m_viewLow) * columns);
        const int first = std::min(rows, historyRows - m_row);
        p->setRenderHint(QPainter::SmoothPixmapTransform, sw > l.waterfall.width());
        p->drawImage(QRectF(l.waterfall.left(), l.waterfall.top(), l.waterfall.width(), first), m_waterfall, QRectF(sx, m_row, sw, first));
        if (rows > first) p->drawImage(QRectF(l.waterfall.left(), l.waterfall.top() + first, l.waterfall.width(), rows - first), m_waterfall, QRectF(sx, 0, sw, rows - first));
        if (rows < l.waterfall.height()) p->fillRect(QRectF(l.waterfall.left(), l.waterfall.top() + rows, l.waterfall.width(), l.waterfall.height() - rows), m_background);
        if (m_rowsFilled < rows) p->fillRect(QRectF(l.waterfall.left(), l.waterfall.top() + m_rowsFilled, l.waterfall.width(), rows - m_rowsFilled), m_background);
    }
    // Frequency axis.
    const double lowHz = hzAt(m_viewLow), highHz = hzAt(m_viewHigh);
    const double tick = niceStep((highHz - lowHz) / std::max(3.0, l.plot.width() / 110));
    const int decimals = std::clamp(int(std::ceil(-std::log10(tick / 1e6) - 1e-9)), 0, 6);
    for (double f = std::ceil(lowHz / tick) * tick; f <= highHz; f += tick) {
        const double x = xOf(f, l.plot);
        QColor line = m_grid;
        p->setPen(line); p->drawLine(QPointF(x, l.plot.top()), QPointF(x, l.plot.bottom()));
        line.setAlpha(90);
        p->setPen(line); p->drawLine(QPointF(x, l.waterfall.top()), QPointF(x, l.waterfall.bottom()));
        p->setPen(m_foreground);
        p->drawText(QRectF(x - 45, l.axis.top() + 3, 90, 16), Qt::AlignCenter, QString::number(f / 1e6, 'f', decimals));
    }
    p->save();
    p->setClipRect(QRectF(l.plot.left(), l.plot.top(), l.plot.width(), l.waterfall.bottom() - l.plot.top()));
    // Allocation strip: what this part of the spectrum is normally used for.
    if (m_showBands) {
        for (const auto &band : Bandplan::bands()) {
            if (band.highHz <= lowHz || band.lowHz >= highHz) continue;
            const double x0 = std::max(l.plot.left(), xOf(band.lowHz, l.plot)), x1 = std::min(l.plot.right(), xOf(band.highHz, l.plot));
            QColor colour = kindColour(QString::fromLatin1(band.kind));
            QColor fill = colour; fill.setAlpha(38);
            p->fillRect(QRectF(x0, l.plot.top(), x1 - x0, 14), fill);
            p->fillRect(QRectF(x0, l.plot.top(), x1 - x0, 2), colour);
            const QString name = QString::fromLatin1(band.name);
            if (p->fontMetrics().horizontalAdvance(name) + 8 < x1 - x0) { p->setPen(colour); p->drawText(QRectF(x0 + 4, l.plot.top() + 1, x1 - x0 - 8, 13), Qt::AlignLeft | Qt::AlignVCenter, name); }
        }
    }
    for (const auto &entry : m_channels) {
        const auto channel = entry.toMap();
        const double x0 = xOf(channel.value("lowMhz").toDouble() * 1e6, l.plot), x1 = xOf(channel.value("highMhz").toDouble() * 1e6, l.plot);
        if (x1 < l.plot.left() || x0 > l.plot.right()) continue;
        const double y = l.plot.top() + (m_showBands ? 18 : 4) + (channel.value("row").toInt() % 3) * 13;
        QColor colour = m_foreground; colour.setAlpha(170);
        p->setPen(colour);
        p->drawLine(QPointF(x0, y + 11), QPointF(x1, y + 11));
        p->drawLine(QPointF(x0, y + 7), QPointF(x0, y + 11)); p->drawLine(QPointF(x1, y + 7), QPointF(x1, y + 11));
        const QString label = channel.value("label").toString();
        if (p->fontMetrics().horizontalAdvance(label) + 4 < x1 - x0) p->drawText(QRectF(x0, y - 3, x1 - x0, 13), Qt::AlignCenter, label);
    }
    // Traces: each pixel column shows the strongest bin that falls inside it.
    const auto &main = m_smoothing > 0 ? m_average : m_bins;
    auto path = [&](const QVector<float> &data) {
        QPainterPath line;
        const int n = int(data.size()), pixels = std::max(2, int(l.plot.width()));
        for (int px = 0; px <= pixels; ++px) {
            const double f0 = m_viewLow + (m_viewHigh - m_viewLow) * px / pixels, f1 = m_viewLow + (m_viewHigh - m_viewLow) * (px + 1) / pixels;
            const int b0 = std::clamp(int(f0 * n), 0, n - 1), b1 = std::clamp(int(f1 * n), b0 + 1, n);
            float value = data[b0];
            for (int b = b0 + 1; b < b1; ++b) value = std::max(value, data[b]);
            const QPointF point(l.plot.left() + px * l.plot.width() / pixels, std::clamp(yOf(value), l.plot.top(), l.plot.bottom()));
            if (!px) line.moveTo(point); else line.lineTo(point);
        }
        return line;
    };
    p->setClipRect(l.plot);
    if (m_peakHold && m_peaks.size() == m_bins.size()) { QColor held = m_foreground; held.setAlpha(190); p->setPen(QPen(held, 1)); p->drawPath(path(m_peaks)); }
    QPainterPath trace = path(main);
    p->setPen(QPen(m_accent, 1.3)); p->drawPath(trace);
    trace.lineTo(l.plot.bottomRight()); trace.lineTo(l.plot.bottomLeft()); trace.closeSubpath();
    QColor under = m_accent; under.setAlpha(28);
    p->fillPath(trace, under);
    p->setClipRect(QRectF(l.plot.left(), l.plot.top(), l.plot.width(), l.waterfall.bottom() - l.plot.top()));
    // Tuned channel: carrier line and the filter passband.
    if (m_vfoHz > 0) {
        const double x = xOf(m_vfoHz, l.plot);
        if (m_filterHigh > m_filterLow) {
            const double x0 = xOf(m_vfoHz + m_filterLow, l.plot), x1 = xOf(m_vfoHz + m_filterHigh, l.plot);
            QColor band = m_accent; band.setAlpha(46);
            p->fillRect(QRectF(x0, l.plot.top(), std::max(1.0, x1 - x0), l.plot.height()), band);
            band.setAlpha(120);
            p->setPen(QPen(band, 1));
            p->drawLine(QPointF(x0, l.waterfall.top()), QPointF(x0, l.waterfall.bottom()));
            p->drawLine(QPointF(x1, l.waterfall.top()), QPointF(x1, l.waterfall.bottom()));
        }
        p->setPen(QPen(m_accent, 1.6));
        p->drawLine(QPointF(x, l.plot.top()), QPointF(x, l.plot.bottom()));
        QColor faint = m_accent; faint.setAlpha(150);
        p->setPen(QPen(faint, 1, Qt::DashLine));
        p->drawLine(QPointF(x, l.waterfall.top()), QPointF(x, l.waterfall.bottom()));
    }
    for (const auto &entry : m_markers) {
        const auto marker = entry.toMap();
        const double x = xOf(marker.value("mhz").toDouble() * 1e6, l.plot);
        if (x < l.plot.left() - 2 || x > l.plot.right() + 2) continue;
        const double y = l.plot.bottom();
        QPolygonF flag; flag << QPointF(x, y) << QPointF(x - 4, y - 7) << QPointF(x + 4, y - 7);
        p->setPen(Qt::NoPen); p->setBrush(m_foreground); p->drawPolygon(flag); p->setBrush(Qt::NoBrush);
        const QString label = marker.value("label").toString();
        if (!label.isEmpty() && zoom() >= 1) {
            p->save(); p->translate(x + 3, y - 10); p->rotate(-90);
            p->setPen(m_foreground); p->drawText(QRectF(0, -7, 120, 14), Qt::AlignLeft | Qt::AlignVCenter, p->fontMetrics().elidedText(label, Qt::ElideRight, 118));
            p->restore();
        }
    }
    p->restore();
    // Pointer readout.
    if (hovering() && m_hover.x() >= l.plot.left() && m_hover.x() <= l.plot.right() && m_hover.y() >= l.plot.top() && m_hover.y() <= l.waterfall.bottom()) {
        QColor cross = m_foreground; cross.setAlpha(140);
        p->setPen(QPen(cross, 1, Qt::DotLine));
        p->drawLine(QPointF(m_hover.x(), l.plot.top()), QPointF(m_hover.x(), l.waterfall.bottom()));
        const double hz = hzAt(fractionAt(m_hover.x(), l.plot));
        const auto *band = Bandplan::find(hz);
        QString text = QString("%1 MHz  ·  %2 dBFS").arg(hz / 1e6, 0, 'f', m_spanHz > 5e6 ? 2 : 4).arg(hoverDb(), 0, 'f', 1);
        if (band) text += QString("  ·  ") + QString::fromLatin1(band->name);
        const double w = p->fontMetrics().horizontalAdvance(text) + 14;
        const QRectF box(std::clamp(m_hover.x() + 10, l.plot.left(), std::max(l.plot.left(), l.plot.right() - w)), l.plot.bottom() - 22, w, 18);
        QColor panel = m_background; panel.setAlpha(225);
        p->fillRect(box, panel);
        p->setPen(m_foreground); p->drawText(box, Qt::AlignCenter, text);
    }
    p->setPen(m_foreground);
    const double seconds = std::min<double>(historyRows, l.waterfall.height()) / std::max(1.0, std::min<double>(m_speed, 1.0 / std::max(0.001, m_frameInterval)));
    p->drawText(QRectF(l.plot.left(), size.height() - 20, l.plot.width(), 18), Qt::AlignRight | Qt::AlignVCenter,
        QString("MHz  ·  newest at top  ·  about %1 s of history").arg(seconds, 0, 'f', 0));
    if (m_frozen) {
        QColor panel = m_background; panel.setAlpha(225);
        const QRectF box(l.waterfall.left(), l.waterfall.top(), std::min(l.waterfall.width(), 330.0), 22);
        p->fillRect(box, panel);
        p->drawText(box.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, "Stopped · retained spectrum and history");
    }
}

void SpectrumPlot::mousePressEvent(QMouseEvent *event) {
    forceActiveFocus(Qt::MouseFocusReason);
    m_press = event->position();
    m_drag = 1;
    const Layout l = layout(QSizeF(width(), height()));
    if (m_vfoHz > 0 && m_filterHigh > m_filterLow && m_spanHz > 0) {
        const double x0 = xOf(m_vfoHz + m_filterLow, l.plot), x1 = xOf(m_vfoHz + m_filterHigh, l.plot);
        if (x1 - x0 > 12 && (std::abs(m_press.x() - x0) < 5 || std::abs(m_press.x() - x1) < 5)) m_drag = 3;
    }
    event->accept();
}
void SpectrumPlot::mouseMoveEvent(QMouseEvent *event) {
    const Layout l = layout(QSizeF(width(), height()));
    const QPointF position = event->position();
    if (m_spanHz <= 0) return;
    if (m_drag == 1 && std::abs(position.x() - m_press.x()) > 4) m_drag = 2;
    if (m_drag == 2) {
        // Dragging moves the spectrum under the pointer: first the zoomed
        // view, then the receiver's centre frequency once the view hits an edge.
        double delta = -(position.x() - m_press.x()) / l.plot.width() * (m_viewHigh - m_viewLow);
        const double width = m_viewHigh - m_viewLow, low = std::clamp(m_viewLow + delta, 0.0, 1.0 - width);
        delta -= low - m_viewLow;
        if (low != m_viewLow) { m_viewLow = low; m_viewHigh = low + width; emit viewChanged(); }
        if (std::abs(delta) > 1e-9) emit panRequested(delta * m_spanHz);
        m_press = position;
        update();
    } else if (m_drag == 3) {
        const double offset = std::abs(hzAt(fractionAt(position.x(), l.plot)) - m_vfoHz);
        emit bandwidthRequested(m_filterLow < 0 && m_filterHigh > 0 ? 2 * offset : offset - std::min(std::abs(m_filterLow), std::abs(m_filterHigh)));
    }
    m_hover = position;
    emit hoverChanged();
}
void SpectrumPlot::mouseReleaseEvent(QMouseEvent *event) {
    if (m_drag == 1 && m_spanHz > 0) {
        const Layout l = layout(QSizeF(width(), height()));
        const double x = event->position().x();
        if (x >= l.plot.left() && x <= l.plot.right()) emit tuneRequested(hzAt(fractionAt(x, l.plot)) / 1e6);
    }
    m_drag = 0;
}
void SpectrumPlot::wheelEvent(QWheelEvent *event) {
    const int delta = event->angleDelta().y();
    if (!delta) return;
    if (event->modifiers() & Qt::ControlModifier) {
        const Layout l = layout(QSizeF(width(), height()));
        zoomAt(std::pow(1.0018, delta), std::clamp(fractionAt(event->position().x(), l.plot), 0.0, 1.0));
    } else emit stepRequested(delta > 0 ? 1 : -1);
    event->accept();
}
void SpectrumPlot::hoverMoveEvent(QHoverEvent *event) { m_hover = event->position(); emit hoverChanged(); update(); }
void SpectrumPlot::hoverLeaveEvent(QHoverEvent *) { m_hover = {-1, -1}; emit hoverChanged(); update(); }
void SpectrumPlot::keyPressEvent(QKeyEvent *event) {
    const int scale = event->modifiers() & Qt::ShiftModifier ? 10 : 1;
    switch (event->key()) {
    case Qt::Key_Left: emit stepRequested(-scale); break;
    case Qt::Key_Right: emit stepRequested(scale); break;
    case Qt::Key_Plus: case Qt::Key_Equal: zoomBy(1.5); break;
    case Qt::Key_Minus: zoomBy(1 / 1.5); break;
    case Qt::Key_Home: resetView(); break;
    default: QQuickPaintedItem::keyPressEvent(event); return;
    }
    event->accept();
}
