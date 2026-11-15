// SPDX-License-Identifier: LGPL-3.0-or-later
#include "packet_decoders.h"
#include <QHash>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace Afsk {
void Demodulator::configure(double sampleRate, double baud, double markHz, double spaceHz) {
    m_window = std::max(4, int(std::lround(sampleRate / baud)));
    m_stride = std::max(1, m_window / 8);
    m_increment = m_stride * baud / sampleRate;
    m_mark.resize(m_window); m_space.resize(m_window);
    for (int k = 0; k < m_window; ++k) {
        m_mark[k] = std::polar(1.0f, float(-2 * std::numbers::pi * markHz * k / sampleRate));
        m_space[k] = std::polar(1.0f, float(-2 * std::numbers::pi * spaceHz * k / sampleRate));
    }
    reset();
}
void Demodulator::reset() {
    m_history.assign(m_window, 0.0f);
    m_write = 0; m_clock = 0; m_countdown = m_stride; m_level = false;
}
void Demodulator::process(const float *audio, size_t count, std::vector<bool> &bits) {
    for (size_t i = 0; i < count; ++i) {
        m_history[m_write] = audio[i];
        m_write = (m_write + 1) % m_window;
        if (--m_countdown > 0) continue;
        m_countdown = m_stride;
        std::complex<float> mark{}, space{};
        for (int k = 0; k < m_window; ++k) {
            const float v = m_history[(m_write + k) % m_window];
            mark += v * m_mark[k];
            space += v * m_space[k];
        }
        const bool level = std::norm(mark) > std::norm(space);
        // Tone changes should fall half a bit before each sampling instant.
        if (level != m_level) {
            m_clock += m_clock < 0.5 - m_increment / 2 ? m_increment / 8 : -m_increment / 8;
            m_level = level;
        }
        m_clock += m_increment;
        if (m_clock >= 1.0) { m_clock -= 1.0; bits.push_back(level); }
    }
}
}

