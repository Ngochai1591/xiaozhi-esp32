#include "log_capture.h"

#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace log_capture {
namespace {

constexpr int kLines = 60;
constexpr int kLineLen = 112;

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
char s_ring[kLines][kLineLen];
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
    if (s_enabled.load(std::memory_order_relaxed)) {
        char buf[128];  // small: this runs on the stack of whichever task logs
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
    s_prev = esp_log_set_vprintf(Hook);
}

void SetEnabled(bool enabled) {
    s_enabled.store(enabled, std::memory_order_relaxed);
}

uint32_t Sequence() {
    return s_seq.load(std::memory_order_relaxed);
}

std::string Snapshot(int max_lines) {
    static char scratch[kLines][kLineLen];  // only the LVGL task calls this
    int n = 0;
    portENTER_CRITICAL_SAFE(&s_mux);
    n = s_count < max_lines ? s_count : max_lines;
    for (int i = 0; i < n; i++) {
        int idx = (s_head - n + i + kLines) % kLines;
        memcpy(scratch[i], s_ring[idx], kLineLen);
    }
    portEXIT_CRITICAL_SAFE(&s_mux);

    std::string out;
    out.reserve(n * 64);
    for (int i = 0; i < n; i++) {
        out += scratch[i];
        if (i + 1 < n) out += '\n';
    }
    return out;
}

}  // namespace log_capture
