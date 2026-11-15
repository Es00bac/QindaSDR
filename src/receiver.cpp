// SPDX-License-Identifier: LGPL-3.0-or-later
#include "receiver.h"
#include "bandplan.h"
#include "radio_dsp.h"
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cmath>
namespace {
const QList<double> rates{250000, 1024000, 1400000, 1800000, 2048000, 2400000, 2800000, 3200000};
// Gain steps of the common R820T/R828D tuners, replaced by the device's own list once it opens.
const QList<double> defaultGains{0, 0.9, 1.4, 2.7, 3.7, 7.7, 8.7, 12.5, 14.4, 15.7, 16.6, 19.7, 20.7, 22.9, 25.4, 28.0, 29.7, 32.8, 33.8, 36.4, 37.2, 38.6, 40.2, 42.1, 43.4, 43.9, 44.5, 48.0, 49.6};
qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }
bool validFrequency(double mhz) { return std::isfinite(mhz) && mhz >= Receiver::minMHz && mhz <= Receiver::maxMHz; }
}

Receiver::Receiver(QObject *parent, AudioRing *audio) : QObject(parent) {
    QSettings settings;
    m_mode = settings.value("mode", "sky").toString() == "spectrum" ? "spectrum" : "sky";
    m_frequency = settings.value("frequency", 99.5).toDouble();
    m_gain = settings.value("gain", 49.6).toDouble();
    if (!validFrequency(m_frequency)) m_frequency = 99.5;
    if (!std::isfinite(m_gain) || m_gain < 0 || m_gain > 49.6) m_gain = 49.6;
    m_chosenGain = m_gain;
    m_autoGain = settings.value("radio/autoGain", false).toBool();
    m_gainAssist = settings.value("radio/gainAssist", true).toBool();
    m_sampleRate = settings.value("radio/sampleRate", 2048000).toDouble();
    if (!rates.contains(m_sampleRate)) m_sampleRate = 2048000;
    m_ppm = std::clamp(settings.value("radio/ppm", 0).toInt(), -200, 200);
    m_direct = std::clamp(settings.value("radio/directSampling", 0).toInt(), 0, 2);
    m_rtlAgc = settings.value("radio/rtlAgc", false).toBool();
    m_step = std::clamp(settings.value("radio/step", 100000).toDouble(), 1.0, 10e6);
    m_autoMode = settings.value("radio/autoMode", true).toBool();
    m_config.demod.mode = Sdr::modeFromName(settings.value("radio/demod", "off").toString());
    const auto limits = Sdr::bandwidthLimits(m_config.demod.mode);
    m_config.demod.bandwidthHz = std::clamp(settings.value("radio/bandwidth", Sdr::defaultBandwidth(m_config.demod.mode)).toDouble(), limits.first, limits.second);
    m_config.demod.deemphasisUs = settings.value("radio/deemphasis", 75).toInt() == 50 ? 50 : settings.value("radio/deemphasis", 75).toInt() == 0 ? 0 : 75;
    m_config.demod.stereo = settings.value("radio/stereo", true).toBool();
    m_config.demod.voiceFilter = settings.value("radio/voiceFilter", true).toBool();
    m_config.demod.cwPitchHz = std::clamp(settings.value("radio/cwPitch", 700).toDouble(), 300.0, 1200.0);
    m_config.squelchMode = std::clamp(settings.value("radio/squelchMode", 0).toInt(), 0, 2);
    m_config.squelchDb = std::clamp(settings.value("radio/squelchLevel", -50).toDouble(), -120.0, 0.0);
    m_config.squelchMarginDb = std::clamp(settings.value("radio/squelchMargin", 9).toDouble(), 3.0, 40.0);
    m_config.volume = std::clamp(settings.value("radio/volume", 0.6).toDouble(), 0.0, 1.5);
    m_config.fftSize = std::clamp(settings.value("radio/fftSize", 2048).toInt(), 256, 16384);
    m_config.window = std::clamp(settings.value("radio/window", 0).toInt(), 0, 2);
    m_config.frameRate = std::clamp(settings.value("radio/frameRate", 25).toInt(), 5, 60);
    m_config.decodeRds = settings.value("radio/decodeRds", true).toBool();
    m_config.decodePackets = settings.value("radio/decodePackets", true).toBool();
    m_config.decodeSame = settings.value("radio/decodeSame", true).toBool();
    for (const double g : defaultGains) m_gains.append(g);
    if (const auto *band = Bandplan::find(m_frequency * 1e6)) m_bandName = band->name;

    m_engine = new RadioEngine(audio);
    m_engine->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_engine, &QObject::deleteLater);
    connect(m_engine, &RadioEngine::spectrum, this, [this](const QVector<float> &bins, double centre, double rate) {
        m_lastBins = bins; m_lastCentreHz = centre; m_lastRate = rate;
        // Ignore the DC-removal notch and the outer 5 % when reporting a peak.
        const int n = int(bins.size()), edge = std::max(1, n / 20), notch = std::max(2, n / 400);
        int peak = edge;
        for (int i = edge; i < n - edge; ++i) if (std::abs(i - n / 2) > notch && bins[i] > bins[peak]) peak = i;
        m_peakPower = bins[peak];
        m_peakFrequency = (centre + (peak - n / 2) * rate / n) / 1e6;
        if (m_running && m_mode == "spectrum") {
            const QString live = QString("Live I/Q · %1 million samples / second").arg(rate / 1e6, 0, 'g', 4);
            if (m_status != live && (m_status.startsWith("Opening") || m_status.startsWith("Receiver ready") || m_status.startsWith("Waiting") || m_status.startsWith("Live"))) {
                m_status = live; emit changed();
            }
        }
        emit spectrumFrame(bins, centre, rate);
    });
    connect(m_engine, &RadioEngine::levels, this, [this](const QVariantMap &values) {
        m_levels = values;
        // Gain assist only ever lowers gain, and only while the converter is clipping.
        if (m_gainAssist && !m_autoGain && m_running && m_mode == "spectrum" && values.value("overload").toDouble() > 1.0) {
            if (++m_overloadTicks >= 4) {
                m_overloadTicks = -6;
                int index = 0;
                for (int i = 0; i < m_gains.size(); ++i) if (m_gains[i].toDouble() <= m_gain + 0.01) index = i;
                if (index > 0) {
                    m_gain = m_gains[std::max(0, index - 2)].toDouble();
                    command("gain", QByteArray::number(qRound(m_gain * 10)));
                    // A temporary reduction: the listener's own setting is kept and comes
                    // back when the radio is tuned somewhere else.
                    m_status = QString("Signal too strong for the converter · gain lowered to %1 dB for now").arg(m_gain, 0, 'f', 1);
                    emit changed();
                }
            }
        } else if (m_overloadTicks > 0) m_overloadTicks = 0;
        else if (m_overloadTicks < 0) ++m_overloadTicks;
        emit levelsChanged();
    });
    connect(m_engine, &RadioEngine::rds, this, [this](const QVariantMap &station) { m_rds = station; emit rdsChanged(); });
    connect(m_engine, &RadioEngine::decoded, this, [this](const QVariantMap &message) {
        m_decoded.prepend(message);
        while (m_decoded.size() > 200) m_decoded.removeLast();
        if (!m_storage.isEmpty()) {
            QDir().mkpath(m_storage);
            QFile log(m_storage + "/decoded-messages.jsonl");
            if (log.open(QIODevice::WriteOnly | QIODevice::Append)) {
                log.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
                log.write(QJsonDocument(QJsonObject::fromVariantMap(message)).toJson(QJsonDocument::Compact) + '\n');
            }
        }
        emit decodedChanged();
    });
    connect(m_engine, &RadioEngine::recording, this, [this](const QVariantMap &state) { m_recording = state; emit recordingChanged(); });
    m_thread.setObjectName("radio-dsp");
    m_thread.start();
    pushConfig();

    m_poll.setInterval(1000);
    m_watchdog.setInterval(1000);
    connect(&m_poll, &QTimer::timeout, this, &Receiver::readAircraft);
    connect(&m_watchdog, &QTimer::timeout, this, [this] {
        if (m_running && m_mode == "spectrum" && now() - m_lastSamples > 5000 && !m_status.startsWith("Waiting") && !m_status.startsWith("Receiver:")) {
            m_status = "Waiting for radio samples · check receiver details"; emit changed();
        }
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &Receiver::readHelper);
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        m_stderr.append(m_process.readAllStandardError());
        int newline;
        bool visible = false;
        while ((newline = m_stderr.indexOf('\n')) >= 0) {
            const QByteArray line = m_stderr.left(newline).trimmed();
            m_stderr.remove(0, newline + 1);
            if (line.startsWith("QRTL {")) {
                const auto event = QJsonDocument::fromJson(line.mid(5)).object();
                helperEvent(event);
                if (event.value("event") == "set") continue;       // routine acknowledgements stay out of the log
            }
            m_diagnostic.append(QString::fromUtf8(line) + '\n');
            visible = true;
        }
        if (m_stderr.size() > 65536) m_stderr.clear();
        if (visible) { m_diagnostic = m_diagnostic.right(6000); emit changed(); }
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (m_stopping || error == QProcess::Crashed) return;
        m_status = "Receiver error: " + m_process.errorString();
        m_running = false; m_poll.stop(); m_watchdog.stop(); emit changed();
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int code, QProcess::ExitStatus) {
        if (m_stopping) return;
        m_running = false; m_poll.stop(); m_watchdog.stop();
        // Keep the helper's own explanation ("another program may be using it") when it gave one.
        if (!m_status.startsWith("Receiver:")) m_status = QString("Receiver stopped (exit %1). See receiver details.").arg(code);
        else m_status += QString(" (exit %1)").arg(code);
        m_messageRate = 0; emit changed();
    });
}
Receiver::~Receiver() {
    stop();
    m_thread.quit();
    m_thread.wait(3000);
}
QVariantList Receiver::sampleRates() const {
    QVariantList list;
    for (const double r : rates) list.append(QVariantMap{{"value", r}, {"label", QString("%1 MS/s%2").arg(r / 1e6, 0, 'g', 4).arg(r > 2400000 ? " · may drop samples" : "")}});
    return list;
}
void Receiver::save() {
    QSettings s;
    s.setValue("mode", m_mode); s.setValue("frequency", m_frequency); s.setValue("gain", m_chosenGain);
    s.setValue("radio/autoGain", m_autoGain); s.setValue("radio/gainAssist", m_gainAssist); s.setValue("radio/sampleRate", m_sampleRate);
    s.setValue("radio/ppm", m_ppm); s.setValue("radio/directSampling", m_direct); s.setValue("radio/rtlAgc", m_rtlAgc);
    s.setValue("radio/step", m_step); s.setValue("radio/autoMode", m_autoMode);
    s.setValue("radio/demod", demod()); s.setValue("radio/bandwidth", m_config.demod.bandwidthHz);
    s.setValue("radio/deemphasis", m_config.demod.deemphasisUs); s.setValue("radio/stereo", m_config.demod.stereo);
    s.setValue("radio/voiceFilter", m_config.demod.voiceFilter); s.setValue("radio/cwPitch", m_config.demod.cwPitchHz);
    s.setValue("radio/squelchMode", m_config.squelchMode); s.setValue("radio/squelchLevel", m_config.squelchDb);
    s.setValue("radio/squelchMargin", m_config.squelchMarginDb); s.setValue("radio/volume", m_config.volume);
    s.setValue("radio/fftSize", m_config.fftSize); s.setValue("radio/window", m_config.window); s.setValue("radio/frameRate", m_config.frameRate);
    s.setValue("radio/decodeRds", m_config.decodeRds); s.setValue("radio/decodePackets", m_config.decodePackets); s.setValue("radio/decodeSame", m_config.decodeSame);
}
void Receiver::pushConfig() {
    EngineConfig config = m_config;
    config.demod.offsetHz = m_vfoOffset;
    QMetaObject::invokeMethod(m_engine, [engine = m_engine, config] { engine->setConfig(config); }, Qt::QueuedConnection);
}
void Receiver::command(const QByteArray &key, const QByteArray &value) {
    // A command sent while the helper is still starting is buffered by the pipe.
    if (m_mode != "spectrum" || m_process.state() == QProcess::NotRunning) return;
    m_process.write(key + ' ' + value + '\n');
}
void Receiver::helperEvent(const QJsonObject &event) {
    const QString kind = event.value("event").toString();
    if (kind == "ready") {
        m_tuner = event.value("tuner").toString();
        QVariantList gains;
        for (const auto &g : event.value("gains").toArray()) gains.append(g.toInt() / 10.0);
        if (!gains.isEmpty()) m_gains = gains;
        if (m_biasTee && event.value("biast").isNull()) { m_biasTee = false; m_diagnostic.append("This receiver has no switchable antenna power (bias tee).\n"); }
        if (m_offsetTuning && event.value("offset").isNull()) m_offsetTuning = false;
        m_status = "Receiver ready · " + m_tuner + " tuner";
        emit changed();
    } else if (kind == "set") {
        const QString key = event.value("key").toString();
        if (key == "gain" && event.value("value").isDouble()) {
            // The tuner reports the step it actually used; a deliberate choice follows it.
            const double actual = event.value("value").toInt() / 10.0;
            if (m_gain == m_chosenGain) m_chosenGain = actual;
            m_gain = actual; emit changed();
        }
        else if (key == "rate") { const double actual = event.value("value").toDouble(); if (actual > 0 && std::abs(actual - m_sampleRate) > 1) m_diagnostic.append(QString("Receiver set %1 samples/s\n").arg(actual, 0, 'f', 0)); }
    } else if (kind == "error") {
        const QString message = event.value("message").toString();
        if (message.contains("bias tee")) m_biasTee = false;
        if (message.contains("offset tuning")) m_offsetTuning = false;
        m_status = "Receiver: " + message;
        emit changed();
    }
}
void Receiver::readHelper() {
    const QByteArray bytes = m_process.readAllStandardOutput();
    if (m_mode != "spectrum") return;
    for (const auto &frame : m_parser.feed(bytes)) {
        const auto &h = frame.header;
        if (m_haveSequence && h.sequence != m_sequence + 1) m_lostBlocks += qint64(quint32(h.sequence - m_sequence - 1));
        m_haveSequence = true; m_sequence = h.sequence;
        m_lastSamples = now();
        emit iqChunk(frame.payload);
        if (m_engine->reserve(frame.payload.size(), h.sampleRate)) {
            QMetaObject::invokeMethod(m_engine, [engine = m_engine, payload = frame.payload, centre = quint64(h.centerHz), rate = quint32(h.sampleRate), settling = bool(h.flags & IqLayout::Settling)] {
                engine->process(payload, centre, rate, RadioEngine::Cu8, settling);
            }, Qt::QueuedConnection);
        } else ++m_lostBlocks;
        if (h.flags & IqLayout::DroppedBefore) ++m_lostBlocks;
    }
    if (m_parser.failed() && m_running) {
        stop();
        m_status = "Receiver: the sample stream is not in the expected format";
        emit changed();
    }
}
void Receiver::stop() {
    m_stopping = true; m_poll.stop(); m_watchdog.stop();
    if (m_process.state() != QProcess::NotRunning) {
        if (m_mode == "spectrum") { m_process.write("quit\n"); m_process.closeWriteChannel(); if (!m_process.waitForFinished(1200)) m_process.terminate(); }
        else m_process.terminate();
        if (m_process.state() != QProcess::NotRunning && !m_process.waitForFinished(1500)) { m_process.kill(); m_process.waitForFinished(1000); }
    }
    m_running = false; m_stopping = false; m_messageRate = 0; m_parser.reset(); m_stderr.clear();
    QMetaObject::invokeMethod(m_engine, &RadioEngine::resetStream, Qt::QueuedConnection);
    m_levels.clear();
    m_status = "Stopped · display frozen";
    emit levelsChanged(); emit changed();
}
void Receiver::sky(bool receive) { stop(); m_mode = "sky"; if (receive) start(); else emit changed(); }
void Receiver::tune(double mhz, bool receive) {
    if (!validFrequency(mhz)) { m_status = "Choose a frequency between 0.5 and 1766 MHz"; emit changed(); return; }
    m_vfoOffset = 0;
    const bool moved = std::abs(mhz - m_frequency) * 1e6 > m_sampleRate / 2;
    if (m_mode == "spectrum" && m_running && m_process.state() != QProcess::NotRunning) {
        // Live retune: the helper stays open, so there is no gap or restart.
        m_frequency = mhz;
        command("freq", QByteArray::number(qRound64(mhz * 1e6)));
        if (moved) restoreChosenGain();
        QSettings().setValue("frequency", m_frequency);
        pushConfig(); bandChanged();
        emit retuned(); emit changed();
        return;
    }
    stop(); m_mode = "spectrum"; m_frequency = mhz; m_gain = m_chosenGain; pushConfig(); bandChanged();
    if (receive) start(); else emit changed();
}
void Receiver::restoreChosenGain() {
    // Gain assist only lowered gain for the strong signals that were in view.
    if (m_autoGain || m_gain == m_chosenGain) return;
    m_gain = m_chosenGain; m_overloadTicks = 0;
    command("gain", QByteArray::number(qRound(m_gain * 10)));
}
void Receiver::setVfo(double mhz) {
    if (!validFrequency(mhz)) { m_status = "Choose a frequency between 0.5 and 1766 MHz"; emit changed(); return; }
    if (m_mode == "spectrum" && std::abs(mhz - m_frequency) * 1e6 <= m_sampleRate * 0.45) {
        m_vfoOffset = (mhz - m_frequency) * 1e6;
        pushConfig(); bandChanged(); emit changed();
    } else tune(mhz);
}
void Receiver::clickTune(double mhz) {
    double hz = mhz * 1e6;
    const auto *band = Bandplan::find(hz);
    if (band && band->stepHz >= 5000 && Sdr::modeFromName(band->mode) != Sdr::Mode::Off) hz = Bandplan::snap(hz);
    else hz = std::round(hz / 100) * 100;
    setVfo(hz / 1e6);
}
void Receiver::nudge(int steps) {
    double target = vfo() * 1e6 + steps * m_step;
    const auto *band = Bandplan::find(target);
    if (band && std::abs(band->stepHz - m_step) < 0.5) target = Bandplan::snap(target);
    else target = std::round(target / m_step) * m_step;
    setVfo(target / 1e6);
}
void Receiver::pan(double deltaHz) {
    const double centre = std::clamp(m_frequency + deltaHz / 1e6, minMHz, maxMHz), tuned = vfo();
    if (centre == m_frequency) return;
    if (std::abs(deltaHz) > m_sampleRate / 2) restoreChosenGain();
    m_frequency = centre;
    m_vfoOffset = std::clamp((tuned - centre) * 1e6, -m_sampleRate * 0.45, m_sampleRate * 0.45);
    if (m_mode == "spectrum" && m_running) { command("freq", QByteArray::number(qRound64(centre * 1e6))); emit retuned(); }
    QSettings().setValue("frequency", m_frequency);
    pushConfig(); bandChanged(); emit changed();
}
void Receiver::setGain(double gain) {
    if (!std::isfinite(gain) || gain < 0 || gain > 49.6) return;
    m_autoGain = false; m_gain = m_chosenGain = gain;
    if (m_mode == "spectrum" && m_running) command("gain", QByteArray::number(qRound(gain * 10)));
    save(); emit changed();
}
void Receiver::setAutoGain(bool on) {
    if (on == m_autoGain) return;
    m_autoGain = on;
    command("gain", on ? QByteArray("auto") : QByteArray::number(qRound(m_gain * 10)));
    save(); emit changed();
}
void Receiver::setGainAssist(bool on) { if (on == m_gainAssist) return; m_gainAssist = on; save(); emit changed(); }
void Receiver::setSampleRate(double hz) {
    if (!rates.contains(hz) || hz == m_sampleRate) return;
    m_sampleRate = hz;
    m_vfoOffset = std::clamp(m_vfoOffset, -hz * 0.45, hz * 0.45);
    if (m_mode == "spectrum" && m_running) { command("rate", QByteArray::number(qRound64(hz))); emit retuned(); }
    pushConfig(); save(); emit changed();
}
void Receiver::setPpm(int ppm) { ppm = std::clamp(ppm, -200, 200); if (ppm == m_ppm) return; m_ppm = ppm; command("ppm", QByteArray::number(ppm)); save(); emit changed(); }
void Receiver::setDirectSampling(int mode) { mode = std::clamp(mode, 0, 2); if (mode == m_direct) return; m_direct = mode; command("direct", QByteArray::number(mode)); save(); emit changed(); }
void Receiver::setRtlAgc(bool on) { if (on == m_rtlAgc) return; m_rtlAgc = on; command("agc", on ? "1" : "0"); save(); emit changed(); }
// Antenna power is never restored from settings: it is switched on only by a
// deliberate action in the running session and off again when the helper exits.
void Receiver::setBiasTee(bool on) { if (on == m_biasTee) return; m_biasTee = on; command("biast", on ? "1" : "0"); emit changed(); }
void Receiver::setOffsetTuning(bool on) { if (on == m_offsetTuning) return; m_offsetTuning = on; command("offset", on ? "1" : "0"); emit changed(); }