namespace Ax25 {
quint16 fcs(const QByteArray &frame) {
    quint16 crc = 0xffff;
    for (const char c : frame) {
        crc ^= quint8(c);
        for (int i = 0; i < 8; ++i) crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
    }
    return quint16(~crc);
}
static bool address(const QByteArray &frame, int at, QString &call, bool &last, bool &repeated) {
    QString name;
    for (int i = 0; i < 6; ++i) {
        const quint8 raw = quint8(frame[at + i]);
        if (raw & 1) return false;
        const char c = char(raw >> 1);
        if (c == ' ') continue;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
        name.append(QChar(c));
    }
    if (name.isEmpty()) return false;
    const quint8 ssid = quint8(frame[at + 6]);
    if ((ssid >> 1) & 15) name += "-" + QString::number((ssid >> 1) & 15);
    call = name; last = ssid & 1; repeated = ssid & 0x80;
    return true;
}
bool parse(const QByteArray &frame, Frame &out) {
    if (frame.size() < 15) return false;
    out = Frame{};
    out.raw = frame;
    bool last = false, repeated = false;
    if (!address(frame, 0, out.destination, last, repeated) || last) return false;
    if (!address(frame, 7, out.source, last, repeated)) return false;
    int at = 14;
    while (!last) {
        if (at + 7 > frame.size() || out.path.size() >= 8) return false;
        QString hop;
        if (!address(frame, at, hop, last, repeated)) return false;
        out.path.append(repeated ? hop + "*" : hop);
        at += 7;
    }
    if (at >= frame.size()) return false;
    const quint8 control = quint8(frame[at]);
    if ((control & 0xef) == 0x03 && at + 2 <= frame.size()) {
        // Unnumbered information: the only frame type APRS uses.
        QString text;
        for (const char c : frame.mid(at + 2)) text.append(quint8(c) >= 0x20 && quint8(c) < 0x7f ? QChar(c) : QChar('.'));
        out.info = text;
    } else out.info = QString("[control 0x%1, %2 bytes]").arg(control, 2, 16, QChar('0')).arg(frame.size() - at - 1);
    return true;
}
QString Frame::summary() const {
    QString s = source + ">" + destination;
    if (!path.isEmpty()) s += "," + path.join(",");
    return s + ":" + info;
}
QVariantMap Frame::toMap() const {
    return {{"kind", "ax25"}, {"source", source}, {"destination", destination}, {"path", path.join(",")}, {"info", info}, {"text", summary()}};
}
static QByteArray encodeAddress(const QString &call, bool last) {
    const auto parts = call.split('-');
    QByteArray out(7, char(' ' << 1));
    const auto name = parts.value(0).toUpper().toLatin1().left(6);
    for (int i = 0; i < name.size(); ++i) out[i] = char(name[i] << 1);
    out[6] = char(0x60 | ((parts.value(1).toInt() & 15) << 1) | (last ? 1 : 0));
    return out;
}
QByteArray encodeUi(const QString &source, const QString &destination, const QStringList &path, const QByteArray &info) {
    QByteArray frame = encodeAddress(destination, false) + encodeAddress(source, path.isEmpty());
    for (int i = 0; i < path.size(); ++i) frame += encodeAddress(path[i], i == path.size() - 1);
    frame += char(0x03); frame += char(0xf0);
    return frame + info;
}
std::vector<bool> toNrziBits(const QByteArray &frame, int leadingFlags) {
    std::vector<bool> data;
    auto flag = [&] { for (int i = 0; i < 8; ++i) data.push_back((0x7e >> i) & 1); };
    for (int i = 0; i < leadingFlags; ++i) flag();
    QByteArray payload = frame;
    const quint16 check = fcs(frame);
    payload += char(check & 0xff); payload += char(check >> 8);
    int ones = 0;
    for (const char c : payload)
        for (int i = 0; i < 8; ++i) {
            const bool bit = (quint8(c) >> i) & 1;
            data.push_back(bit);
            ones = bit ? ones + 1 : 0;
            if (ones == 5) { data.push_back(false); ones = 0; }   // bit stuffing
        }
    flag(); flag();
    std::vector<bool> line;
    bool level = true;
    for (const bool bit : data) { if (!bit) level = !level; line.push_back(level); }   // NRZI: a zero toggles the tone
    return line;
}
Decoder::Decoder() { m_modem.configure(48000, 1200, 1200, 2200); }
void Decoder::reset() { m_modem.reset(); m_frame.clear(); m_ones = 0; m_bitCount = 0; m_byte = 0; m_inFrame = false; m_lastLevel = false; }
QVector<Frame> Decoder::process(const float *audio, size_t count) {
    QVector<Frame> out;
    m_bits.clear();
    m_modem.process(audio, count, m_bits);
    for (const bool level : m_bits) bit(level, out);
    return out;
}
void Decoder::bit(bool level, QVector<Frame> &out) {
    const bool data = level == m_lastLevel;
    m_lastLevel = level;
    m_ones = (m_ones >> 1) | (data ? 0x80 : 0);          // last eight line bits, newest on top
    if (m_ones == 0x7e) {                                  // flag: frame boundary
        if (m_inFrame && m_frame.size() >= 17) {
            const QByteArray body = m_frame.left(m_frame.size() - 2);
            const quint16 received = quint8(m_frame[m_frame.size() - 2]) | (quint8(m_frame[m_frame.size() - 1]) << 8);
            Frame frame;
            if (fcs(body) == received && parse(body, frame)) out.append(frame);
            else ++m_bad;
        }
        m_frame.clear(); m_bitCount = 0; m_byte = 0; m_inFrame = true;
        return;
    }
    if (m_ones == 0xfe) { m_inFrame = false; m_frame.clear(); return; }   // seven ones: abort
    if ((m_ones & 0xfc) == 0x7c) return;                   // stuffed zero after five ones
    if (!m_inFrame) return;
    m_byte = quint8((m_byte >> 1) | (data ? 0x80 : 0));
    if (++m_bitCount == 8) {
        m_bitCount = 0;
        if (m_frame.size() < 400) m_frame.append(char(m_byte)); else m_inFrame = false;
    }
}
}

