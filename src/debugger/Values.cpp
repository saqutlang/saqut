// Rendering values (Values.h): scalars, pointers, structures and children.
#include "debugger/Values.h"
#include "support/CompilerMutation.h"
#include "support/DecimalText.h"

#include "runtime/rt.h"

#include <algorithm>
#include <charconv>
#include <cstring>

namespace saqut::debugger {

namespace {

constexpr size_t kSummaryLimit = 200;
constexpr size_t kStringLimit = 1024;
constexpr uint64_t kChildLimit = 100000;
const char *const kInvalid = "<invalid memory>";

bool startsWith(const std::string &text, const char *prefix) { return text.rfind(prefix, 0) == 0; }

std::string hexadecimal(uint64_t value) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "0x%llx", static_cast<unsigned long long>(value));
    return buffer;
}

} // namespace

uint64_t Values::reference(Kind kind, uint64_t address, const DebugType *type,
                           std::string written) {
    references_.push_back({kind, address, type, std::move(written)});
    return references_.size();
}

bool Values::isNullPointer(const ValueSource &source) const {
    uint64_t pointer = 1;
    return source.type != nullptr && source.type->kind == DebugType::Kind::Pointer &&
           process_.read(source.address, pointer) && pointer == 0;
}

Variable Values::describe(const std::string &name, const ValueSource &source) {
    Text text = render(source, 0);
    Variable variable;
    variable.name = name;
    variable.type = !source.written.empty() || source.type == nullptr
                        ? source.written
                        : writtenTypeName(source.type->name);
    if (variable.type == "ErrorTrail") // the source calls it a `string`
        variable.type = "string";
    variable.value = std::move(text.value);
    variable.children = text.children;
    variable.indexedCount = text.indexed;
    variable.object = text.object;
    variable.isString = text.isString;
    return variable;
}

Values::Text Values::render(const ValueSource &source, int depth) {
    if (source.type == nullptr)
        return renderSlot(source.address, source.written, depth);
    switch (source.type->kind) {
    case DebugType::Kind::Pointer:
        return renderPointer(source, depth);
    case DebugType::Kind::Structure:
        return renderStructure(source, depth);
    default:
        return renderScalar(source);
    }
}

Values::Text Values::renderScalar(const ValueSource &source) {
    const DebugType &type = *source.type;
    if (type.name == "dec" && type.size == 16) {
        return renderDecimal(source.address);
    }
    uint64_t raw = 0;
    size_t size = std::min<uint64_t>(type.size, 8);
    if (size == 0 || !process_.read(source.address, &raw, size))
        return {kInvalid};
    if (type.kind == DebugType::Kind::Bool)
        return {raw != 0 ? "true" : "false"};
    if (type.kind == DebugType::Kind::Float) {
        double value = 0;
        std::memcpy(&value, &raw, sizeof value);
        char buffer[64];
        auto end = std::to_chars(buffer, buffer + sizeof buffer, value).ptr;
        return {std::string(buffer, end)};
    }
    if (type.kind != DebugType::Kind::Signed && type.kind != DebugType::Kind::Unsigned)
        return {hexadecimal(raw)};
    int64_t value = static_cast<int64_t>(raw);
    if (type.kind == DebugType::Kind::Signed && size < 8) {
        unsigned shift = 64 - 8 * size;
        value = static_cast<int64_t>(raw << shift) >> shift;
    }
    if (sources_.isEnum(source.written)) {
        auto member = sources_.enumMember(source.written, value);
        return {member ? *member : source.written + "(" + std::to_string(value) + ")"};
    }
    return {type.kind == DebugType::Kind::Unsigned ? std::to_string(raw) : std::to_string(value)};
}

Values::Text Values::renderPointer(const ValueSource &source, int depth) {
    uint64_t pointer = 0;
    if (!process_.read(source.address, pointer))
        return {kInvalid};
    if (pointer == 0)
        return {"null"};
    const DebugType *target = source.type->target;
    if (target == nullptr)
        return {hexadecimal(pointer)};
    if (target->kind != DebugType::Kind::Structure) // a stack reference
        return render({pointer, target, source.written}, depth);
    if (target->name == "string")
        return renderString(pointer, depth == 0 ? kStringLimit : 64);
    // mutation 1111: the `stack` of an Error shows as the structure that holds it
    if (target->name == "ErrorTrail" && compilerMutation() != 1111)
        return renderTrail(pointer);
    if (startsWith(target->name, "array<"))
        return renderArray(pointer, *target, source.written);
    return renderObject(pointer, target, source.written, depth);
}

