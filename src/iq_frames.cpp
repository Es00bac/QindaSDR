// SPDX-License-Identifier: LGPL-3.0-or-later
#include "iq_frames.h"
namespace IqFrames {
QByteArray encode(const IqLayout::Header &header, const QByteArray &payload) {
    IqLayout::Header h = header;
    h.payloadBytes = quint32(payload.size());
    QByteArray out(IqLayout::headerSize, 0);
    IqLayout::write(h, reinterpret_cast<uint8_t *>(out.data()));
    return out + payload;
}
QVector<Frame> Parser::feed(const QByteArray &bytes) {
    QVector<Frame> frames;
    if (m_failed) return frames;
    m_buffer.append(bytes);
    for (;;) {
        const qsizetype available = m_buffer.size() - m_offset;
        if (available < IqLayout::headerSize) break;
        Frame frame;
        if (!IqLayout::read(reinterpret_cast<const uint8_t *>(m_buffer.constData()) + m_offset, frame.header)) {
            m_failed = true; m_buffer.clear(); m_offset = 0;
            return frames;
        }
        const qsizetype total = IqLayout::headerSize + qsizetype(frame.header.payloadBytes);
        if (available < total) break;
        frame.payload = m_buffer.mid(m_offset + IqLayout::headerSize, frame.header.payloadBytes);
        frames.append(frame);
        m_offset += total;
    }
    // Compact occasionally instead of shifting megabytes for every block.
    if (m_offset > 0 && (m_offset == m_buffer.size() || m_offset > 262144)) { m_buffer.remove(0, m_offset); m_offset = 0; }
    return frames;
}
}
