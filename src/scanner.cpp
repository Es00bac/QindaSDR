// SPDX-License-Identifier: LGPL-3.0-or-later
#include "scanner.h"
#include "bandplan.h"
#include "radio_dsp.h"
#include <QSettings>
#include <algorithm>
#include <cmath>
namespace {
constexpr int settleFrames = 9;        // spectra to let pass after a retune before judging
constexpr double usable = 0.44;        // fraction of the span either side of centre that is trusted
}
Scanner::Scanner(Receiver *receiver, QObject *parent) : QObject(parent), m_receiver(receiver) {
    connect(receiver, &Receiver::spectrumFrame, this, &Scanner::frame);
    // A restart briefly reports "not running"; only a receiver that stays down ends the task.
    connect(receiver, &Receiver::changed, this, [this] {
        if (active() && !m_receiver->running())
            QTimer::singleShot(700, this, [this] { if (active() && !m_receiver->running()) finish("Stopped · the receiver is not running"); });
    });
    m_listen.setInterval(100);
    connect(&m_listen, &QTimer::timeout, this, &Scanner::listen);
}
QString Scanner::task() const {
    switch (m_task) { case Seek: return "seek"; case Scan: return "scan"; case Survey: return "survey"; case Strongest: return "strongest"; default: return "idle"; }
}
QVariantList Scanner::activities() const {
    return {
        QVariantMap{{"id", "fm"}, {"title", "FM radio"}, {"note", "Music and talk, with station names"}, {"icon", "music"}},
        QVariantMap{{"id", "weather"}, {"title", "Weather radio"}, {"note", "NOAA forecasts and alert decoding"}, {"icon", "cloud"}},
        QVariantMap{{"id", "air"}, {"title", "Air traffic"}, {"note", "Scan pilots and towers, 118–137 MHz"}, {"icon", "send"}},
        QVariantMap{{"id", "ham"}, {"title", "Amateur 2 m"}, {"note", "Scan local repeaters and simplex"}, {"icon", "users"}},
        QVariantMap{{"id", "aprs"}, {"title", "APRS packets"}, {"note", "Decode position reports on 144.390"}, {"icon", "map-pin"}},
        QVariantMap{{"id", "frs"}, {"title", "FRS / GMRS"}, {"note", "Scan handheld two-way radios"}, {"icon", "message-square"}},
        QVariantMap{{"id", "marine"}, {"title", "Marine VHF"}, {"note", "Scan boat and harbour channels"}, {"icon", "anchor"}},
        QVariantMap{{"id", "rail"}, {"title", "Railroad"}, {"note", "Scan train crews and dispatch"}, {"icon", "route"}},
        QVariantMap{{"id", "am"}, {"title", "AM broadcast"}, {"note", "Strongest medium-wave station"}, {"icon", "audio-lines"}}};
}
void Scanner::begin(Task task, double lowHz, double highHz, int direction) {
    if (active()) stop();
    m_task = task; m_lowHz = lowHz; m_highHz = highHz; m_direction = direction >= 0 ? 1 : -1;
    m_hops = 0; m_wrapped = false; m_listening = false; m_quietMs = 0;
    m_homeCentre = m_receiver->frequency(); m_homeVfo = m_receiver->vfo();
    m_wait = m_receiver->running() && m_receiver->mode() == "spectrum" ? 3 : settleFrames;
    if (m_receiver->mode() != "spectrum" || !m_receiver->running()) m_receiver->tune(m_receiver->vfo());
    emit changed();
}
void Scanner::finish(const QString &status) {
    m_listen.stop();
    if (m_savedSquelch >= 0) { m_receiver->setSquelchMode(m_savedSquelch); m_savedSquelch = -1; }
    m_task = Idle; m_listening = false;
    m_status = status;
    emit changed();
}
void Scanner::stop() { if (active()) finish("Scanner stopped"); }
void Scanner::seek(int direction) {
    const double tuned = m_receiver->vfo() * 1e6;
    const auto *band = Bandplan::find(tuned);
    begin(Seek, band ? band->lowHz : tuned - 5e6, band ? band->highHz : tuned + 5e6, direction);
    m_cursorHz = m_startHz = tuned;
    if (m_receiver->demod() == "off" && band) m_receiver->applyBandDefaults();
    m_status = QString("Seeking %1…").arg(direction >= 0 ? "up" : "down");
    emit changed();
}
void Scanner::scan(double lowMhz, double highMhz) {
    if (!(highMhz > lowMhz) || lowMhz < Receiver::minMHz || highMhz > Receiver::maxMHz) { m_status = "Choose a scan range inside 0.5–1766 MHz"; emit changed(); return; }
    begin(Scan, lowMhz * 1e6, highMhz * 1e6, 1);
    // Scanning needs to know when a channel goes quiet, so squelch is automatic for its duration.
    m_savedSquelch = m_receiver->squelchMode();
    if (m_savedSquelch == 0) m_receiver->setSquelchMode(1);
    const double tuned = m_receiver->vfo() * 1e6;
    m_cursorHz = m_startHz = tuned >= m_lowHz && tuned <= m_highHz ? tuned : m_lowHz;
    if (tuned < m_lowHz || tuned > m_highHz) hop(std::min(m_lowHz + usable * m_receiver->sampleRate(), (m_lowHz + m_highHz) / 2), m_receiver->sampleRate());
    m_status = QString("Scanning %1–%2 MHz…").arg(lowMhz, 0, 'f', 3).arg(highMhz, 0, 'f', 3);
    emit changed();
}
void Scanner::survey(double lowMhz, double highMhz) {
    if (!(highMhz > lowMhz) || lowMhz < Receiver::minMHz || highMhz > Receiver::maxMHz || highMhz - lowMhz > 250) {
        m_status = "Choose a survey range of at most 250 MHz inside 0.5–1766 MHz"; emit changed(); return;
    }
    begin(Survey, lowMhz * 1e6, highMhz * 1e6, 1);
    m_results.clear();
    hop(std::min(m_lowHz + usable * m_receiver->sampleRate(), (m_lowHz + m_highHz) / 2), m_receiver->sampleRate());
    m_status = QString("Surveying %1–%2 MHz…").arg(lowMhz, 0, 'f', 3).arg(highMhz, 0, 'f', 3);
    emit changed();
}
void Scanner::strongest(const QVariantList &channelsMhz) {
    if (channelsMhz.isEmpty()) return;
    double low = 1e12, high = 0;
    for (const auto &c : channelsMhz) { low = std::min(low, c.toDouble() * 1e6); high = std::max(high, c.toDouble() * 1e6); }
    if (high - low > 2 * usable * m_receiver->sampleRate()) { m_status = "Those channels do not fit in one view"; emit changed(); return; }
    begin(Strongest, low, high, 1);
    m_channels = channelsMhz;
    hop((low + high) / 2, m_receiver->sampleRate());
    m_status = "Comparing channels…";
    emit changed();
}
void Scanner::hop(double centreHz, double) {
    ++m_hops;
    m_receiver->tune(std::clamp(centreHz / 1e6, Receiver::minMHz, Receiver::maxMHz));
    m_wait = settleFrames;
}
bool Scanner::findNext(const QVector<float> &bins, double centreHz, double rate) {
    const double expected = std::max(2000.0, m_receiver->bandwidth()), guard = std::max(m_receiver->step(), expected) * 0.6;
    double best = 0;
    for (const auto &s : Sdr::detectSignals(bins, centreHz, rate, 12, 64)) {
        if (s.centerHz < m_lowHz || s.centerHz > m_highHz || std::abs(s.centerHz - centreHz) > usable * rate) continue;
        if (s.bandwidthHz < expected * 0.2 || s.bandwidthHz > expected * 4) continue;
        const double f = Bandplan::snap(s.centerHz);
        if (m_direction > 0 ? f <= m_cursorHz + guard : f >= m_cursorHz - guard) continue;
        if (!best || (m_direction > 0 ? f < best : f > best)) best = f;
    }
    if (!best) return false;
    m_cursorHz = best;
    m_receiver->setVfo(best / 1e6);
    return true;
}
void Scanner::frame(const QVector<float> &bins, double centreHz, double rate) {
    if (!active() || m_listening || bins.isEmpty()) return;
    if (std::abs(centreHz - m_receiver->frequency() * 1e6) > 1) return;       // spectrum from before the retune
    if (--m_wait > 0) return;
    if (m_task == Strongest) {
        const int n = int(bins.size());
        const double half = std::max(2000.0, m_receiver->bandwidth()) / 2, floor = Sdr::noiseFloor(bins);
        double bestMhz = 0, bestDb = -300;
        for (const auto &c : m_channels) {
            const double hz = c.toDouble() * 1e6;
            const int b0 = std::clamp(int((hz - half - centreHz) / rate * n + n / 2.0), 0, n - 1), b1 = std::clamp(int((hz + half - centreHz) / rate * n + n / 2.0), b0, n - 1);
            double sum = 0;
            for (int b = b0; b <= b1; ++b) sum += std::pow(10.0, bins[b] / 10.0);
            const double db = 10 * std::log10(sum / (b1 - b0 + 1));
            if (db > bestDb) { bestDb = db; bestMhz = c.toDouble(); }
        }
        const bool heard = bestDb > floor + 6;
        m_receiver->setVfo(bestMhz);
        finish(heard ? QString("Strongest channel: %1 MHz").arg(bestMhz, 0, 'f', 3)
                     : QString("No channel stands clearly above the noise · tuned to the best candidate, %1 MHz").arg(bestMhz, 0, 'f', 3));
        return;
    }
    if (m_task == Survey) {
        for (const auto &s : Sdr::detectSignals(bins, centreHz, rate, 10, 64)) {
            if (s.centerHz < m_lowHz || s.centerHz > m_highHz || std::abs(s.centerHz - centreHz) > usable * rate) continue;
            const auto *band = Bandplan::find(s.centerHz);
            m_results.append(QVariantMap{{"mhz", s.centerHz / 1e6}, {"bandwidthKhz", s.bandwidthHz / 1e3}, {"peakDb", s.peakDb}, {"snrDb", s.snrDb},
                {"band", band ? QString::fromLatin1(band->name) : QString()}});
        }
        if (centreHz + usable * rate >= m_highHz || m_hops > 400) {
            std::sort(m_results.begin(), m_results.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value("mhz").toDouble() < b.toMap().value("mhz").toDouble(); });
            const QVariantList results = m_results;
            m_receiver->tune(m_homeCentre);
            m_receiver->setVfo(m_homeVfo);
            finish(QString("Survey found %1 signal%2").arg(results.size()).arg(results.size() == 1 ? "" : "s"));
            emit surveyFinished(results);
        } else { hop(centreHz + 2 * usable * rate * 0.9, rate); emit changed(); }
        return;
    }
    // Seek and scan share the hunt for the next signal in the travel direction.
    if (findNext(bins, centreHz, rate)) {
        if (m_task == Seek) { finish(QString("Stopped on %1 MHz").arg(m_cursorHz / 1e6, 0, 'f', 3)); return; }
        m_listening = true; m_quietMs = 0; m_listen.start();
        m_status = QString("Listening on %1 MHz").arg(m_cursorHz / 1e6, 0, 'f', 4);
        emit changed();
        return;
    }
    const bool atEnd = m_direction > 0 ? centreHz + usable * rate >= m_highHz : centreHz - usable * rate <= m_lowHz;
    if (atEnd) {
        if (m_wrapped && m_task == Seek) { m_receiver->setVfo(m_startHz / 1e6); finish("No other signal found in this band"); return; }
        m_wrapped = true;
        m_cursorHz = m_direction > 0 ? m_lowHz - 1e9 : m_highHz + 1e9;
        hop(m_direction > 0 ? std::min(m_lowHz + usable * rate, (m_lowHz + m_highHz) / 2) : std::max(m_highHz - usable * rate, (m_lowHz + m_highHz) / 2), rate);
    } else {
        m_cursorHz = centreHz + m_direction * usable * rate;       // everything in the next view is new
        hop(centreHz + m_direction * 2 * usable * rate * 0.9, rate);
    }
    if (m_task == Scan && m_wrapped && m_hops % 8 == 0) { m_status = "Scanning… nothing active yet"; emit changed(); }
}
void Scanner::listen() {
    if (m_task != Scan || !m_listening) { m_listen.stop(); return; }
    m_quietMs = m_receiver->squelchOpen() ? 0 : m_quietMs + m_listen.interval();
    if (m_quietMs < 2500) return;
    // The channel has been quiet long enough; carry on from here.
    m_listening = false; m_listen.stop(); m_wait = 2;
    m_status = "Scanning…";
    emit changed();
}
bool Scanner::activity(const QString &id) {
    auto listen = [this](const QString &mode, double bandwidth, int squelch, double step) {
        m_receiver->setDemod(mode); m_receiver->setBandwidth(bandwidth); m_receiver->setSquelchMode(squelch); m_receiver->setStep(step);
    };
    if (active()) stop();
    if (id == "fm") {
        const double last = QSettings().value("radio/lastFm", 101.1).toDouble();
        m_receiver->tune(last >= 87.9 && last <= 107.9 ? last : 101.1);
        listen("wfm", 200000, 0, 200000);
        m_receiver->setDecodeRds(true);
        m_status = "FM radio · use Seek to jump to the next station";
        emit changed();
    } else if (id == "weather") {
        m_receiver->tune(162.475);
        listen("nfm", 16000, 0, 25000);
        m_receiver->setDecodeSame(true);
        strongest({162.400, 162.425, 162.450, 162.475, 162.500, 162.525, 162.550});
    } else if (id == "air") { m_receiver->tune(127.5); listen("am", 8000, 1, 25000); scan(118.0, 137.0); }
    else if (id == "ham") { m_receiver->tune(146.0); listen("nfm", 16000, 1, 5000); scan(144.0, 148.0); }
    else if (id == "aprs") {
        m_receiver->tune(144.390);
        listen("nfm", 16000, 0, 5000);
        m_receiver->setDecodePackets(true);
        m_status = "Listening for APRS packets on 144.390 MHz";
        emit changed();
    } else if (id == "frs") { m_receiver->tune(462.6375); listen("nfm", 12500, 1, 12500); scan(462.5375, 462.7375); }
    else if (id == "marine") { m_receiver->tune(156.8); listen("nfm", 16000, 1, 25000); scan(156.0, 157.45); }
    else if (id == "rail") { m_receiver->tune(160.9); listen("nfm", 12500, 1, 7500); scan(160.2, 161.6); }
    else if (id == "am") {
        m_receiver->tune(1.115);
        listen("am", 10000, 0, 10000);
        QVariantList channels;
        for (int khz = 530; khz <= 1700; khz += 10) channels.append(khz / 1000.0);
        strongest(channels);
    } else return false;
    return true;
}
