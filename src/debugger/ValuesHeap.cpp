// Rendering heap objects (Values.h): strings, arrays, classes and the handles of threads.
#include "debugger/Values.h"

#include "runtime/atomic.h"
#include "runtime/channel.h"
#include "runtime/error_trail.h"
#include "runtime/mutex.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"
#include "support/DecimalText.h"

#include <algorithm>

#pragma GCC diagnostic ignored "-Winvalid-offsetof"

namespace saqut::debugger {

namespace {

const char *const kInvalid = "<invalid memory>";
const char *const kInvalidObject = "<invalid object>";

std::string escaped(const std::string &bytes) {
    std::string result = "\"";
    for (unsigned char c : bytes) {
        if (c == '"' || c == '\\')
            result += '\\', result += static_cast<char>(c);
        else if (c == '\n')
            result += "\\n";
        else if (c == '\t')
            result += "\\t";
        else if (c < 0x20 || c == 0x7F) {
            char buffer[8];
            std::snprintf(buffer, sizeof buffer, "\\x%02x", c);
            result += buffer;
        } else
            result += static_cast<char>(c);
    }
    return result + "\"";
}

// Bytes that are not valid UTF-8 would break the text the editor receives.
std::string validUtf8(const std::string &text) {
    std::string result;
    for (size_t i = 0; i < text.size();) {
        auto byte = static_cast<unsigned char>(text[i]);
        size_t length = byte < 0x80         ? 1
                        : (byte >> 5) == 6  ? 2
                        : (byte >> 4) == 14 ? 3
                        : (byte >> 3) == 30 ? 4
                                            : 0;
        bool valid = length != 0 && i + length <= text.size();
        for (size_t k = 1; valid && k < length; ++k)
            valid = (static_cast<unsigned char>(text[i + k]) & 0xC0) == 0x80;
        if (valid) {
            result.append(text, i, length);
            i += length;
        } else {
            result += "\xEF\xBF\xBD";
            ++i;
        }
    }
    return result;
}

} // namespace

Values::Text Values::renderString(uint64_t object, size_t limit) {
    uint64_t header[4] = {}; // rc, desc, len, letters
    if (!process_.read(object, header))
        return {kInvalid};
    uint64_t length = header[2];
    if (length > (uint64_t(1) << 40))
        return {kInvalidObject};
    std::string bytes(std::min<uint64_t>(length, limit), '\0');
    if (!bytes.empty() && !process_.read(object + 32, bytes.data(), bytes.size()))
        return {kInvalid};
    std::string text = validUtf8(escaped(bytes));
    if (length > bytes.size())
        text += "… (" + std::to_string(length) + " bytes)";
    return {text, 0, 0, object, true};
}

std::optional<Variable> Values::length(const Variable &of) const {
    uint64_t header[3] = {}; // rc, desc, len
    if (of.object == 0 || !process_.read(of.object, header) || header[2] > (uint64_t(1) << 28))
        return std::nullopt;
    uint64_t count = header[2];
    if (of.isString) { // code points: every byte that is no continuation byte (runtime/letters.h)
        std::string bytes(1 << 16, '\0');
        count = 0;
        for (uint64_t at = 0; at < header[2]; at += bytes.size()) {
            size_t part = std::min<uint64_t>(bytes.size(), header[2] - at);
            if (!process_.read(of.object + 32 + at, bytes.data(), part))
                return std::nullopt;
            count += std::count_if(bytes.begin(), bytes.begin() + part,
                                   [](char byte) { return (byte & 0xC0) != 0x80; });
        }
    }
    Variable variable;
    variable.name = "length";
    variable.type = "int";
    variable.value = std::to_string(count);
    return variable;
}

Values::Text Values::renderArray(uint64_t object, const DebugType &type,
                                 const std::string &written) {
    uint64_t header[5] = {}; // rc, desc, len, cap, data
    const DebugMember *data = type.member("data");
    if (!process_.read(object, header))
        return {kInvalid};
    uint64_t length = header[2];
    if (length > header[3] || data == nullptr || data->type == nullptr)
        return {kInvalidObject};
    const DebugType *element = data->type->target;
    std::string name = written.empty() ? writtenTypeName(type.name) : written;
    if (name.size() > 2 && name.compare(name.size() - 2, 2, "[]") == 0)
        name = name.substr(0, name.size() - 2) + "[" + std::to_string(length) + "]";
    uint64_t children = length == 0 || element == nullptr
                            ? 0
                            : reference(Kind::Elements, object, element,
                                        written.empty() ? writtenTypeName(type.name) : written);
    return {name, children, length, object};
}

// The list is newest first; the text starts at the place that built the Error
// (runtime/error_trail.cpp writes `e.stack` the same way).
Values::Text Values::renderTrail(uint64_t object) {
    std::vector<std::string> places;
    while (object != 0 && places.size() <= rt::kErrorTrailLimit) {
        rt::ErrorTrail entry;
        if (!process_.read(object, &entry, sizeof entry))
            return {kInvalid};
        if (entry.skipped > 0) {
            places.push_back("... " + std::to_string(entry.skipped) + " more `?` not recorded");
        } else {
            uint64_t header[3] = {}; // rc, desc, len of the string
            auto site = reinterpret_cast<uint64_t>(entry.site);
            if (!process_.read(site, header) || header[2] > 4096)
                return {kInvalidObject};
            std::string place(header[2], '\0');
            if (!place.empty() && !process_.read(site + 32, place.data(), place.size()))
                return {kInvalid};
            places.push_back(std::move(place));
        }
        object = reinterpret_cast<uint64_t>(entry.before);
    }
    std::string text;
    for (auto place = places.rbegin(); place != places.rend(); ++place)
        text += (text.empty() ? "" : "\n") + *place;
    return {validUtf8(escaped(text))};
}

// An obj: the descriptor in its header says what it really is.
Values::Text Values::renderObject(uint64_t object, const DebugType *declared,
                                  const std::string &written, int depth) {
    uint64_t header[2] = {};
    uint32_t version = 0;
    if (object % 8 != 0 || !process_.read(object, header) || !process_.read(header[1], version) ||
        version != rt::TYPEDESC_VERSION)
        return {kInvalidObject};
    uint64_t descriptor = header[1];
    if (descriptor == reinterpret_cast<uint64_t>(information_.channelDescriptor) ||
        descriptor == reinterpret_cast<uint64_t>(information_.mutexDescriptor) ||
        descriptor == reinterpret_cast<uint64_t>(information_.atomicDescriptor) ||
        descriptor == reinterpret_cast<uint64_t>(information_.decimalAtomicDescriptor))
        return renderHandle(object, descriptor, written, depth);
    std::string real = symbols_.typeNameOfDescriptor(descriptor);
    const DebugType *type = real.empty() ? nullptr : symbols_.types().named(real);
    if (type == nullptr)
        type = declared;
    if (type == nullptr)
        return {kInvalidObject};
    // the object behind an `opt<T>` is a T
    bool optional = written.rfind("opt<", 0) == 0;
    std::string plain = optional ? written.substr(4, written.size() - 5) : written;
    std::string name = type == declared && !plain.empty() ? plain : writtenTypeName(type->name);
    uint64_t children = type->members.empty() ? 0 : reference(Kind::Members, object, type, name);
    return {summary(object, *type, name, depth), children};
}

Values::Text Values::renderDecimal(uint64_t address) {
    __int128 value = 0;
    if (!process_.read(address, &value, sizeof value))
        return {kInvalid};
    return {decimal::format(value)};
}

// A 64 bit slot of the runtime (the value of a mutex): only the written type says what it is.
Values::Text Values::renderSlot(uint64_t address, const std::string &written, int depth) {
    uint64_t word = 0;
    if (!process_.read(address, word))
        return {kInvalid};
    if (written == "bool")
        return {word != 0 ? "true" : "false"};
    if (written == "int" || written == "long" || written == "byte" || written == "uint")
        return {std::to_string(static_cast<int64_t>(word))};
    if (written == "ulong")
        return {std::to_string(word)};
    if (sources_.isEnum(written)) {
        auto member = sources_.enumMember(written, static_cast<int64_t>(word));
        return {member ? *member : std::to_string(word)};
    }
    if (word == 0)
        return {"null"};
    if (written == "decimal") // in a box of its own: the field behind the object header
        return renderDecimal(word + (compilerMutation() == 788 ? 24 : sizeof(rt::ObjHeader)));
    if (written == "string")
        return renderString(word, 1024);
    return renderObject(word, nullptr, written, depth);
}

Values::Text Values::renderHandle(uint64_t object, uint64_t descriptor, const std::string &written,
                                  int depth) {
    size_t open = written.find('<');
    std::string inner = open != std::string::npos && written.back() == '>'
                            ? written.substr(open + 1, written.size() - open - 2)
                            : "";
    if (descriptor == reinterpret_cast<uint64_t>(information_.decimalAtomicDescriptor))
        return {"atomic " + renderDecimal(object + offsetof(rt::DecimalAtomic, value)).value};
    if (descriptor == reinterpret_cast<uint64_t>(information_.atomicDescriptor)) {
        Text value =
            renderSlot(object + rt::kAtomicValueOffset, inner.empty() ? "long" : inner, depth);
        return {"atomic " + value.value};
    }
    if (descriptor == reinterpret_cast<uint64_t>(information_.mutexDescriptor)) {
        uint64_t owner = 0;
        uint8_t poisoned = 0;
        if (!process_.read(object + offsetof(rt::Mutex, owner), owner) ||
            !process_.read(object + offsetof(rt::Mutex, poisoned), poisoned))
            return {kInvalid};
        owner &= ~rt::kWaiting;
        std::string state = poisoned != 0 ? "poisoned"
                            : owner == 0  ? "unlocked"
                                          : "locked by thread " + std::to_string(owner);
        return {"mutex (" + state + ")",
                reference(Kind::MutexValue, object + offsetof(rt::Mutex, value), nullptr, inner)};
    }
    int64_t capacity = 0;
    uint8_t closed = 0;
    // std::deque<int64_t> (libstdc++): map, size, start {cur, first, last, node}, finish {...}
    uint64_t items[10] = {};
    if (!process_.read(object + offsetof(rt::Channel, capacity), capacity) ||
        !process_.read(object + offsetof(rt::Channel, closed), closed) ||
        !process_.read(object + offsetof(rt::Channel, items), items))
        return {kInvalid};
    constexpr int64_t kPerNode = 512 / sizeof(int64_t);
    int64_t length = (static_cast<int64_t>(items[9] - items[5]) / 8 - 1) * kPerNode +
                     static_cast<int64_t>(items[6] - items[7]) / 8 +
                     static_cast<int64_t>(items[4] - items[2]) / 8;
    std::string text = "channel (length " + std::to_string(length) + ", capacity " +
                       std::to_string(capacity) + (closed != 0 ? ", closed)" : ")");
    return {text};
}

} // namespace saqut::debugger