namespace Same {
QString eventName(const QString &code) {
    static const QHash<QString, QString> names{
        {"EAN", "Emergency Action Notification"}, {"NPT", "National Periodic Test"}, {"RMT", "Required Monthly Test"}, {"RWT", "Required Weekly Test"},
        {"ADR", "Administrative Message"}, {"AVW", "Avalanche Warning"}, {"AVA", "Avalanche Watch"}, {"BZW", "Blizzard Warning"}, {"BLU", "Blue Alert"},
        {"CAE", "Child Abduction Emergency"}, {"CDW", "Civil Danger Warning"}, {"CEM", "Civil Emergency Message"}, {"CFW", "Coastal Flood Warning"},
        {"CFA", "Coastal Flood Watch"}, {"DSW", "Dust Storm Warning"}, {"EQW", "Earthquake Warning"}, {"EVI", "Evacuation Immediate"},
        {"EWW", "Extreme Wind Warning"}, {"FRW", "Fire Warning"}, {"FFW", "Flash Flood Warning"}, {"FFA", "Flash Flood Watch"}, {"FFS", "Flash Flood Statement"},
        {"FLW", "Flood Warning"}, {"FLA", "Flood Watch"}, {"FLS", "Flood Statement"}, {"HMW", "Hazardous Materials Warning"}, {"HWW", "High Wind Warning"},
        {"HWA", "High Wind Watch"}, {"HUW", "Hurricane Warning"}, {"HUA", "Hurricane Watch"}, {"HLS", "Hurricane Statement"}, {"LEW", "Law Enforcement Warning"},
        {"LAE", "Local Area Emergency"}, {"NMN", "Network Message Notification"}, {"TOE", "911 Telephone Outage Emergency"}, {"NUW", "Nuclear Power Plant Warning"},
        {"DMO", "Practice / Demo Warning"}, {"RHW", "Radiological Hazard Warning"}, {"SVR", "Severe Thunderstorm Warning"}, {"SVA", "Severe Thunderstorm Watch"},
        {"SVS", "Severe Weather Statement"}, {"SPW", "Shelter in Place Warning"}, {"SMW", "Special Marine Warning"}, {"SPS", "Special Weather Statement"},
        {"SSA", "Storm Surge Watch"}, {"SSW", "Storm Surge Warning"}, {"TOR", "Tornado Warning"}, {"TOA", "Tornado Watch"}, {"TRW", "Tropical Storm Warning"},
        {"TRA", "Tropical Storm Watch"}, {"TSW", "Tsunami Warning"}, {"TSA", "Tsunami Watch"}, {"VOW", "Volcano Warning"}, {"WSW", "Winter Storm Warning"},
        {"WSA", "Winter Storm Watch"}};
    return names.value(code, "Unlisted event code");
}
static QString stateName(int fips) {
    static const QHash<int, QString> states{{1,"AL"},{2,"AK"},{4,"AZ"},{5,"AR"},{6,"CA"},{8,"CO"},{9,"CT"},{10,"DE"},{11,"DC"},{12,"FL"},{13,"GA"},{15,"HI"},
        {16,"ID"},{17,"IL"},{18,"IN"},{19,"IA"},{20,"KS"},{21,"KY"},{22,"LA"},{23,"ME"},{24,"MD"},{25,"MA"},{26,"MI"},{27,"MN"},{28,"MS"},{29,"MO"},{30,"MT"},
        {31,"NE"},{32,"NV"},{33,"NH"},{34,"NJ"},{35,"NM"},{36,"NY"},{37,"NC"},{38,"ND"},{39,"OH"},{40,"OK"},{41,"OR"},{42,"PA"},{44,"RI"},{45,"SC"},{46,"SD"},
        {47,"TN"},{48,"TX"},{49,"UT"},{50,"VT"},{51,"VA"},{53,"WA"},{54,"WV"},{55,"WI"},{56,"WY"},{72,"PR"}};
    return states.value(fips, QString("state %1").arg(fips, 2, 10, QChar('0')));
}
bool parse(const QString &header, Message &out) {
    out = Message{};
    out.raw = header;
    if (header == "NNNN") { out.endOfMessage = true; out.eventName = "End of message"; return true; }
    static const QRegularExpression re("^ZCZC-([A-Z]{3})-([A-Z0-9?]{3})((?:-[0-9]{6}){1,31})\\+([0-9]{4})-([0-9]{7})-([A-Za-z0-9/ ]{1,8})-?$");
    const auto match = re.match(header);
    if (!match.hasMatch()) return false;
    out.originator = match.captured(1);
    out.event = match.captured(2);
    out.eventName = eventName(out.event);
    for (const auto &code : match.captured(3).split('-', Qt::SkipEmptyParts)) {
        const int state = code.mid(1, 2).toInt(), county = code.mid(3, 3).toInt();
        out.areas.append(county ? QString("%1 county %2 (FIPS %3)").arg(stateName(state)).arg(county, 3, 10, QChar('0')).arg(code)
                                : QString("%1 statewide (FIPS %2)").arg(stateName(state), code));
    }
    const QString purge = match.captured(4), issued = match.captured(5);
    out.duration = QString("%1 h %2 min").arg(purge.left(2).toInt()).arg(purge.mid(2).toInt());
    out.issued = QString("day %1 %2:%3 UTC").arg(issued.left(3), issued.mid(3, 2), issued.mid(5, 2));
    out.station = match.captured(6).trimmed();
    return true;
}
QVariantMap Message::toMap() const {
    const QString text = endOfMessage ? QString("End of alert message") : QString("%1 (%2) from %3 · issued %4 · valid %5 · %6")
        .arg(eventName, event, station, issued, duration, areas.join("; "));
    return {{"kind", "same"}, {"raw", raw}, {"originator", originator}, {"event", event}, {"eventName", eventName}, {"station", station},
        {"issued", issued}, {"duration", duration}, {"areas", areas}, {"endOfMessage", endOfMessage}, {"text", text}};
}
std::vector<bool> toBits(const QString &header) {
    QByteArray bytes(16, char(0xab));
    bytes += header.toLatin1();
    std::vector<bool> bits;
    for (const char c : bytes) for (int i = 0; i < 8; ++i) bits.push_back((quint8(c) >> i) & 1);
    return bits;
}
Decoder::Decoder() { m_modem.configure(48000, 520.83, 2083.3, 1562.5); }
void Decoder::reset() { m_modem.reset(); m_text.clear(); m_shift = 0; m_bitCount = 0; m_synced = false; }
QVector<Message> Decoder::process(const float *audio, size_t count) {
    QVector<Message> out;
    m_bits.clear();
    m_modem.process(audio, count, m_bits);
    for (const bool mark : m_bits) bit(mark, out);
    return out;
}
void Decoder::finish(QVector<Message> &out) {
    Message message;
    // The header is sent three times; report each distinct header once.
    if (parse(m_text, message) && message.raw != m_lastRaw) { m_lastRaw = message.raw; out.append(message); }
    m_text.clear(); m_synced = false; m_shift = 0;
}
void Decoder::bit(bool mark, QVector<Message> &out) {
    m_shift = (m_shift >> 1) | (mark ? 0x80000000u : 0);
    if (!m_synced) {
        // Two aligned 0xAB preamble bytes establish byte alignment.
        if ((m_shift >> 16) == 0xabab) { m_synced = true; m_bitCount = 0; m_text.clear(); }
        return;
    }
    if (++m_bitCount < 8) return;
    m_bitCount = 0;
    const quint8 byte = quint8(m_shift >> 24);
    if (byte == 0xab && m_text.isEmpty()) return;
    if (byte < 0x20 || byte > 0x7e || m_text.size() > 268) { finish(out); return; }
    m_text.append(QChar(byte));
    const int plus = m_text.indexOf('+');
    if (m_text == "NNNN" || (plus > 0 && m_text.size() >= plus + 23)) finish(out);
}
}
