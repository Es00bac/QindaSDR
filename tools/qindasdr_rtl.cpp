// SPDX-License-Identifier: LGPL-3.0-or-later
// qindasdr-rtl: the application-owned RTL-SDR process. It streams framed raw
// I/Q on stdout, accepts tuner commands on stdin and reports on stderr. It
// exits when stdin closes, so the radio is released if the application dies.
// It never runs as a service and opens no network socket.
#include "iq_frame_layout.h"
#include <rtl-sdr.h>
#include <atomic>
#include <cerrno>
#include <climits>
#include <condition_variable>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <poll.h>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>
namespace {
rtlsdr_dev_t *device = nullptr;
std::atomic<bool> stopping{false};
std::mutex stateMutex, queueMutex, reportMutex;
std::condition_variable queueReady;
std::deque<std::vector<uint8_t>> queue;
struct { uint64_t center = 100000000; uint32_t rate = 2048000; int gain = 0; bool autoGain = true; } state;
std::atomic<int> settle{0};
std::atomic<uint32_t> dropped{0};
std::vector<int> gains;
uint32_t sequence = 0;
bool droppedPending = false;
constexpr size_t maxQueued = 96;       // about 0.4 s at 2.048 MS/s
constexpr uint32_t blockBytes = 16384;

void report(const char *format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    std::lock_guard<std::mutex> lock(reportMutex);
    std::fprintf(stderr, "QRTL %s\n", text);
    std::fflush(stderr);
}
void fail(const char *message) { report("{\"event\":\"error\",\"message\":\"%s\"}", message); }
void requestStop() {
    stopping = true;
    if (device) rtlsdr_cancel_async(device);
    queueReady.notify_all();
}
void onSignal(int) { requestStop(); }
void onSamples(unsigned char *data, uint32_t length, void *) {
    if (stopping || !length) return;
    IqLayout::Header header;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        header.centerHz = state.center; header.sampleRate = state.rate;
        header.gainTenthDb = int16_t(state.gain);
        if (state.autoGain) header.flags |= IqLayout::AutoGain;
    }
    const int pending = settle.load();
    if (pending > 0) { header.flags |= IqLayout::Settling; settle.store(pending - 1); }
    if (droppedPending) header.flags |= IqLayout::DroppedBefore;
    header.droppedTotal = dropped.load();
    header.payloadBytes = length & ~1u;
    std::vector<uint8_t> frame(IqLayout::headerSize + header.payloadBytes);
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        // Never block the USB callback: count what cannot be delivered.
        if (queue.size() >= maxQueued) { ++dropped; droppedPending = true; return; }
        header.sequence = sequence++;
        IqLayout::write(header, frame.data());
        std::memcpy(frame.data() + IqLayout::headerSize, data, header.payloadBytes);
        queue.push_back(std::move(frame));
        droppedPending = false;
    }
    queueReady.notify_one();
}
void writer() {
    for (;;) {
        std::vector<uint8_t> frame;
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            queueReady.wait(lock, [] { return stopping.load() || !queue.empty(); });
            if (queue.empty()) return;
            frame = std::move(queue.front());
            queue.pop_front();
        }
        size_t offset = 0;
        while (offset < frame.size()) {
            const ssize_t written = ::write(STDOUT_FILENO, frame.data() + offset, frame.size() - offset);
            if (written < 0) { if (errno == EINTR) continue; requestStop(); return; }
            offset += size_t(written);
        }
    }
}
int nearestGain(int tenths) {
    if (gains.empty()) return tenths;
    int best = gains.front();
    for (const int g : gains) if (std::abs(g - tenths) < std::abs(best - tenths)) best = g;
    return best;
}
bool validRate(long rate) { return (rate > 225000 && rate <= 300000) || (rate > 900000 && rate <= 3200000); }
bool setGain(const std::string &value) {
    if (value == "auto") {
        if (rtlsdr_set_tuner_gain_mode(device, 0) != 0) return false;
        std::lock_guard<std::mutex> lock(stateMutex);
        state.autoGain = true;
        return true;
    }
    const int wanted = nearestGain(std::atoi(value.c_str()));
    if (rtlsdr_set_tuner_gain_mode(device, 1) != 0 || rtlsdr_set_tuner_gain(device, wanted) != 0) return false;
    std::lock_guard<std::mutex> lock(stateMutex);
    state.autoGain = false; state.gain = wanted;
    return true;
}
void applyCommand(const std::string &key, const std::string &value) {
    const long long number = std::atoll(value.c_str());
    if (key == "freq") {
        if (number < 0 || number > UINT32_MAX || rtlsdr_set_center_freq(device, uint32_t(number)) != 0) { fail("tuner rejected that frequency"); return; }
        const uint32_t actual = rtlsdr_get_center_freq(device);
        { std::lock_guard<std::mutex> lock(stateMutex); state.center = actual ? actual : uint64_t(number); }
        settle = 2;
        report("{\"event\":\"set\",\"key\":\"freq\",\"value\":%llu}", (unsigned long long)(actual ? actual : number));
    } else if (key == "rate") {
        if (!validRate(number) || rtlsdr_set_sample_rate(device, uint32_t(number)) != 0) { fail("unsupported sample rate"); return; }
        const uint32_t actual = rtlsdr_get_sample_rate(device);
        { std::lock_guard<std::mutex> lock(stateMutex); state.rate = actual ? actual : uint32_t(number); }
        settle = 4;
        report("{\"event\":\"set\",\"key\":\"rate\",\"value\":%u}", actual ? actual : uint32_t(number));
    } else if (key == "gain") {
        if (!setGain(value)) { fail("tuner rejected that gain"); return; }
        std::lock_guard<std::mutex> lock(stateMutex);
        if (state.autoGain) report("{\"event\":\"set\",\"key\":\"gain\",\"value\":\"auto\"}");
        else report("{\"event\":\"set\",\"key\":\"gain\",\"value\":%d}", state.gain);
    } else if (key == "ppm") {
        const int result = rtlsdr_set_freq_correction(device, int(number));
        if (result != 0 && result != -2) { fail("frequency correction rejected"); return; }   // -2: already set
        settle = 2;
        report("{\"event\":\"set\",\"key\":\"ppm\",\"value\":%d}", int(number));
    } else if (key == "agc") {
        if (rtlsdr_set_agc_mode(device, number ? 1 : 0) != 0) { fail("digital AGC not available"); return; }
        report("{\"event\":\"set\",\"key\":\"agc\",\"value\":%d}", number ? 1 : 0);
    } else if (key == "direct") {
        if (number < 0 || number > 2 || rtlsdr_set_direct_sampling(device, int(number)) != 0) { fail("direct sampling not available"); return; }
        uint64_t centre;
        { std::lock_guard<std::mutex> lock(stateMutex); centre = state.center; }
        rtlsdr_set_center_freq(device, uint32_t(centre));
        settle = 4;
        report("{\"event\":\"set\",\"key\":\"direct\",\"value\":%d}", int(number));
    } else if (key == "offset") {
        if (rtlsdr_set_offset_tuning(device, number ? 1 : 0) != 0) { fail("offset tuning is not supported by this tuner"); return; }
        report("{\"event\":\"set\",\"key\":\"offset\",\"value\":%d}", number ? 1 : 0);
    } else if (key == "biast") {
        if (rtlsdr_set_bias_tee(device, number ? 1 : 0) != 0) { fail("bias tee is not supported by this receiver"); return; }
        report("{\"event\":\"set\",\"key\":\"biast\",\"value\":%d}", number ? 1 : 0);
    } else if (key == "bw") {
        if (number < 0 || rtlsdr_set_tuner_bandwidth(device, uint32_t(number)) != 0) { fail("tuner bandwidth rejected"); return; }
        report("{\"event\":\"set\",\"key\":\"bw\",\"value\":%lld}", number);
    } else if (key == "quit") requestStop();
    else fail("unknown command");
}
void commands() {
    std::string line;
    while (!stopping) {
        pollfd input{STDIN_FILENO, POLLIN, 0};
        const int ready = ::poll(&input, 1, 200);
        if (ready < 0) { if (errno == EINTR) continue; break; }
        if (!ready) continue;
        char buffer[256];
        const ssize_t count = ::read(STDIN_FILENO, buffer, sizeof buffer);
        if (count <= 0) break;                    // owner closed the pipe or went away
        for (ssize_t i = 0; i < count; ++i) {
            if (buffer[i] != '\n') { if (line.size() < 200) line.push_back(buffer[i]); continue; }
            const auto space = line.find(' ');
            applyCommand(line.substr(0, space), space == std::string::npos ? std::string() : line.substr(space + 1));
            line.clear();
        }
    }
    requestStop();
}
const char *tunerName(rtlsdr_tuner tuner) {
    switch (tuner) {
    case RTLSDR_TUNER_E4000: return "E4000";
    case RTLSDR_TUNER_FC0012: return "FC0012";
    case RTLSDR_TUNER_FC0013: return "FC0013";
    case RTLSDR_TUNER_FC2580: return "FC2580";
    case RTLSDR_TUNER_R820T: return "R820T";
    case RTLSDR_TUNER_R828D: return "R828D";
    default: return "unknown";
    }
}
std::string jsonText(const char *text) {
    std::string out;
    for (const char *p = text; *p; ++p) if (*p >= 0x20 && *p != '"' && *p != '\\') out.push_back(*p);
    return out;
}
}

