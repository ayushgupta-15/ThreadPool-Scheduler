#pragma once

#include <string>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <cstdint>
#include <cmath>

// ============================================================
//  Terminal.h — ANSI color, progress bar, styled output
// ============================================================

namespace tpx::term {

// ── ANSI escape sequences ─────────────────────────────────────
namespace color {
    inline constexpr const char* RESET   = "\033[0m";
    inline constexpr const char* BOLD    = "\033[1m";
    inline constexpr const char* DIM     = "\033[2m";

    inline constexpr const char* RED     = "\033[91m";
    inline constexpr const char* GREEN   = "\033[92m";
    inline constexpr const char* YELLOW  = "\033[93m";
    inline constexpr const char* BLUE    = "\033[94m";
    inline constexpr const char* MAGENTA = "\033[95m";
    inline constexpr const char* CYAN    = "\033[96m";
    inline constexpr const char* WHITE   = "\033[97m";
    inline constexpr const char* GRAY    = "\033[90m";

    inline constexpr const char* BG_BLACK = "\033[40m";
} // namespace color

// ── Styled shortcuts ──────────────────────────────────────────
inline std::string ok  (const std::string& s) { return std::string(color::GREEN)  + "✔ " + s + color::RESET; }
inline std::string err (const std::string& s) { return std::string(color::RED)    + "✘ " + s + color::RESET; }
inline std::string warn(const std::string& s) { return std::string(color::YELLOW) + "⚠ " + s + color::RESET; }
inline std::string info(const std::string& s) { return std::string(color::CYAN)   + "→ " + s + color::RESET; }
inline std::string hdr (const std::string& s) {
    return std::string(color::BOLD) + color::BLUE + s + color::RESET;
}

// ── Progress bar ──────────────────────────────────────────────
inline void render_progress_bar(uint64_t done, uint64_t total, uint32_t width = 40) {
    if (total == 0) return;
    double frac = static_cast<double>(done) / static_cast<double>(total);
    frac = std::min(frac, 1.0);
    uint32_t filled = static_cast<uint32_t>(std::round(frac * width));

    std::ostringstream oss;
    oss << "\r  " << color::CYAN << "[";
    for (uint32_t i = 0; i < width; ++i) {
        if (i < filled)      oss << color::GREEN << "█";
        else if (i == filled) oss << color::YELLOW << "▓";
        else                  oss << color::GRAY << "░";
    }
    oss << color::CYAN << "] "
        << color::BOLD << color::WHITE
        << std::setw(5) << std::fixed << std::setprecision(1) << (frac * 100.0) << "%"
        << color::RESET
        << color::GRAY << "  " << done << "/" << total
        << color::RESET
        << std::flush;

    std::cout << oss.str();
}

// ── Section divider ───────────────────────────────────────────
inline void divider(const std::string& title = "", const std::string& ch = "─", int width = 60) {
    if (title.empty()) {
        std::cout << color::GRAY;
        for (int i = 0; i < width; ++i) std::cout << ch;
        std::cout << color::RESET << "\n";
    } else {
        int pad = (width - static_cast<int>(title.size()) - 2) / 2;
        std::cout << color::GRAY;
        for (int i = 0; i < pad; ++i) std::cout << ch;
        std::cout << color::RESET << color::BOLD << " " << title << " " << color::RESET << color::GRAY;
        for (int i = 0; i < pad; ++i) std::cout << ch;
        std::cout << color::RESET << "\n";
    }
}

// ── Numeric formatting helpers ────────────────────────────────
inline std::string fmt_ms(double ms) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(2) << ms << " ms";
    return o.str();
}

inline std::string fmt_throughput(double tps) {
    std::ostringstream o;
    if (tps >= 1e6)      o << std::fixed << std::setprecision(2) << tps/1e6 << " M tasks/s";
    else if (tps >= 1e3) o << std::fixed << std::setprecision(1) << tps/1e3 << " K tasks/s";
    else                 o << std::fixed << std::setprecision(0) << tps      << " tasks/s";
    return o.str();
}

inline std::string fmt_latency(double us) {
    std::ostringstream o;
    if (us >= 1000.0) o << std::fixed << std::setprecision(2) << us/1000.0 << " ms";
    else              o << std::fixed << std::setprecision(1) << us         << " μs";
    return o.str();
}

} // namespace tpx::term