void Receiver::start() {
    if (m_running) return;
    QString program;
    if (m_mode == "sky") program = QStandardPaths::findExecutable("dump1090");
    else {
        program = qEnvironmentVariable("QINDASDR_RTL_HELPER");
        if (program.isEmpty()) program = QStandardPaths::findExecutable("qindasdr-rtl");
    }
    if (program.isEmpty()) { m_status = "Missing receiver program. Install qindasdr through Portage."; emit changed(); return; }
    save();
    m_diagnostic.clear(); m_stderr.clear(); m_peakPower = -120; m_peakFrequency = 0; m_parser.reset();
    m_haveSequence = false; m_lostBlocks = 0; m_overloadTicks = 0;
    QStringList args;
    if (m_mode == "sky") {
        if (!m_json.isValid()) { m_status = "Cannot create receiver data directory"; emit changed(); return; }
        QFile::remove(m_json.filePath("aircraft.json"));
        m_store = AircraftStore{}; m_seen.clear(); m_selected.clear(); m_lastJsonTime = 0; m_lastMessages = 0;
        // Aircraft reception always uses the tuner's highest gain step.
        args = {"--device-type", "rtlsdr", "--gain", "49.6", "--write-json", m_json.path(), "--write-json-every", "1", "--quiet", "--no-fix"};
    } else {
        args = {"--freq", QString::number(qRound64(m_frequency * 1e6)), "--rate", QString::number(qRound64(m_sampleRate)),
            "--gain", m_autoGain ? QString("auto") : QString::number(qRound(m_gain * 10)), "--ppm", QString::number(m_ppm),
            "--direct", QString::number(m_direct), "--agc", m_rtlAgc ? "1" : "0", "--biast", m_biasTee ? "1" : "0",
            "--offset-tuning", m_offsetTuning ? "1" : "0"};
    }
    m_status = m_mode == "sky" ? "Listening on 1090 MHz · waiting for aircraft" : "Opening receiver…";
    m_lastSamples = now();
    m_running = true; emit resetPlot(); emit changed();
    pushConfig();
    m_process.start(program, args);
    if (m_mode == "sky") m_poll.start(); else m_watchdog.start();
}
void Receiver::readAircraft() {
    QFile file(m_json.filePath("aircraft.json"));
    if (!file.open(QIODevice::ReadOnly)) return;
    const auto document = QJsonDocument::fromJson(file.read(2 * 1024 * 1024));
    if (!document.isObject()) return;
    const auto o = document.object();
    const double time = o.value("now").toDouble();
    if (QDateTime::currentSecsSinceEpoch() - time > 5) {
        m_status = "No fresh decoder data · last positions hidden";
        m_store = AircraftStore{}; m_messageRate = 0; emit changed(); return;
    }
    if (time <= m_lastJsonTime) return;
    m_store.ingest(o);
    if (m_lastJsonTime > 0) m_messageRate = std::max(0.0, double(m_store.messages - m_lastMessages) / (time - m_lastJsonTime));
    m_lastMessages = m_store.messages; m_lastJsonTime = time;
    for (const auto &a : m_store.aircraft()) m_seen.insert(a.hex);
    if (!m_store.aircraft().contains(m_selected)) {
        auto rows = m_store.rows();
        m_selected = rows.isEmpty() ? QString{} : rows.first().toMap().value("hex").toString();
    }
    m_status = m_store.aircraft().isEmpty() ? "Listening on 1090 MHz · waiting for aircraft" : "Live aircraft broadcasts · 1090 MHz";
    emit changed();
}
void Receiver::setSelected(const QString &hex) { m_selected = hex; emit changed(); }
QVariantMap Receiver::selectedAircraft() const {
    return m_store.aircraft().contains(m_selected) ? m_store.aircraft().value(m_selected).toMap() : QVariantMap{};
}