int main(int argc, char **argv) {
    std::string gainArg = "auto", deviceArg = "0";
    long long frequency = 100000000, rate = 2048000, ppm = 0, direct = 0, agc = 0, biast = 0, offsetTuning = 0, bandwidth = 0;
    bool list = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--list") { list = true; continue; }
        if (i + 1 >= argc) { std::fprintf(stderr, "Missing value for %s\n", arg.c_str()); return 2; }
        const char *value = argv[++i];
        if (arg == "--freq") frequency = std::atoll(value);
        else if (arg == "--rate") rate = std::atoll(value);
        else if (arg == "--gain") gainArg = value;
        else if (arg == "--ppm") ppm = std::atoll(value);
        else if (arg == "--direct") direct = std::atoll(value);
        else if (arg == "--agc") agc = std::atoll(value);
        else if (arg == "--biast") biast = std::atoll(value);
        else if (arg == "--offset-tuning") offsetTuning = std::atoll(value);
        else if (arg == "--bw") bandwidth = std::atoll(value);
        else if (arg == "--device") deviceArg = value;
        else { std::fprintf(stderr, "Unknown option %s\n", arg.c_str()); return 2; }
    }
    const uint32_t count = rtlsdr_get_device_count();
    if (list) {
        std::string devices;
        for (uint32_t i = 0; i < count; ++i) {
            char maker[256] = "", product[256] = "", serial[256] = "";
            rtlsdr_get_device_usb_strings(i, maker, product, serial);
            devices += (i ? "," : "") + std::string("{\"index\":") + std::to_string(i) + ",\"name\":\"" + jsonText(rtlsdr_get_device_name(i)) +
                       "\",\"serial\":\"" + jsonText(serial) + "\"}";
        }
        std::printf("{\"devices\":[%s]}\n", devices.c_str());
        return 0;
    }
    if (!count) { fail("No RTL-SDR receiver is connected"); return 3; }
    if (!validRate(rate) || frequency < 0 || frequency > UINT32_MAX || direct < 0 || direct > 2) { fail("Invalid frequency, rate or sampling mode"); return 2; }
    int index = rtlsdr_get_index_by_serial(deviceArg.c_str());
    if (index < 0) index = std::atoi(deviceArg.c_str());
    if (index < 0 || uint32_t(index) >= count || rtlsdr_open(&device, uint32_t(index)) != 0 || !device) {
        device = nullptr;
        fail("Cannot open the RTL-SDR. Another program may be using it");
        return 4;
    }
    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    const int gainCount = rtlsdr_get_tuner_gains(device, nullptr);
    if (gainCount > 0) { gains.resize(gainCount); rtlsdr_get_tuner_gains(device, gains.data()); }
    bool ok = rtlsdr_set_sample_rate(device, uint32_t(rate)) == 0;
    if (direct) ok = ok && rtlsdr_set_direct_sampling(device, int(direct)) == 0;
    if (ppm) { const int r = rtlsdr_set_freq_correction(device, int(ppm)); ok = ok && (r == 0 || r == -2); }
    ok = ok && rtlsdr_set_center_freq(device, uint32_t(frequency)) == 0;
    ok = ok && setGain(gainArg);
    if (!ok) { fail("The receiver rejected its initial settings"); rtlsdr_close(device); return 4; }
    if (agc) rtlsdr_set_agc_mode(device, 1);
    if (bandwidth > 0) rtlsdr_set_tuner_bandwidth(device, uint32_t(bandwidth));
    const bool biasOk = !biast || rtlsdr_set_bias_tee(device, 1) == 0;
    const bool offsetOk = !offsetTuning || rtlsdr_set_offset_tuning(device, 1) == 0;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        const uint32_t actualRate = rtlsdr_get_sample_rate(device), actualCentre = rtlsdr_get_center_freq(device);
        state.rate = actualRate ? actualRate : uint32_t(rate);
        state.center = actualCentre ? actualCentre : uint64_t(frequency);
    }
    std::string gainList;
    for (size_t i = 0; i < gains.size(); ++i) gainList += (i ? "," : "") + std::to_string(gains[i]);
    report("{\"event\":\"ready\",\"name\":\"%s\",\"tuner\":\"%s\",\"gains\":[%s],\"rate\":%u,\"freq\":%llu,\"biast\":%s,\"offset\":%s}",
           jsonText(rtlsdr_get_device_name(uint32_t(index))).c_str(), tunerName(rtlsdr_get_tuner_type(device)), gainList.c_str(), state.rate,
           (unsigned long long)state.center, biasOk ? (biast ? "true" : "false") : "null", offsetOk ? (offsetTuning ? "true" : "false") : "null");
    rtlsdr_reset_buffer(device);
    std::thread writerThread(writer), commandThread(commands);
    const int result = rtlsdr_read_async(device, onSamples, nullptr, 12, blockBytes);
    const bool lost = result != 0 && !stopping;
    if (lost) fail("The RTL-SDR stopped delivering samples");
    requestStop();
    writerThread.join();
    commandThread.join();
    if (biast) rtlsdr_set_bias_tee(device, 0);      // never leave antenna power on after exit
    rtlsdr_close(device);
    return lost ? 5 : 0;
}