// Structures that are values in place: `opt<T>`, `Result<T>`, bound functions.
Values::Text Values::renderStructure(const ValueSource &source, int depth) {
    const DebugType &type = *source.type;
    auto part = [&](const DebugMember &member, const std::string &written) {
        return render({source.address + member.offset, member.type, written}, depth);
    };
    const std::string &written = source.written;
    std::string inner;
    size_t open = written.find('<');
    if (open != std::string::npos && written.back() == '>')
        inner = written.substr(open + 1, written.size() - open - 2);
    if (startsWith(type.name, "opt<") && type.member("has") && type.member("value")) {
        uint8_t has = 0;
        if (!process_.read(source.address + type.member("has")->offset, has))
            return {kInvalid};
        // mutation 289: an empty `opt` shows its slot
        return has != 0 || compilerMutation() == 289 ? part(*type.member("value"), inner)
                                                     : Text{"null"};
    }
    if (startsWith(type.name, "Result<") && type.member("value") && type.member("error")) {
        uint64_t error = 0;
        if (!process_.read(source.address + type.member("error")->offset, error))
            return {kInvalid};
        if (error != 0) {
            return part(*type.member("error"), "Error");
        }
        const DebugMember &value = *type.member("value");
        if (value.type != nullptr && startsWith(value.type->name, "opt<")) {
            const DebugMember *held = value.type->member("value");
            if (held != nullptr)
                return render({source.address + value.offset + held->offset, held->type, inner},
                              depth);
        }
        return part(value, inner);
    }
    if (startsWith(type.name, "bound(") && type.member("fn")) {
        uint64_t code = 0;
        process_.read(source.address + type.member("fn")->offset, code);
        const Function *function = symbols_.functionAt(code);
        if (function == nullptr)
            return {"lambda"};
        return {function->name + " (" + symbols_.path(function->file) + ":" +
                std::to_string(function->line) + ")"};
    }
    uint64_t children =
        type.members.empty() ? 0 : reference(Kind::Members, source.address, &type, written);
    return {summary(source.address, type, writtenTypeName(type.name), depth), children};
}

std::string Values::summary(uint64_t address, const DebugType &type, const std::string &written,
                            int depth) {
    if (depth > 0)
        return written + " {…}";
    std::string text = written + " {";
    for (const DebugMember &member : type.members) {
        if (text.size() > kSummaryLimit) {
            text += "…";
            break;
        }
        if (&member != &type.members.front())
            text += ", ";
        std::string field = sources_.fieldType(written, member.name);
        text += member.name + " = " +
                render({address + member.offset, member.type, field}, depth + 1).value;
    }
    return text + "}";
}

std::vector<Variable> Values::children(uint64_t id, uint64_t first, uint64_t count) {
    std::vector<Variable> result;
    if (id == 0 || id > references_.size())
        return result;
    Reference source = references_[id - 1]; // by value: rendering adds references
    if (count == 0 || count > kChildLimit)
        count = kChildLimit;
    if (source.kind == Kind::MutexValue) {
        result.push_back(describe("value", {source.address, nullptr, source.written}));
    } else if (source.kind == Kind::Members) {
        for (uint64_t i = first; i < source.type->members.size() && result.size() < count; ++i) {
            const DebugMember &member = source.type->members[i];
            std::string field = sources_.fieldType(source.written, member.name);
            result.push_back(
                describe(member.name, {source.address + member.offset, member.type, field}));
        }
    } else {
        uint64_t header[5] = {};
        if (!process_.read(source.address, header))
            return result;
        uint64_t length = header[2], data = header[4];
        uint64_t size = source.type != nullptr ? source.type->size : 8;
        std::string element =
            source.written.size() > 2 &&
                    source.written.compare(source.written.size() - 2, 2, "[]") == 0
                ? source.written.substr(0, source.written.size() - 2)
                : "";
        for (uint64_t i = first; i < length && result.size() < count; ++i)
            result.push_back(
                describe("[" + std::to_string(i) + "]", {data + i * size, source.type, element}));
    }
    return result;
}

} // namespace saqut::debugger
