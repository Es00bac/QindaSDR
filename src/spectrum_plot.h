// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QHash>
#include <QImage>
#include <QQuickPaintedItem>
#include <QVariantList>
#include <QVector>
// Spectrum trace over a scrolling waterfall for any source that emits
// spectrumFrame(QVector<float> dB, double centreHz, double spanHz). Every
// pixel is drawn from received frames; nothing is interpolated in time.
class SpectrumPlot : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString role READ role WRITE setRole NOTIFY sourceChanged)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY styleChanged)
    Q_PROPERTY(QColor foreground MEMBER m_foreground NOTIFY styleChanged)
    Q_PROPERTY(QColor background MEMBER m_background NOTIFY styleChanged)
    Q_PROPERTY(QColor gridColor MEMBER m_grid NOTIFY styleChanged)
    Q_PROPERTY(double vfoHz MEMBER m_vfoHz NOTIFY styleChanged)
    Q_PROPERTY(double filterLowHz MEMBER m_filterLow NOTIFY styleChanged)
    Q_PROPERTY(double filterHighHz MEMBER m_filterHigh NOTIFY styleChanged)
    Q_PROPERTY(QVariantList markers MEMBER m_markers NOTIFY styleChanged)
    Q_PROPERTY(QVariantList channels MEMBER m_channels NOTIFY styleChanged)
    Q_PROPERTY(bool showBands MEMBER m_showBands NOTIFY styleChanged)
    Q_PROPERTY(bool autoRange MEMBER m_autoRange NOTIFY styleChanged)
    Q_PROPERTY(double referenceDb MEMBER m_referenceDb NOTIFY styleChanged)
    Q_PROPERTY(double rangeDb MEMBER m_rangeDb NOTIFY styleChanged)
    Q_PROPERTY(double contrastDb MEMBER m_contrastDb NOTIFY styleChanged)
    Q_PROPERTY(bool peakHold READ peakHold WRITE setPeakHold NOTIFY styleChanged)
    Q_PROPERTY(double smoothing MEMBER m_smoothing NOTIFY styleChanged)
    Q_PROPERTY(int colorMap MEMBER m_palette NOTIFY styleChanged)
    Q_PROPERTY(int waterfallSpeed MEMBER m_speed NOTIFY styleChanged)
    Q_PROPERTY(double split MEMBER m_split NOTIFY styleChanged)
    Q_PROPERTY(QString caption MEMBER m_caption NOTIFY styleChanged)
    Q_PROPERTY(QString emptyText MEMBER m_emptyText NOTIFY styleChanged)
    Q_PROPERTY(bool frozen MEMBER m_frozen NOTIFY styleChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(bool hovering READ hovering NOTIFY hoverChanged)
    Q_PROPERTY(double hoverMhz READ hoverMhz NOTIFY hoverChanged)
    Q_PROPERTY(double hoverDb READ hoverDb NOTIFY hoverChanged)
    Q_PROPERTY(QStringList paletteNames READ paletteNames CONSTANT)
public:
    explicit SpectrumPlot(QQuickItem *parent = nullptr);
    ~SpectrumPlot() override;
    QObject *source() const { return m_source; }
    void setSource(QObject *source);
    QString role() const { return m_role; }
    void setRole(const QString &role);
    bool peakHold() const { return m_peakHold; }
    void setPeakHold(bool on);
    double zoom() const { return 1.0 / std::max(1e-6, m_viewHigh - m_viewLow); }
    bool hovering() const { return m_hover.x() >= 0; }
    double hoverMhz() const;
    double hoverDb() const;
    QStringList paletteNames() const { return {"Aurora", "Viridis", "Inferno", "Ice", "Greyscale"}; }
    void paint(QPainter *painter) override;
    // The plot exactly as displayed, for screenshots handed to the assistant.
    QImage renderImage(const QSize &size);
    static SpectrumPlot *find(const QString &role);
    bool hasData() const { return !m_bins.isEmpty(); }
    Q_INVOKABLE void resetView();
    Q_INVOKABLE void zoomBy(double factor);
    Q_INVOKABLE void clearPeaks();
    Q_INVOKABLE void clearHistory();
signals:
    void sourceChanged();
    void styleChanged();
    void viewChanged();
    void hoverChanged();
    void tuneRequested(double mhz);
    void panRequested(double deltaHz);
    void stepRequested(int steps);
    void bandwidthRequested(double hz);
public slots:
    void frame(const QVector<float> &bins, double centreHz, double spanHz);
    void reset();
protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
private:
    struct Layout { QRectF plot, axis, waterfall; };
    Layout layout(const QSizeF &size) const;
    void draw(QPainter *p, const QSizeF &size);
    void zoomAt(double factor, double fraction);
    double fractionAt(double x, const QRectF &rect) const;      // position in the full span, 0..1
    double hzAt(double fraction) const { return m_centreHz + (fraction - 0.5) * m_spanHz; }
    double xOf(double hz, const QRectF &rect) const;
    void pushRow();
    QVector<QRgb> colourTable(double lowDb, double highDb) const;
    QObject *m_source = nullptr;
    QString m_role, m_caption = "FFT POWER / dBFS", m_emptyText = "Waiting for samples from the receiver";
    QColor m_accent{"#4cc2ff"}, m_foreground{"#9aa4b2"}, m_background{"#0b0f14"}, m_grid{"#27303b"};
    QVector<float> m_bins, m_average, m_peaks, m_rowMax;
    QImage m_waterfall;                 // Indexed8, half-dB steps, circular in rows
    QVariantList m_markers, m_channels;
    QPointF m_hover{-1, -1}, m_press;
    double m_centreHz = 0, m_spanHz = 0, m_vfoHz = 0, m_filterLow = 0, m_filterHigh = 0;
    double m_viewLow = 0, m_viewHigh = 1, m_floor = -120, m_top = -20, m_bottom = -110;
    double m_referenceDb = -10, m_rangeDb = 90, m_contrastDb = 45, m_smoothing = 0.5, m_split = 0.36, m_rowDebt = 0, m_frameInterval = 0.04;
    qint64 m_lastFrameMs = 0;
    int m_palette = 0, m_speed = 25, m_row = 0, m_rowsFilled = 0, m_drag = 0;   // drag: 0 none, 1 pending click, 2 pan, 3 filter edge
    bool m_showBands = true, m_autoRange = true, m_peakHold = false, m_frozen = false, m_haveFloor = false;
};
