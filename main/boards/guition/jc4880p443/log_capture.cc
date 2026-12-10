#include "log_capture.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

namespace log_capture {
namespace {

constexpr int kLines = 200;
constexpr int kLineLen = 160;

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
char (*s_ring)[kLineLen] = nullptr;   // kLines x kLineLen in PSRAM
int s_head = 0;   // next slot to write
int s_count = 0;
char s_cur[kLineLen];
int s_cur_len = 0;
std::atomic<uint32_t> s_seq{0};
std::atomic<bool> s_enabled{false};
bool s_installed = false;
vprintf_like_t s_prev = nullptr;

// Called with s_mux held.
void CommitLine() {
    if (s_cur_len == 0) {
        return;
    }
    memcpy(s_ring[s_head], s_cur, s_cur_len);
    s_ring[s_head][s_cur_len] = '\0';
    s_head = (s_head + 1) % kLines;
    if (s_count < kLines) {
        s_count++;
    }
    s_cur_len = 0;
    s_seq.fetch_add(1, std::memory_order_relaxed);
}

int Hook(const char* fmt, va_list args) {
    // Formatting here runs on the stack of whichever task logs, some of them small: only
    // while someone looks (on-screen log, or the admin asked for it).
    if (s_ring != nullptr && s_enabled.load(std::memory_order_relaxed)) {
        char buf[128];
        va_list copy;
        va_copy(copy, args);
        int n = vsnprintf(buf, sizeof(buf), fmt, copy);
        va_end(copy);
        if (n > 0) {
            int len = n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1;
            bool esc = false;
            portENTER_CRITICAL_SAFE(&s_mux);
            for (int i = 0; i < len; i++) {
                char c = buf[i];
                if (esc) {  // drop ANSI colour codes: ESC [ params letter
                    if (c >= '@' && c <= '~' && c != '[') esc = false;
                    continue;
                }
                if (c == '\033') { esc = true; continue; }
                if (c == '\r') continue;
                if (c == '\n') { CommitLine(); continue; }
                if (s_cur_len < kLineLen - 1) s_cur[s_cur_len++] = c;
            }
            portEXIT_CRITICAL_SAFE(&s_mux);
        }
    }
    return s_prev != nullptr ? s_prev(fmt, args) : vprintf(fmt, args);
}

}  // namespace

void Install() {
    if (s_installed) {
        return;
    }
    s_installed = true;
    s_ring = static_cast<char (*)[kLineLen]>(heap_caps_calloc(kLines, kLineLen, MALLOC_CAP_SPIRAM));
    s_prev = esp_log_set_vprintf(Hook);
}

void SetEnabled(bool enabled) {
    s_enabled.store(enabled, std::memory_order_relaxed);
}

bool Enabled() {
    return s_enabled.load(std::memory_order_relaxed);
}

uint32_t Sequence() {
    return s_seq.load(std::memory_order_relaxed);
}

std::string Snapshot(int max_lines) {
    if (s_ring == nullptr || max_lines <= 0) return "";
    if (max_lines > kLines) max_lines = kLines;
    // copy out under the lock (no allocation inside it), build the text after
    std::vector<char> scratch((size_t)max_lines * kLineLen);
    int n = 0;
    portENTER_CRITICAL_SAFE(&s_mux);
    n = s_count < max_lines ? s_count : max_lines;
    for (int i = 0; i < n; i++) {
        int idx = (s_head - n + i + kLines) % kLines;
        memcpy(&scratch[(size_t)i * kLineLen], s_ring[idx], kLineLen);
    }
    portEXIT_CRITICAL_SAFE(&s_mux);

    std::string out;
    out.reserve(n * 80);
    for (int i = 0; i < n; i++) {
        out += &scratch[(size_t)i * kLineLen];
        if (i + 1 < n) out += '\n';
    }
    return out;
}

}  // namespace log_capture