QVariantMap Receiver::band() const { return Bandplan::describe(vfo() * 1e6); }
QVariantMap Receiver::describeBand(double mhz) const { return Bandplan::describe(mhz * 1e6); }
void Receiver::bandChanged() {
    const auto *band = Bandplan::find(vfo() * 1e6);
    const QString name = band ? QString::fromLatin1(band->name) : QString();
    if (name == m_bandName) return;
    m_bandName = name;
    if (m_autoMode && band && m_config.demod.mode != Sdr::Mode::Off) applyBandDefaults();
}
void Receiver::applyBandDefaults() {
    const auto *band = Bandplan::find(vfo() * 1e6);
    if (!band) return;
    const Sdr::Mode mode = Sdr::modeFromName(band->mode);
    if (mode == Sdr::Mode::Off) return;         // nothing here is plain audio; keep the listener's choice
    m_config.demod.mode = mode;
    m_config.demod.bandwidthHz = band->bandwidthHz;
    m_step = band->stepHz;
    pushConfig(); save(); emit changed();
}
void Receiver::setDemod(const QString &name) {
    const Sdr::Mode mode = Sdr::modeFromName(name);
    if (mode == m_config.demod.mode) return;
    m_config.demod.mode = mode;
    const auto *band = Bandplan::find(vfo() * 1e6);
    m_config.demod.bandwidthHz = band && Sdr::modeFromName(band->mode) == mode ? band->bandwidthHz : Sdr::defaultBandwidth(mode);
    pushConfig(); save(); emit changed();
}
void Receiver::setBandwidth(double hz) {
    const auto limits = Sdr::bandwidthLimits(m_config.demod.mode);
    if (!std::isfinite(hz) || limits.second <= 0) return;
    hz = std::clamp(hz, limits.first, limits.second);
    if (hz == m_config.demod.bandwidthHz) return;
    m_config.demod.bandwidthHz = hz; pushConfig(); save(); emit changed();
}
void Receiver::setStep(double hz) { if (!std::isfinite(hz) || hz < 1 || hz > 10e6 || hz == m_step) return; m_step = hz; save(); emit changed(); }
void Receiver::setAutoMode(bool on) { if (on == m_autoMode) return; m_autoMode = on; save(); emit changed(); }
void Receiver::setSquelchMode(int mode) { mode = std::clamp(mode, 0, 2); if (mode == m_config.squelchMode) return; m_config.squelchMode = mode; pushConfig(); save(); emit changed(); }
void Receiver::setSquelchLevel(double db) { db = std::clamp(db, -120.0, 0.0); if (db == m_config.squelchDb) return; m_config.squelchDb = db; pushConfig(); save(); emit changed(); }
void Receiver::setSquelchMargin(double db) { db = std::clamp(db, 3.0, 40.0); if (db == m_config.squelchMarginDb) return; m_config.squelchMarginDb = db; pushConfig(); save(); emit changed(); }
void Receiver::setVolume(double volume) { volume = std::clamp(volume, 0.0, 1.5); if (volume == m_config.volume) return; m_config.volume = volume; pushConfig(); save(); emit changed(); }
void Receiver::setMuted(bool muted) { if (muted == m_config.muted) return; m_config.muted = muted; pushConfig(); emit changed(); }
void Receiver::setDeemphasis(int us) { us = us == 50 ? 50 : us == 0 ? 0 : 75; if (us == m_config.demod.deemphasisUs) return; m_config.demod.deemphasisUs = us; pushConfig(); save(); emit changed(); }
void Receiver::setStereo(bool on) { if (on == m_config.demod.stereo) return; m_config.demod.stereo = on; pushConfig(); save(); emit changed(); }
void Receiver::setVoiceFilter(bool on) { if (on == m_config.demod.voiceFilter) return; m_config.demod.voiceFilter = on; pushConfig(); save(); emit changed(); }
void Receiver::setCwPitch(double hz) { hz = std::clamp(hz, 300.0, 1200.0); if (hz == m_config.demod.cwPitchHz) return; m_config.demod.cwPitchHz = hz; pushConfig(); save(); emit changed(); }
void Receiver::setFftSize(int size) {
    int n = 256;
    while (n < size && n < 16384) n <<= 1;
    if (n == m_config.fftSize) return;
    m_config.fftSize = n; pushConfig(); save(); emit changed();
}
void Receiver::setWindow(int window) { window = std::clamp(window, 0, 2); if (window == m_config.window) return; m_config.window = window; pushConfig(); save(); emit changed(); }
void Receiver::setFrameRate(int fps) { fps = std::clamp(fps, 5, 60); if (fps == m_config.frameRate) return; m_config.frameRate = fps; pushConfig(); save(); emit changed(); }
void Receiver::setDecodeRds(bool on) { if (on == m_config.decodeRds) return; m_config.decodeRds = on; pushConfig(); save(); emit changed(); }
void Receiver::setDecodePackets(bool on) { if (on == m_config.decodePackets) return; m_config.decodePackets = on; pushConfig(); save(); emit changed(); }
void Receiver::setDecodeSame(bool on) { if (on == m_config.decodeSame) return; m_config.decodeSame = on; pushConfig(); save(); emit changed(); }

