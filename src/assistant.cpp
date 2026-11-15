// SPDX-License-Identifier: LGPL-3.0-or-later
#include "assistant.h"
#include "bookmarks.h"
#include "esp_spectrum.h"
#include "packet_capture.h"
#include "receiver.h"
#include "scanner.h"
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <memory>
namespace {
struct Price { const char *model; double input, output, cacheRead; };
// US dollars per million tokens, used only for the on-screen estimate.
const Price prices[] = {{"claude-opus-5-5", 4, 20, 0.20}, {"claude-sonnet-5-5", 2, 10, 0.10}, {"claude-haiku-5-5", 0.10, 0.50, 0.01}, {"claude-fable-5-2", 8, 40, 0.20}};
const Price &priceFor(const QString &model) {
    for (const auto &p : prices) if (model.startsWith(QLatin1String(p.model))) return p;
    return prices[0];
}
QJsonArray text(const QString &value) { return {QJsonObject{{"type", "text"}, {"text", value}}}; }
QJsonArray json(const QJsonValue &value) {
    return text(QString::fromUtf8(value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact) : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact)));
}
QJsonObject tool(const char *name, const char *description, const QJsonObject &properties = {}, const QStringList &required = {}) {
    return {{"name", name}, {"description", description},
        {"input_schema", QJsonObject{{"type", "object"}, {"properties", properties}, {"required", QJsonArray::fromStringList(required)}}}};
}
QJsonObject number(const char *description) { return {{"type", "number"}, {"description", description}}; }
QJsonObject boolean(const char *description) { return {{"type", "boolean"}, {"description", description}}; }
QJsonObject string(const char *description) { return {{"type", "string"}, {"description", description}}; }
QJsonObject choice(const QStringList &values, const char *description) { return {{"type", "string"}, {"enum", QJsonArray::fromStringList(values)}, {"description", description}}; }
const QStringList modes{"off", "wfm", "nfm", "am", "usb", "lsb", "cw"};
}

Assistant::Assistant(Receiver *radio, Scanner *scanner, Bookmarks *bookmarks, EspSpectrum *esp, PacketCapture *capture, const QString &configDirectory, QObject *parent)
    : QObject(parent), m_radio(radio), m_scanner(scanner), m_bookmarks(bookmarks), m_esp(esp), m_capture(capture), m_configDirectory(configDirectory) {
    if (!configDirectory.isEmpty()) {
        QSettings settings;
        const QString model = settings.value("assistant/model", m_model).toString();
        for (const auto &entry : models()) if (entry.toMap().value("value") == model) m_model = model;
        const QString effort = settings.value("assistant/effort", m_effort).toString();
        if (QStringList{"low", "medium", "high"}.contains(effort)) m_effort = effort;
        m_sendPictures = settings.value("assistant/sendPictures", true).toBool();
        m_totalCost = settings.value("assistant/totalCost", 0).toDouble();
    }
    loadKey();
}
QVariantList Assistant::models() const {
    return {QVariantMap{{"label", "Claude Opus 5.5 · recommended"}, {"value", "claude-opus-5-5"}},
        QVariantMap{{"label", "Claude Sonnet 5.5 · faster, lower cost"}, {"value", "claude-sonnet-5-5"}},
        QVariantMap{{"label", "Claude Haiku 5.5 · fastest, lowest cost"}, {"value", "claude-haiku-5-5"}},
        QVariantMap{{"label", "Claude Fable 5.2 · most capable, highest cost"}, {"value", "claude-fable-5-2"}}};
}
void Assistant::loadKey() {
    m_key.clear(); m_keySource.clear();
    if (m_configDirectory.isEmpty()) return;
    const QByteArray environment = qgetenv("ANTHROPIC_API_KEY").trimmed();
    if (!environment.isEmpty()) { m_key = environment; m_keySource = "ANTHROPIC_API_KEY environment variable"; return; }
    QFile file(m_configDirectory + "/anthropic-api-key");
    if (file.open(QIODevice::ReadOnly)) {
        m_key = file.read(512).trimmed();
        if (!m_key.isEmpty()) m_keySource = "saved on this computer";
    }
}
bool Assistant::saveKey(const QString &key) {
    const QByteArray value = key.trimmed().toLatin1();
    if (m_configDirectory.isEmpty() || !value.startsWith("sk-ant-") || value.size() < 24 || value.size() > 400 || value.contains(' ')) {
        m_status = "That does not look like an Anthropic API key (it starts with sk-ant-)"; emit changed(); return false;
    }
    QDir().mkpath(m_configDirectory);
    QSaveFile file(m_configDirectory + "/anthropic-api-key");
    if (!file.open(QIODevice::WriteOnly)) { m_status = "Could not save the key file"; emit changed(); return false; }
    // Owner-only: the key is a credential and is never written anywhere else.
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    if (file.write(value + '\n') < 0 || !file.commit()) { m_status = "Could not save the key file"; emit changed(); return false; }
    loadKey();
    m_status = "Key saved. Ask a question or tell the radio what to do";
    emit changed();
    return true;
}
void Assistant::forgetKey() {
    if (!m_configDirectory.isEmpty()) QFile::remove(m_configDirectory + "/anthropic-api-key");
    loadKey();
    m_status = configured() ? "The saved key was removed; the environment variable is still set" : "Key removed";
    emit changed();
}
void Assistant::setModel(const QString &model) {
    if (model == m_model) return;
    for (const auto &entry : models()) if (entry.toMap().value("value") == model) {
        m_model = model;
        if (!m_configDirectory.isEmpty()) QSettings().setValue("assistant/model", model);
        // Reasoning blocks are tied to the model that wrote them, so a model change starts a fresh conversation.
        clear();
        emit changed();
    }
}
void Assistant::setEffort(const QString &effort) {
    if (effort == m_effort || !QStringList{"low", "medium", "high"}.contains(effort)) return;
    m_effort = effort;
    if (!m_configDirectory.isEmpty()) QSettings().setValue("assistant/effort", effort);
    emit changed();
}
void Assistant::setSendPictures(bool on) {
    if (on == m_sendPictures) return;
    m_sendPictures = on;
    if (!m_configDirectory.isEmpty()) QSettings().setValue("assistant/sendPictures", on);
    emit changed();
}
void Assistant::note(const QString &role, const QString &value) {
    m_messages.append(QVariantMap{{"role", role}, {"text", value}});
    emit messagesChanged();
}
void Assistant::later(int ms, std::function<void()> action) {
    QTimer::singleShot(ms, this, [this, generation = m_generation, action = std::move(action)] { if (generation == m_generation) action(); });
}
void Assistant::finish(const QString &status) {
    m_busy = false; m_status = status;
    emit changed();
}
void Assistant::clear() {
    cancel();
    m_history = QJsonArray{}; m_messages.clear();
    m_status = "Ask a question or tell the radio what to do";
    emit messagesChanged(); emit changed();
}
void Assistant::cancel() {
    ++m_generation;
    if (m_reply) { m_reply->disconnect(this); m_reply->abort(); m_reply->deleteLater(); m_reply = nullptr; }
    if (!m_busy) return;
    // A half-finished turn cannot be continued, so drop back to the last complete exchange.
    while (!m_history.isEmpty() && !(m_history.last().toObject().value("role") == "assistant" && m_history.last().toObject().value("content").toArray().last().toObject().value("type") != "tool_use"))
        m_history.removeLast();
    note("notice", "Stopped.");
    finish("Stopped");
}
void Assistant::ask(const QString &question) {
    const QString value = question.trimmed();
    if (value.isEmpty() || m_busy) return;
    if (!configured()) { note("notice", "Add your Anthropic API key first. It stays on this computer and is sent only to api.anthropic.com."); return; }
    note("user", value);
    m_history.append(QJsonObject{{"role", "user"}, {"content", text(value.left(4000))}});
    m_turns = 0; m_retries = 0; m_busy = true; m_status = "Thinking…";
    emit changed();
    send();
}
void Assistant::identify() {
    ask("What is the signal I am tuned to right now? Look at the spectrum and the measurements, say what it most likely is and how sure you are, "
        "and set the radio up so I can hear or decode it if that is possible.");
}

