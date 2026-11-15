// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include "iq_frame_layout.h"
#include <QByteArray>
#include <QVector>
namespace IqFrames {
struct Frame { IqLayout::Header header; QByteArray payload; };
QByteArray encode(const IqLayout::Header &header, const QByteArray &payload);
class Parser {
public:
    // Returns complete frames. After a framing error the parser stays failed:
    // the stream boundary is unknown, so the owner must restart the helper.
    QVector<Frame> feed(const QByteArray &bytes);
    bool failed() const { return m_failed; }
    void reset() { m_buffer.clear(); m_offset = 0; m_failed = false; }
private:
    QByteArray m_buffer;
    qsizetype m_offset = 0;
    bool m_failed = false;
};
}