QVariantList Receiver::findSignals(double thresholdDb) const {
    QVariantList out;
    for (const auto &s : Sdr::detectSignals(m_lastBins, m_lastCentreHz, m_lastRate, std::clamp(thresholdDb, 3.0, 60.0))) {
        const auto *band = Bandplan::find(s.centerHz);
        out.append(QVariantMap{{"mhz", s.centerHz / 1e6}, {"bandwidthKhz", s.bandwidthHz / 1e3}, {"peakDb", s.peakDb}, {"snrDb", s.snrDb},
            {"band", band ? QString::fromLatin1(band->name) : QString()}});
    }
    return out;
}
void Receiver::startIqRecording(int seconds) {
    if (m_storage.isEmpty()) return;
    const qint64 limit = seconds > 0 ? qint64(seconds * m_sampleRate * 2) : 0;
    const QString hardware = "RTL-SDR, " + (m_tuner.isEmpty() ? QString("unidentified") : m_tuner) + " tuner, 8-bit";
    QMetaObject::invokeMethod(m_engine, [engine = m_engine, directory = recordingDirectory(), hardware, limit] { engine->startIqRecording(directory, hardware, limit); }, Qt::QueuedConnection);
}
void Receiver::stopIqRecording() { QMetaObject::invokeMethod(m_engine, &RadioEngine::stopIqRecording, Qt::QueuedConnection); }
void Receiver::startAudioRecording() {
    if (m_storage.isEmpty()) return;
    QMetaObject::invokeMethod(m_engine, [engine = m_engine, directory = recordingDirectory()] { engine->startAudioRecording(directory); }, Qt::QueuedConnection);
}
void Receiver::stopAudioRecording() { QMetaObject::invokeMethod(m_engine, &RadioEngine::stopAudioRecording, Qt::QueuedConnection); }
void Receiver::openRecordings() {
    if (m_storage.isEmpty()) return;
    QDir().mkpath(recordingDirectory());
    QDesktopServices::openUrl(QUrl::fromLocalFile(recordingDirectory()));
}
void Receiver::clearDecoded() { m_decoded.clear(); emit decodedChanged(); }
QVariantMap Receiver::snapshot() const {
    return {{"mode", m_mode}, {"running", m_running}, {"status", m_status}, {"center_mhz", m_frequency}, {"tuned_mhz", vfo()},
        {"sample_rate_hz", m_sampleRate}, {"tuner", m_tuner}, {"gain_db", m_gain}, {"auto_gain", m_autoGain}, {"ppm", m_ppm},
        {"demodulator", demod()}, {"bandwidth_hz", bandwidth()}, {"step_hz", m_step}, {"squelch_mode", QStringList{"off", "auto", "manual"}.value(m_config.squelchMode)},
        {"squelch_open", squelchOpen()}, {"signal_dbfs", signalDb()}, {"noise_dbfs", noiseDb()}, {"snr_db", snrDb()},
        {"noise_floor_dbfs_per_bin", floorDb()}, {"overload_percent", overload()}, {"stereo_pilot", stereoLocked()},
        {"strongest_bin_mhz", m_peakFrequency}, {"strongest_bin_dbfs", m_peakPower}, {"band", band().value("name")},
        {"rds", m_rds}, {"decoded_messages", m_decoded.size()}, {"lost_blocks", m_lostBlocks}, {"volume", m_config.volume}, {"muted", m_config.muted},
        {"fft_size", m_config.fftSize}, {"aircraft_tracked", m_store.rows().size()}};
}