QString Assistant::systemPrompt() {
    return QStringLiteral(
        "You operate QindaSDR, a receive-only software-defined radio application, for the person sitting at this computer. "
        "They may be new to radio, so answer in plain language, explain any term of art in a few words, and keep replies short: "
        "say what you did, what the radio is receiving now, and what they can do next.\n\n"
        "Hardware you control through tools:\n"
        "- An RTL-SDR USB receiver: 0.5 to 1766 MHz, about 2 MHz visible at once, 8-bit samples. It can demodulate broadcast FM (wfm), "
        "narrow FM (nfm), AM, upper and lower sideband and CW, decode FM station data (RDS), amateur packet (AX.25/APRS at 1200 baud), "
        "NOAA weather alert headers (SAME), aircraft ADS-B on 1090 MHz, and many 315/433/915 MHz device packets.\n"
        "- Optionally an ESP32-S3 board running ESP-SDR firmware: 1850 to 2750 MHz, either a wide on-chip spectrum (16, 40 or 80 MHz span) "
        "or a narrow gap-free I/Q stream up to 250 kHz wide.\n"
        "The person is in the United States; use United States band allocations. You do not know their exact location.\n\n"
        "How to work:\n"
        "- Act through the tools instead of describing steps for the person to do. For common wishes prefer start_activity, which sets everything up at once.\n"
        "- After changing something, check the result with a tool before describing it. Report only what tool results show. "
        "Never state that a station, aircraft, packet or message was received unless a tool returned it, and never invent a frequency for a local station; find it with seek_signal, find_signals or survey_band.\n"
        "- Levels are dBFS relative to the converter's full scale, not calibrated power. Do not convert them to dBm or to distance.\n"
        "- Identifying a signal from its shape, width, band and decoder output is an inference. Say how confident you are and what would confirm it. "
        "If a signal is digital or encrypted, say so plainly; do not suggest ways to decode private communications.\n"
        "- The application cannot transmit. Antenna power, GPIO pins and firmware flashing are not available to you; if they are needed, tell the person where the control is.\n"
        "- If overload_percent is above 1, the converter is clipping: lower gain_db before judging any signal.\n"
        "- Replies are shown as plain text. Do not use Markdown tables, headings or code fences.");
}
QJsonArray Assistant::toolDefinitions() {
    const QJsonObject mode = choice(modes, "Demodulator: off (spectrum only), wfm (broadcast FM), nfm (narrow FM), am, usb, lsb, cw");
    return {
        tool("get_radio_state", "Current state of the RTL-SDR receiver and scanner: tuned frequency, mode, filter width, gain, measured signal and noise levels, squelch, overload, band name, station data, and the ESP32 summary. Call this before describing what the radio is doing."),
        tool("tune_radio", "Tune the RTL-SDR to a frequency and optionally set the listening mode. Starts the receiver if needed and switches the screen to the radio view. Returns the measured state about a second later.",
            {{"frequency_mhz", number("Frequency in MHz, 0.5 to 1766")}, {"mode", mode}, {"bandwidth_hz", number("Channel filter width in Hz; omit for the mode's usual width")},
             {"squelch", choice({"off", "auto"}, "auto mutes noise when no signal is present; off always plays")}}, {"frequency_mhz"}),
        tool("set_listening", "Change how the tuned channel is demodulated and heard without retuning. Only the given fields change.",
            {{"mode", mode}, {"bandwidth_hz", number("Channel filter width in Hz")}, {"squelch", choice({"off", "auto", "manual"}, "Squelch behaviour")},
             {"squelch_db", number("For auto: dB above the noise floor (3-40). For manual: threshold in dBFS (-110 to 0)")}, {"volume", number("0 to 1.5")},
             {"muted", boolean("Silence the speakers")}, {"stereo", boolean("Decode FM stereo when a pilot is present")}, {"voice_filter", boolean("Limit audio to the speech band (turn off for data or music)")},
             {"step_hz", number("Tuning step in Hz")}}),
        tool("set_tuner", "Change RTL-SDR hardware and analysis settings. Only the given fields change. Lower gain_db when overload_percent is above 1.",
            {{"gain_db", number("Manual tuner gain in dB, 0 to 49.6; the nearest step the tuner offers is used")}, {"auto_gain", boolean("Let the tuner chip choose its own gain")},
             {"sample_rate_hz", choice({"250000", "1024000", "1400000", "1800000", "2048000", "2400000", "2800000", "3200000"}, "Samples per second, which is also the visible span in Hz")},
             {"ppm", number("Crystal error correction, -200 to 200")}, {"direct_sampling", number("0 off, 1 I input, 2 Q input (HF on receivers without an upconverter)")},
             {"fft_size", number("Spectrum bins: 512 to 16384, power of two")}}),
        tool("find_signals", "List signals standing above the noise in the spectrum the RTL-SDR currently shows (about 2 MHz). Returns centre frequency, width and strength for each. It locates energy; it does not identify it.",
            {{"threshold_db", number("How far above the noise floor a signal must be, default 10")}}),
        tool("survey_band", "Sweep a frequency range (up to 250 MHz) with the RTL-SDR and list every signal found, then return to the previous tuning. Takes roughly a third of a second per 1.8 MHz. Audio hops while it runs.",
            {{"low_mhz", number("Start of the range in MHz")}, {"high_mhz", number("End of the range in MHz")}}, {"low_mhz", "high_mhz"}),
        tool("seek_signal", "Move to the next signal above or below the tuned frequency within the current band, like a car radio's seek button. Returns where it stopped.",
            {{"direction", choice({"up", "down"}, "Seek direction")}}, {"direction"}),
        tool("start_activity", "One-step listening setups. fm: broadcast FM with station names. weather: strongest NOAA weather radio channel with alert decoding. air: scan aircraft voice 118-137 MHz. ham: scan the 2 m amateur band. aprs: decode APRS packets on 144.390. frs: scan FRS/GMRS handhelds. marine: scan marine VHF. rail: scan railroad channels. am: strongest medium-wave AM station (needs HF coverage).",
            {{"id", choice({"fm", "weather", "air", "ham", "aprs", "frs", "marine", "rail", "am"}, "Which setup to start")}}, {"id"}),
        tool("stop_scanning", "Stop any seek, scan or survey in progress and stay on the current frequency."),
        tool("look_at_spectrum", "Get a picture of a spectrum and waterfall display exactly as shown on screen, with a numeric summary. Frequency runs left to right, the waterfall's newest row is at the top. Use it to judge a signal's shape, width and behaviour over time.",
            {{"source", choice({"rtl", "esp32"}, "Which receiver's display, default rtl")}}),
        tool("get_decoded_data", "Everything the decoders have produced: FM station data, decoded packets and weather alert headers, tracked aircraft, and recognised device packets from the capture tab."),
        tool("bookmarks", "List saved frequencies, or save one. Removing bookmarks is left to the person.",
            {{"action", choice({"list", "add"}, "What to do")}, {"name", string("Name for a new bookmark")}, {"frequency_mhz", number("Frequency to save; defaults to the tuned frequency")}}, {"action"}),
        tool("record", "Record what is being received to a file on this computer. audio: the demodulated sound as WAV. iq: the whole visible span as raw I/Q with SigMF metadata (about 4 MB per second). Stops by itself after the given time.",
            {{"kind", choice({"audio", "iq"}, "What to record")}, {"seconds", number("Length, 1 to 300")}}, {"kind", "seconds"}),
        tool("show_view", "Switch the application's main view. aircraft starts ADS-B reception on 1090 MHz, which takes the RTL-SDR away from the radio view.",
            {{"view", choice({"aircraft", "radio", "drone_ids", "device_capture", "esp32"}, "View to show")}}, {"view"}),
        tool("device_capture", "Start or stop capturing short digital bursts from nearby devices (sensors, remotes, tyre pressure monitors) with the RTL-SDR. Recognised packets appear in get_decoded_data. Common centres: 315, 345, 433.92 and 915 MHz.",
            {{"action", choice({"start", "stop"}, "What to do")}, {"frequency_mhz", number("Centre frequency in MHz for start, default 433.92")}}, {"action"}),
        tool("esp32_control", "Control the ESP32-S3 receiver (1850-2750 MHz). Only the given fields change. Fails if no board with ESP-SDR firmware is connected; the person connects it on the ESP32 tab.",
            {{"action", choice({"start", "stop"}, "Start or stop reception")}, {"view", choice({"spectrum", "stream"}, "spectrum: wide on-chip FFT. stream: narrow gap-free I/Q")},
             {"frequency_mhz", number("Centre frequency in MHz, 1 kHz resolution")}, {"span_mhz", choice({"16", "40", "80"}, "Wide spectrum span; 80 shows the whole 2.4 GHz band")},
             {"fft_bins", number("256, 512, 1024 or 2048")}, {"gain", string("'auto' for the chip's gain control, or a gain table index such as '40' (higher is more gain, not dB)")},
             {"analog_bandwidth_mhz", number("Analog filter width, or 0 for the widest")}, {"save_snapshot", boolean("Save one verified raw I/Q burst to disk")}})};
}

