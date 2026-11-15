// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <algorithm>
#include <mutex>
#include <vector>
// Stereo float audio handed from a DSP thread to the sound device. Bounded:
// when the device stops reading, the oldest audio is discarded.
class AudioRing {
public:
    static constexpr int rate = 48000;
    explicit AudioRing(int capacityFrames = rate) : m_data(size_t(capacityFrames) * 2) {}
    void push(const float *stereo, size_t frames) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const size_t capacity = m_data.size() / 2;
        for (size_t i = 0; i < frames; ++i) {
            if (m_count == capacity) { m_read = (m_read + 1) % capacity; --m_count; ++m_overruns; }
            const size_t at = (m_read + m_count) % capacity;
            m_data[2 * at] = stereo[2 * i];
            m_data[2 * at + 1] = stereo[2 * i + 1];
            ++m_count;
        }
    }
    // Adds up to `frames` frames into `out`; plays silence while refilling
    // after an underrun so a starved stream does not stutter.
    size_t mixInto(float *out, size_t frames) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const size_t capacity = m_data.size() / 2;
        if (!m_primed) { if (m_count < size_t(rate) * 80 / 1000) return 0; m_primed = true; }
        const size_t take = std::min(frames, m_count);
        for (size_t i = 0; i < take; ++i) {
            out[2 * i] += m_data[2 * m_read];
            out[2 * i + 1] += m_data[2 * m_read + 1];
            m_read = (m_read + 1) % capacity;
        }
        m_count -= take;
        if (!m_count) m_primed = false;
        return take;
    }
    size_t frames() {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_count;
    }
    void clear() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_count = 0; m_read = 0; m_primed = false;
    }
    void trimTo(size_t frames) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const size_t capacity = m_data.size() / 2;
        if (m_count > frames) { m_read = (m_read + (m_count - frames)) % capacity; m_count = frames; }
    }
private:
    std::mutex m_mutex;
    std::vector<float> m_data;
    size_t m_read = 0, m_count = 0;
    unsigned long long m_overruns = 0;
    bool m_primed = false;
};
