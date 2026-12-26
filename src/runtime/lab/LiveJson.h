// The pieces of a live picture (runtime/lab/LiveSnapshot.cpp): the text builder and the parts
// that have a file of their own.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

namespace saqut::rt::lab {

struct Session;

inline constexpr std::pair<const char *, uint64_t> kWindows[] = {
    {"1s", 1}, {"10s", 10}, {"60s", 60}};

// Builds the JSON text: commas and escapes are its business.
class Json {
  public:
    void open(const char *name, char bracket = '{') {
        key(name);
        text_ += bracket;
        first_ = true;
    }
    void close(char bracket = '}') {
        text_ += bracket;
        first_ = false;
    }
    void add(const char *name, uint64_t value) {
        key(name);
        text_ += std::to_string(value);
    }
    void add(const char *name, double value) {
        key(name);
        char digits[40];
        std::snprintf(digits, sizeof digits, "%.3f", value);
        text_ += digits;
    }
    void add(const char *name, bool value) {
        key(name);
        text_ += value ? "true" : "false";
    }
    void add(const char *name, const std::string &value) {
        key(name);
        quote(value);
    }
    std::string take() { return std::move(text_); }

  private:
    void key(const char *name) {
        if (!first_)
            text_ += ',';
        first_ = false;
        if (name) {
            quote(name);
            text_ += ':';
        }
    }
    void quote(const std::string &value) {
        text_ += '"';
        for (unsigned char c : value) {
            if (c == '"' || c == '\\')
                text_ += '\\';
            if (c < 0x20) {
                char code[8];
                std::snprintf(code, sizeof code, "\\u%04x", c);
                text_ += code;
            } else {
                text_ += static_cast<char>(c);
            }
        }
        text_ += '"';
    }
    std::string text_;
    bool first_ = true;
};

// "channels" and "otherChannels"; `second` since the start, `rate` ticks a millisecond.
void writeChannels(Json &out, Session &session, uint64_t second, double rate);

} // namespace saqut::rt::lab