void Assistant::send() {
    if (++m_turns > 20) { note("notice", "Stopped after 20 steps without finishing. Try a more specific request."); finish("Stopped"); return; }
    QJsonObject body{{"model", m_model}, {"max_tokens", 16000}, {"output_config", QJsonObject{{"effort", m_effort}}},
        {"cache_control", QJsonObject{{"type", "ephemeral"}}}, {"system", text(systemPrompt())}, {"tools", toolDefinitions()}, {"messages", m_history}};
    QNetworkRequest request(m_endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("x-api-key", m_key);
    request.setRawHeader("anthropic-version", "2026-10-21");
    // A request the main model declines is re-run on a fallback model inside the same call.
    // Claude Haiku 5.5 has no server-side fallback, so the parameter is left out there.
    if (!m_model.startsWith("claude-haiku")) {
        body.insert("fallbacks", "default");
        request.setRawHeader("anthropic-beta", "server-side-fallback-2026-07-01");
    }
    request.setTransferTimeout(240000);
    QNetworkReply *reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation = m_generation] {
        reply->deleteLater();
        if (generation == m_generation) received(reply);
    });
}
void Assistant::account(const QJsonObject &usage, const QString &servedBy) {
    const Price &price = priceFor(servedBy.isEmpty() ? m_model : servedBy);
    const double input = usage.value("input_tokens").toDouble(), output = usage.value("output_tokens").toDouble();
    const double cacheRead = usage.value("cache_read_input_tokens").toDouble(), cacheWrite = usage.value("cache_creation_input_tokens").toDouble();
    const double cost = (input * price.input + cacheWrite * price.input * 1.25 + cacheRead * price.cacheRead + output * price.output) / 1e6;
    m_sessionCost += cost; m_totalCost += cost;
    m_sessionTokens += qint64(input + output + cacheRead + cacheWrite);
    if (!m_configDirectory.isEmpty()) QSettings().setValue("assistant/totalCost", m_totalCost);
}
void Assistant::received(QNetworkReply *reply) {
    m_reply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray payload = reply->readAll();
    const QJsonObject response = QJsonDocument::fromJson(payload).object();
    if (status != 200) {
        const QString detail = response.value("error").toObject().value("message").toString();
        // Overload and server errors are worth another try; everything else needs the person.
        if ((status == 429 || status == 529 || status >= 500 || status == 0) && m_retries < 2) {
            const int wait = std::clamp(reply->rawHeader("retry-after").toInt(), 2, 20) * 1000 * (m_retries + 1);
            ++m_retries; --m_turns;
            m_status = status == 0 ? "No connection yet, trying again…" : "The service is busy, trying again…";
            emit changed();
            later(wait, [this] { send(); });
            return;
        }
        QString message;
        if (status == 401) message = "The API key was not accepted. Check it under the assistant's settings.";
        else if (status == 403) message = "This API key is not allowed to use the selected model.";
        else if (status == 404) message = "The selected model is not available to this API key. Pick another model in the assistant's settings.";
        else if (status == 429) message = "The account's rate or spending limit was reached. Try again in a moment.";
        else if (status == 0) message = "Could not reach api.anthropic.com (" + reply->errorString() + ").";
        else message = QString("The request failed (HTTP %1)").arg(status) + (detail.isEmpty() ? QString(".") : ": " + detail);
        // The unanswered question is removed so the conversation can continue cleanly.
        while (!m_history.isEmpty() && m_history.last().toObject().value("role") == "user") m_history.removeLast();
        if (!m_history.isEmpty() && m_history.last().toObject().value("content").toArray().last().toObject().value("type") == "tool_use") m_history = QJsonArray{};
        note("notice", message);
        finish("The last request failed");
        return;
    }
    m_retries = 0;
    account(response.value("usage").toObject(), response.value("model").toString());
    const QJsonArray content = response.value("content").toArray();
    const QString stop = response.value("stop_reason").toString();
    // The reply goes back unchanged on the next request, reasoning blocks included.
    if (!content.isEmpty()) m_history.append(QJsonObject{{"role", "assistant"}, {"content", content}});
    QString spoken;
    for (const auto &block : content) if (block.toObject().value("type") == "text") spoken += block.toObject().value("text").toString();
    if (!spoken.trimmed().isEmpty()) note("assistant", spoken.trimmed());
    if (stop == "refusal") {
        const QString why = response.value("stop_details").toObject().value("explanation").toString();
        note("notice", "The model declined this request" + (why.isEmpty() ? QString(".") : ": " + why));
        if (!content.isEmpty()) m_history.removeLast();
        while (!m_history.isEmpty() && m_history.last().toObject().value("role") == "user") m_history.removeLast();
        finish("Declined");
    } else if (stop == "max_tokens") {
        note("notice", "The reply was cut off at the length limit.");
        // A cut-off tool call has no result to pair with, so that turn is not kept.
        if (!content.isEmpty() && content.last().toObject().value("type") == "tool_use") m_history.removeLast();
        finish("Reply cut off");
    } else if (stop == "tool_use") {
        m_status = "Working the radio…";
        emit changed();
        runTools(content);
    } else if (stop == "pause_turn") send();
    else finish(QString("Done  ·  about $%1 this session").arg(m_sessionCost, 0, 'f', 3));
}
void Assistant::runTools(const QJsonArray &content) {
    QList<QJsonObject> calls;
    for (const auto &block : content) if (block.toObject().value("type") == "tool_use") calls.append(block.toObject());
    if (calls.isEmpty()) { finish("Done"); return; }
    auto results = std::make_shared<QVector<QJsonObject>>(calls.size());
    auto pending = std::make_shared<int>(int(calls.size()));
    for (int i = 0; i < calls.size(); ++i) {
        const QString id = calls[i].value("id").toString();
        runTool(calls[i].value("name").toString(), calls[i].value("input").toObject(), [this, results, pending, i, id, generation = m_generation](const QJsonArray &output, bool isError) {
            if (generation != m_generation || !(*results)[i].isEmpty()) return;
            QJsonObject result{{"type", "tool_result"}, {"tool_use_id", id}, {"content", output}};
            if (isError) result.insert("is_error", true);
            (*results)[i] = result;
            if (--*pending > 0) return;
            // Every result of this turn returns together in one user message.
            QJsonArray all;
            for (const auto &r : *results) all.append(r);
            m_history.append(QJsonObject{{"role", "user"}, {"content", all}});
            m_status = "Thinking…";
            emit changed();
            send();
        });
    }
}
QJsonObject Assistant::radioState() const {
    QJsonObject state = m_radio ? QJsonObject::fromVariantMap(m_radio->snapshot()) : QJsonObject{};
    if (m_scanner) state.insert("scanner", QJsonObject{{"task", m_scanner->task()}, {"status", m_scanner->status()}});
    if (m_capture) state.insert("device_capture", QJsonObject{{"active", m_capture->active()}, {"status", m_capture->status()}});
    if (m_esp) state.insert("esp32", m_esp->available() ? QJsonValue(QJsonObject{{"connected", true}, {"running", m_esp->running()}, {"view", m_esp->view()}, {"center_mhz", m_esp->frequency()}})
                                                       : QJsonValue("no ESP-SDR board connected"));
    return state;
}
void Assistant::runTool(const QString &name, const QJsonObject &in, Done done) {
    auto fail = [&](const QString &why) { done(text(why), true); };
    auto reportState = [this, done](int afterMs) { later(afterMs, [this, done] { done(json(radioState()), false); }); };
    if (!m_radio || !m_scanner) { fail("The receiver is not available."); return; }
    if (name == "get_radio_state") { done(json(radioState()), false); return; }
    if (name == "tune_radio") {
        const double mhz = in.value("frequency_mhz").toDouble(-1);
        if (!(mhz >= Receiver::minMHz && mhz <= Receiver::maxMHz)) { fail("frequency_mhz must be between 0.5 and 1766."); return; }
        if (in.contains("mode") && !modes.contains(in.value("mode").toString())) { fail("Unknown mode."); return; }
        if (m_capture && m_capture->active()) m_capture->stop();
        if (m_scanner->active()) m_scanner->stop();
        emit viewRequested("radio");
        if (m_radio->running() && m_radio->mode() == "spectrum") m_radio->setVfo(mhz); else m_radio->tune(mhz);
        if (in.contains("mode")) m_radio->setDemod(in.value("mode").toString());
        if (in.contains("bandwidth_hz")) m_radio->setBandwidth(in.value("bandwidth_hz").toDouble());
        if (in.contains("squelch")) m_radio->setSquelchMode(in.value("squelch").toString() == "auto" ? 1 : 0);
        note("tool", QString("Tuned to %1 MHz%2").arg(mhz, 0, 'f', 4).arg(in.contains("mode") ? " · " + in.value("mode").toString().toUpper() : QString()));
        reportState(1100);
        return;
    }
    if (name == "set_listening") {
        if (in.contains("mode") && !modes.contains(in.value("mode").toString())) { fail("Unknown mode."); return; }
        QStringList did;
        if (in.contains("mode")) { m_radio->setDemod(in.value("mode").toString()); did << in.value("mode").toString().toUpper(); }
        if (in.contains("bandwidth_hz")) { m_radio->setBandwidth(in.value("bandwidth_hz").toDouble()); did << QString("%1 kHz wide").arg(m_radio->bandwidth() / 1000, 0, 'f', 1); }
        if (in.contains("squelch")) { const QString s = in.value("squelch").toString(); m_radio->setSquelchMode(s == "auto" ? 1 : s == "manual" ? 2 : 0); did << "squelch " + s; }
        if (in.contains("squelch_db")) { if (m_radio->squelchMode() == 2) m_radio->setSquelchLevel(in.value("squelch_db").toDouble()); else m_radio->setSquelchMargin(in.value("squelch_db").toDouble()); }
        if (in.contains("volume")) { m_radio->setVolume(in.value("volume").toDouble()); did << "volume"; }
        if (in.contains("muted")) { m_radio->setMuted(in.value("muted").toBool()); did << (in.value("muted").toBool() ? "muted" : "unmuted"); }
        if (in.contains("stereo")) m_radio->setStereo(in.value("stereo").toBool());
        if (in.contains("voice_filter")) m_radio->setVoiceFilter(in.value("voice_filter").toBool());
        if (in.contains("step_hz")) m_radio->setStep(in.value("step_hz").toDouble());
        note("tool", "Listening settings changed" + (did.isEmpty() ? QString() : ": " + did.join(", ")));
        reportState(600);
        return;
    }
    if (name == "set_tuner") {
        QStringList did;
        if (in.contains("gain_db")) {
            const double gain = in.value("gain_db").toDouble(-1);
            if (!(gain >= 0 && gain <= 49.6)) { fail("gain_db must be between 0 and 49.6."); return; }
            m_radio->setGain(gain); did << QString("gain %1 dB").arg(gain, 0, 'f', 1);
        }
        if (in.contains("auto_gain")) { m_radio->setAutoGain(in.value("auto_gain").toBool()); did << (in.value("auto_gain").toBool() ? "automatic gain" : "manual gain"); }
        if (in.contains("sample_rate_hz")) {
            if (m_capture && m_capture->active()) { fail("Device capture is running and needs 2.048 MS/s. Stop it first."); return; }
            m_radio->setSampleRate(in.value("sample_rate_hz").toVariant().toDouble()); did << QString("%1 MS/s").arg(m_radio->sampleRate() / 1e6);
        }
        if (in.contains("ppm")) { m_radio->setPpm(in.value("ppm").toInt()); did << QString("%1 ppm").arg(m_radio->ppm()); }
        if (in.contains("direct_sampling")) m_radio->setDirectSampling(in.value("direct_sampling").toInt());
        if (in.contains("fft_size")) { m_radio->setFftSize(in.value("fft_size").toInt()); did << QString("%1 bins").arg(m_radio->fftSize()); }
        note("tool", "Receiver settings changed" + (did.isEmpty() ? QString() : ": " + did.join(", ")));
        reportState(900);
        return;
    }
    if (name == "find_signals") {
        if (!m_radio->running() || m_radio->mode() != "spectrum") { fail("The RTL-SDR is not showing a spectrum. Use tune_radio first."); return; }
        QJsonArray list = QJsonArray::fromVariantList(m_radio->findSignals(in.value("threshold_db").toDouble(10)).mid(0, 40));
        note("tool", QString("Looked for signals in view: %1 found").arg(list.size()));
        done(json(QJsonObject{{"center_mhz", m_radio->frequency()}, {"span_mhz", m_radio->sampleRate() / 1e6}, {"signals", list}}), false);
        return;
    }
    if (name == "survey_band") {
        const double low = in.value("low_mhz").toDouble(-1), high = in.value("high_mhz").toDouble(-1);
        if (m_capture && m_capture->active()) { fail("Device capture is running. Stop it first."); return; }
        emit viewRequested("radio");
        auto finished = std::make_shared<bool>(false);
        auto connection = std::make_shared<QMetaObject::Connection>();
        *connection = connect(m_scanner, &Scanner::surveyFinished, this, [this, done, finished, connection](const QVariantList &results) {
            disconnect(*connection);
            if (*finished) return;
            *finished = true;
            note("tool", QString("Survey finished: %1 signals").arg(results.size()));
            done(json(QJsonObject{{"signals", QJsonArray::fromVariantList(results.mid(0, 80))}, {"total", results.size()}}), false);
        });
        m_scanner->survey(low, high);
        if (m_scanner->task() != "survey") { disconnect(*connection); *finished = true; fail(m_scanner->status()); return; }
        note("tool", QString("Surveying %1–%2 MHz…").arg(low, 0, 'f', 3).arg(high, 0, 'f', 3));
        later(150000, [this, done, finished, connection] { if (*finished) return; *finished = true; disconnect(*connection); m_scanner->stop(); done(text("The survey did not finish in time."), true); });
        return;
    }
    if (name == "seek_signal" || name == "start_activity") {
        if (m_capture && m_capture->active()) m_capture->stop();
        emit viewRequested("radio");
        if (name == "seek_signal") {
            const QString direction = in.value("direction").toString();
            if (direction != "up" && direction != "down") { fail("direction must be up or down."); return; }
            m_scanner->seek(direction == "up" ? 1 : -1);
            note("tool", "Seeking " + direction + "…");
        } else {
            const QString id = in.value("id").toString();
            if (!m_scanner->activity(id)) { fail("Unknown activity id."); return; }
            note("tool", "Started: " + id);
        }
        // Wait for a seek or channel comparison to settle; a continuous scan is reported while it runs.
        auto waited = std::make_shared<int>(0);
        auto poll = std::make_shared<std::function<void()>>();
        *poll = [this, done, waited, poll] {
            const QString task = m_scanner->task();
            if ((task == "seek" || task == "strongest") && *waited < 25000) { *waited += 250; later(250, *poll); return; }
            later(900, [this, done] { done(json(radioState()), false); });
        };
        later(400, *poll);
        return;
    }
    if (name == "stop_scanning") { m_scanner->stop(); note("tool", "Scanning stopped"); reportState(300); return; }
    if (name == "look_at_spectrum") {
        const bool esp = in.value("source").toString() == "esp32";
        QJsonObject summary;
        if (esp) {
            if (!m_esp || !m_esp->available()) { fail("No ESP-SDR board is connected."); return; }
            summary = QJsonObject::fromVariantMap(m_esp->snapshot());
        } else {
            if (!m_radio->running() || m_radio->mode() != "spectrum") { fail("The RTL-SDR is not showing a spectrum. Use tune_radio first."); return; }
            summary = QJsonObject{{"center_mhz", m_radio->frequency()}, {"span_mhz", m_radio->sampleRate() / 1e6}, {"tuned_mhz", m_radio->vfo()}, {"demodulator", m_radio->demod()},
                {"noise_floor_dbfs_per_bin", m_radio->floorDb()}, {"strongest_signals", QJsonArray::fromVariantList(m_radio->findSignals(12).mid(0, 10))}};
        }
        emit viewRequested(esp ? "esp32" : "radio");
        // Give a freshly shown view a moment to draw before taking its picture.
        later(700, [this, done, esp, summary] {
            QJsonArray output = json(summary);
            const QImage image = m_sendPictures && m_imageSource ? m_imageSource(esp ? "esp" : "rtl") : QImage();
            if (image.isNull()) {
                output.append(QJsonObject{{"type", "text"}, {"text", m_sendPictures ? "The display is not on screen, so no picture is available; use the numbers above." : "The person has turned pictures off; use the numbers above."}});
                note("tool", "Read the spectrum measurements");
            } else {
                QByteArray png;
                QBuffer buffer(&png);
                buffer.open(QIODevice::WriteOnly);
                image.save(&buffer, "PNG");
                output.append(QJsonObject{{"type", "image"}, {"source", QJsonObject{{"type", "base64"}, {"media_type", "image/png"}, {"data", QString::fromLatin1(png.toBase64())}}}});
                note("tool", "Looked at the spectrum display");
            }
            done(output, false);
        });
        return;
    }
    if (name == "get_decoded_data") {
        QJsonArray aircraft;
        for (const auto &row : m_radio->aircraft().mid(0, 15)) {
            const auto a = row.toMap();
            aircraft.append(QJsonObject{{"flight", a.value("flight").toString()}, {"hex", a.value("hex").toString()}, {"altitude", a.value("altitudeLabel").toString()},
                {"speed_kt", QJsonValue::fromVariant(a.value("speed"))}, {"position_known", a.value("position").toBool()}});
        }
        QJsonArray devices;
        if (m_capture) for (const auto &row : m_capture->packets().mid(0, 12)) devices.append(QJsonObject{{"model", row.toMap().value("model").toString()}, {"time", row.toMap().value("time").toString()}, {"mhz", row.toMap().value("frequency").toDouble()}});
        note("tool", "Read the decoder output");
        done(json(QJsonObject{{"fm_station_data", QJsonObject::fromVariantMap(m_radio->rds())}, {"messages", QJsonArray::fromVariantList(m_radio->decoded().mid(0, 20))},
            {"aircraft_mode", m_radio->mode() == "sky"}, {"aircraft_count", m_radio->aircraft().size()}, {"aircraft", aircraft}, {"device_packets", devices},
            {"device_capture_status", m_capture ? m_capture->status() : QString()}}), false);
        return;
    }
    if (name == "bookmarks") {
        if (!m_bookmarks) { fail("Bookmarks are not available."); return; }
        if (in.value("action").toString() == "add") {
            const double mhz = in.contains("frequency_mhz") ? in.value("frequency_mhz").toDouble() : m_radio->vfo();
            const bool added = m_bookmarks->add(in.value("name").toString(), mhz, m_radio->demod(), m_radio->bandwidth());
            note("tool", added ? QString("Bookmarked %1 MHz").arg(mhz, 0, 'f', 4) : QString("That frequency is already bookmarked"));
            done(text(added ? "Saved." : "Not saved: that frequency is already bookmarked or is out of range."), !added);
            return;
        }
        QJsonArray list;
        for (const auto &item : m_bookmarks->items().mid(0, 120)) list.append(QJsonObject{{"name", item.toMap().value("name").toString()}, {"mhz", item.toMap().value("mhz").toDouble()}, {"mode", item.toMap().value("mode").toString()}});
        done(json(QJsonObject{{"bookmarks", list}}), false);
        return;
    }
    if (name == "record") {
        const int seconds = in.value("seconds").toInt();
        const QString kind = in.value("kind").toString();
        if (seconds < 1 || seconds > 300 || (kind != "audio" && kind != "iq")) { fail("kind must be audio or iq, and seconds between 1 and 300."); return; }
        if (!m_radio->running() || m_radio->mode() != "spectrum") { fail("The RTL-SDR is not receiving. Use tune_radio first."); return; }
        if (m_radio->recordingDirectory().isEmpty()) { fail("Recording is unavailable in this mode."); return; }
        if (kind == "audio") {
            if (m_radio->demod() == "off") { fail("Choose a listening mode before recording audio."); return; }
            m_radio->startAudioRecording();
            QTimer::singleShot(seconds * 1000, m_radio, &Receiver::stopAudioRecording);
        } else m_radio->startIqRecording(seconds);
        note("tool", QString("Recording %1 for %2 s").arg(kind == "audio" ? "audio" : "raw I/Q").arg(seconds));
        done(text(QString("Recording started. It stops by itself after %1 s. Files are kept in %2.").arg(seconds).arg(m_radio->recordingDirectory())), false);
        return;
    }
    if (name == "show_view") {
        const QString view = in.value("view").toString();
        if (!QStringList{"aircraft", "radio", "drone_ids", "device_capture", "esp32"}.contains(view)) { fail("Unknown view."); return; }
        if (view == "aircraft") { if (m_capture && m_capture->active()) m_capture->stop(); if (m_scanner->active()) m_scanner->stop(); m_radio->sky(); }
        else if (view == "radio" && m_radio->mode() != "spectrum") m_radio->tune(m_radio->vfo());
        emit viewRequested(view == "drone_ids" ? "drones" : view == "device_capture" ? "capture" : view);
        note("tool", "Showing " + QString(view).replace('_', ' '));
        reportState(900);
        return;
    }
    if (name == "device_capture") {
        if (!m_capture) { fail("Device capture is not available."); return; }
        if (in.value("action").toString() == "stop") { m_capture->stop(); note("tool", "Device capture stopped"); done(text(m_capture->status()), false); return; }
        const double mhz = in.contains("frequency_mhz") ? in.value("frequency_mhz").toDouble() : 433.92;
        if (!PacketCapture::valid(mhz)) { fail("frequency_mhz must be between 1.6 and 1764.9."); return; }
        if (m_scanner->active()) m_scanner->stop();
        emit viewRequested("capture");
        m_capture->start(mhz);
        note("tool", QString("Device capture on %1 MHz").arg(mhz));
        later(900, [this, done] { done(json(QJsonObject{{"active", m_capture->active()}, {"status", m_capture->status()}, {"center_mhz", m_capture->frequency()}}), !m_capture->active()); });
        return;
    }
    if (name == "esp32_control") {
        if (!m_esp || !m_esp->available()) { fail("No ESP32 running ESP-SDR firmware is connected. The person can connect it on the ESP32 SDR tab."); return; }
        if (in.contains("frequency_mhz")) {
            const double mhz = in.value("frequency_mhz").toDouble();
            if (mhz < m_esp->minFrequency() || mhz > m_esp->maxFrequency()) { fail(QString("frequency_mhz must be between %1 and %2.").arg(m_esp->minFrequency()).arg(m_esp->maxFrequency())); return; }
        }
        emit viewRequested("esp32");
        if (in.contains("view")) m_esp->setView(in.value("view").toString());
        if (in.contains("span_mhz")) m_esp->setSpectrumRate(int(in.value("span_mhz").toVariant().toDouble() * 1e6));
        if (in.contains("fft_bins")) m_esp->setFftBins(in.value("fft_bins").toInt());
        if (in.contains("gain")) {
            const QString gain = in.value("gain").toVariant().toString();
            if (gain == "auto") m_esp->setManualGain(false);
            else { m_esp->setGainIndex(int(gain.toDouble())); m_esp->setManualGain(true); }
        }
        if (in.contains("analog_bandwidth_mhz")) m_esp->setBandwidth(in.value("analog_bandwidth_mhz").toDouble());
        if (in.contains("frequency_mhz")) m_esp->tune(in.value("frequency_mhz").toDouble());
        if (in.value("action").toString() == "start") m_esp->start();
        else if (in.value("action").toString() == "stop") m_esp->stop();
        if (in.value("save_snapshot").toBool()) later(1200, [this] { if (m_esp) m_esp->captureSnapshot(); });
        note("tool", "ESP32 receiver settings changed");
        later(in.value("save_snapshot").toBool() ? 3000 : 1800, [this, done] { done(json(m_esp ? QJsonObject::fromVariantMap(m_esp->snapshot()) : QJsonObject{}), false); });
        return;
    }
    fail("Unknown tool: " + name);
}
