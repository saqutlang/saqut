// `serialize` / `deserialize` of std "serialize" (DECISIONS.md K-157): the bytes of a value of
// plain data. The compiler hands in the type as a text (compiler/emit/SerializeSchema.h); the
// layout in memory comes from the TypeDesc tables. Both directions are loops with their own stack.
//
// FORMAT (all numbers little endian)
//   "sQs1"            4 bytes
//   type digest       8 bytes: FNV-1a 64 of the type text (field names, their order and types, enum
//                     value names and numbers; struct and enum names are not part of it)
//   value
// A value, by its type:
//   bool              1 byte, 0 or 1
//   byte              1 byte
//   int, uint         4 bytes          long, ulong, double   8 bytes (the bits as they are)
//   decimal           16 bytes         enum                  4 bytes, one of the declared numbers
//   string            length, then the bytes (not checked for UTF-8: a string carries any bytes)
//   struct, array     a reference: 1 = a new object follows, k + 2 = object number k again
//                     (objects are numbered from 0 in the order their content begins)
//   struct content    the fields, in declaration order
//   array content     count, then the elements
//   opt<struct>, opt<array>   a reference, where 0 = null
//   opt<other>        1 byte 0 = null, or 1 and the value
// Lengths, counts and references are unsigned LEB128.
//
// SAFETY: the reader walks the whole input first without allocating; only data that passed is
// built. So a refused input leaves nothing behind, and no count allocates more than the bytes that
// really follow it can fill.
#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <bit>
#include <cstdint>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace saqut::rt {
namespace {

static_assert(std::endian::native == std::endian::little, "the format is written as memory is");

constexpr std::string_view kMagic = "sQs1";
constexpr uint64_t kNewObject = 1, kFirstBackReference = 2;

// ---- the type text

struct SchemaNode {
    char kind = 0;                // b y i u l m f d s: scalars and string; [ ? { <
    uint32_t child = 0;           // [ ?
    std::vector<uint32_t> fields; // {
    std::vector<int32_t> values;  // <
};

// The text comes from the compiler, it is trusted.
class Schema {
  public:
    explicit Schema(std::string_view text) : text_(text) {
        std::vector<Open> open;
        for (;;) {
            uint32_t done = 0;
            char c = text_[at_++];
            if (c == '[' || c == '?') {
                open.push_back({c, 0});
                continue;
            }
            if (c == '{') {
                uint32_t node = add(c);
                structs_.push_back(node);
                open.push_back({c, node});
                if (!startField())
                    done = close(open);
                else
                    continue;
            } else if (c == '@') {
                size_t number = 0;
                while (text_[at_] != ';')
                    number = number * 10 + static_cast<size_t>(text_[at_++] - '0');
                ++at_;
                done = structs_[number];
            } else if (c == '<') {
                done = readEnum();
            } else {
                done = intern(c, 0);
            }
            // `done` is a finished type: hand it to what waits for it
            for (;;) {
                if (open.empty()) {
                    root_ = done;
                    return;
                }
                Open &top = open.back();
                if (top.kind != '{') {
                    char kind = top.kind;
                    open.pop_back();
                    done = intern(kind, done);
                    continue;
                }
                nodes_[top.node].fields.push_back(done);
                ++at_; // ','
                if (startField())
                    break;
                done = close(open);
            }
        }
    }

    const SchemaNode &operator[](uint32_t index) const { return nodes_[index]; }
    uint32_t root() const { return root_; }

  private:
    struct Open {
        char kind;
        uint32_t node;
    };
    uint32_t add(char kind) {
        nodes_.push_back({});
        nodes_.back().kind = kind;
        return static_cast<uint32_t>(nodes_.size() - 1);
    }
    // Skips `name:`; false at the closing `}`.
    bool startField() {
        if (text_[at_] == '}')
            return false;
        at_ = text_.find(':', at_) + 1;
        return true;
    }
    uint32_t close(std::vector<Open> &open) {
        ++at_; // '}'
        uint32_t node = open.back().node;
        open.pop_back();
        return node;
    }
    // One node per type, so that equal types have equal numbers.
    uint32_t intern(char kind, uint32_t child) {
        auto [found, inserted] = interned_.try_emplace({kind, std::to_string(child)}, 0);
        if (inserted) {
            found->second = add(kind);
            nodes_[found->second].child = child;
        }
        return found->second;
    }
    uint32_t readEnum() {
        size_t begin = at_;
        std::vector<int32_t> values;
        while (text_[at_] != '>') {
            at_ = text_.find('=', at_) + 1;
            size_t end = text_.find(',', at_);
            values.push_back(
                static_cast<int32_t>(std::stol(std::string(text_.substr(at_, end - at_)))));
            at_ = end + 1;
        }
        std::string key(text_.substr(begin, at_ - begin));
        ++at_;
        auto [found, inserted] = interned_.try_emplace({'<', key}, 0);
        if (inserted) {
            found->second = add('<');
            nodes_[found->second].values = std::move(values);
        }
        return found->second;
    }

    std::string_view text_;
    size_t at_ = 0;
    uint32_t root_ = 0;
    std::vector<SchemaNode> nodes_;
    std::vector<uint32_t> structs_;
    std::map<std::pair<char, std::string>, uint32_t> interned_;
};

uint64_t digestOf(std::string_view text) {
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (char c : text)
        hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3ULL;
    return hash;
}

// The bytes of a scalar in the data and in memory; 0 for everything else.
size_t scalarSize(char kind) {
    switch (kind) {
    case 'b':
    case 'y':
        return 1;
    case 'i':
    case 'u':
    case '<':
        return 4;
    case 'l':
    case 'm':
    case 'f':
        return 8;
    case 'd':
        return 16;
    default:
        return 0;
    }
}

// An opt of these is the pointer itself; of anything else it is a {has, value} struct in place.
bool isPointerOpt(const Schema &schema, const SchemaNode &node) {
    char inner = schema[node.child].kind;
    return inner == 's' || inner == '[' || inner == '{';
}

ObjHeader *&pointerAt(char *slot) { return *reinterpret_cast<ObjHeader **>(slot); }

// A struct or array whose content is being written or read; `next` is the field or element.
struct Cursor {
    uint32_t node;
    uint32_t next;
    uint32_t count;
    ObjHeader *object; // null while the input is only checked
};

// ---- writing

class Writer {
  public:
    Writer(const Schema &schema) : schema_(schema) {}
    std::string out;

    void value(uint32_t node, char *slot, const TypeDesc *target) {
        start(node, slot, target);
        while (!cursors_.empty()) {
            Cursor &top = cursors_.back();
            if (top.next == top.count) {
                cursors_.pop_back();
                continue;
            }
            uint32_t index = top.next++;
            const SchemaNode &type = schema_[top.node];
            const TypeDesc *desc = top.object->desc;
            if (type.kind == '{') {
                const FieldDesc &field = desc->fields[index];
                start(type.fields[index], reinterpret_cast<char *>(top.object) + field.offset,
                      field.type);
            } else {
                auto *array = reinterpret_cast<ArrayHeader *>(top.object);
                start(type.child, static_cast<char *>(array->data) + index * desc->elemSize,
                      desc->elem);
            }
        }
    }

  private:
    void number(uint64_t n) {
        while (n >= 128) {
            out.push_back(static_cast<char>(n | 128));
            n >>= 7;
        }
        out.push_back(static_cast<char>(n));
    }
    void text(const ObjHeader *string) {
        std::string_view bytes = stringBytes(string);
        number(bytes.size());
        out.append(bytes);
    }
    // Writes what stands at `slot`; a struct or array only opens a cursor.
    void start(uint32_t node, char *slot, const TypeDesc *target) {
        for (;;) {
            const SchemaNode &type = schema_[node];
            if (size_t size = scalarSize(type.kind)) {
                out.append(slot, size);
                return;
            }
            if (type.kind == 's') {
                text(pointerAt(slot));
                return;
            }
            if (type.kind != '?') {
                reference(node, pointerAt(slot));
                return;
            }
            if (isPointerOpt(schema_, type)) {
                ObjHeader *object = pointerAt(slot);
                if (schema_[type.child].kind == 's') {
                    out.push_back(object ? 1 : 0);
                    if (object)
                        text(object);
                } else if (object) {
                    reference(type.child, object);
                } else {
                    number(0);
                }
                return;
            }
            bool has = slot[target->fields[0].offset] != 0;
            out.push_back(has ? 1 : 0);
            if (!has)
                return;
            node = type.child;
            slot += target->fields[1].offset;
            target = target->fields[1].type;
        }
    }
    // A shared object is written once. Only an object with more than one reference can be met
    // twice; nothing is written into it (a frozen one may be read by another thread).
    void reference(uint32_t node, ObjHeader *object) {
        int64_t count = object->rc;
        // mutation 973: a shared object is written again (a cycle never ends)
        if ((count < 0 || (count & RC_COUNT_MASK) > 1) && compilerMutation() != 973) {
            auto [found, inserted] = numbers_.try_emplace(object, objects_);
            if (!inserted) {
                number(found->second + kFirstBackReference);
                return;
            }
        }
        ++objects_;
        number(kNewObject);
        const SchemaNode &type = schema_[node];
        if (type.kind == '{') {
            cursors_.push_back({node, 0, static_cast<uint32_t>(type.fields.size()), object});
            return;
        }
        auto *array = reinterpret_cast<ArrayHeader *>(object);
        auto length = static_cast<uint64_t>(array->len);
        number(length);
        if (size_t size = scalarSize(schema_[type.child].kind)) {
            if (length)
                out.append(static_cast<const char *>(array->data), length * size);
            return;
        }
        cursors_.push_back({node, 0, static_cast<uint32_t>(length), object});
    }

    const Schema &schema_;
    std::vector<Cursor> cursors_;
    std::unordered_map<const ObjHeader *, uint64_t> numbers_;
    uint64_t objects_ = 0;
};

// ---- reading

// Reads one value. With `build` false nothing is allocated and `slot` is not used; the input has
// passed such a round before a building one, which therefore cannot fail.
class Reader {
  public:
    Reader(const Schema &schema, std::string_view data, bool build)
        : schema_(schema), data_(data), build_(build) {}

    // The reason the input is refused; empty: it is accepted.
    std::string read(char *slot, const TypeDesc *target) {
        start(schema_.root(), slot, target);
        while (error_.empty() && !cursors_.empty())
            step();
        if (error_.empty() && at_ != data_.size() &&
            compilerMutation() != 974) // mutation 974: trailing bytes are accepted
            fail(std::to_string(data_.size() - at_) + " byte(s) left after the value");
        return error_;
    }
    size_t at_ = 0;

  private:
    void fail(const std::string &what) {
        if (error_.empty())
            error_ = what + " at byte " + std::to_string(at_);
    }
    const char *take(size_t size) {
        if (size > data_.size() - at_) {
            fail("the data ends too early");
            return nullptr;
        }
        const char *bytes = data_.data() + at_;
        at_ += size;
        return bytes;
    }
    uint64_t number() {
        uint64_t result = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            const char *byte = take(1);
            if (!byte)
                return 0;
            auto value = static_cast<unsigned char>(*byte);
            result |= static_cast<uint64_t>(value & 127) << shift;
            if (value < 128)
                return result;
        }
        fail("a number is too long");
        return 0;
    }
    // A count of things that take at least `each` bytes of the data.
    uint64_t length(size_t each) {
        uint64_t n = number();
        // mutation 1010: a length is not checked against the data
        if (compilerMutation() != 1010 && (n > (data_.size() - at_) / each || n > INT32_MAX)) {
            fail("a length is larger than the rest of the data");
            return 0;
        }
        return n;
    }
    bool flag() {
        const char *byte = take(1);
        if (byte && static_cast<unsigned char>(*byte) > 1 &&
            compilerMutation() != 1011) // mutation 1011: any byte is a bool
            fail("a null mark is neither 0 nor 1");
        return byte && *byte != 0;
    }
    // Checks `count` scalars lying at `bytes`.
    void checkScalars(const SchemaNode &type, const char *bytes, uint64_t count) {
        if (type.kind == 'b') {
            for (uint64_t i = 0; i < count; ++i)
                if (static_cast<unsigned char>(bytes[i]) > 1 && compilerMutation() != 1011)
                    return fail("a bool is neither 0 nor 1");
        } else if (type.kind == '<' && compilerMutation() != 1012) { // mutation 1012: any enum value
            for (uint64_t i = 0; i < count; ++i) {
                int32_t value;
                std::memcpy(&value, bytes + i * 4, 4);
                bool known = false;
                for (int32_t declared : type.values)
                    known = known || declared == value;
                if (!known)
                    return fail("unknown enum value " + std::to_string(value));
            }
        }
    }
    void text(char *slot) {
        uint64_t n = length(1);
        const char *bytes = take(n);
        if (build_ && bytes)
            pointerAt(slot) = static_cast<ObjHeader *>(makeString({bytes, n}));
    }
    void start(uint32_t node, char *slot, const TypeDesc *target) {
        for (;;) {
            if (!error_.empty())
                return;
            const SchemaNode &type = schema_[node];
            if (size_t size = scalarSize(type.kind)) {
                const char *bytes = take(size);
                if (bytes)
                    checkScalars(type, bytes, 1);
                if (build_)
                    std::memcpy(slot, bytes, size);
                return;
            }
            if (type.kind == 's')
                return text(slot);
            if (type.kind != '?')
                return reference(node, slot, target, false);
            if (isPointerOpt(schema_, type)) {
                if (schema_[type.child].kind != 's')
                    return reference(type.child, slot, target, true);
                if (flag())
                    text(slot);
                return;
            }
            if (!flag())
                return; // the slot is zero: null
            node = type.child;
            if (build_) {
                slot[target->fields[0].offset] = 1;
                slot += target->fields[1].offset;
                target = target->fields[1].type;
            }
        }
    }
    void reference(uint32_t node, char *slot, const TypeDesc *target, bool nullable) {
        uint64_t mark = number();
        if (!error_.empty())
            return;
        if (mark == 0) {
            if (!nullable)
                fail("null where a value is needed");
            return;
        }
        if (mark >= kFirstBackReference) {
            uint64_t index = mark - kFirstBackReference;
            // mutation 1013: a reference to an object of another type is accepted
            if (index >= types_.size() || (types_[index] != node && compilerMutation() != 1013))
                return fail("a reference to an object that is not there");
            if (build_) {
                ObjHeader *object = objects_[index];
                object->rc += 1;
                pointerAt(slot) = object;
            }
            return;
        }
        types_.push_back(node);
        const SchemaNode &type = schema_[node];
        ObjHeader *object = nullptr;
        if (type.kind == '{') {
            if (build_) {
                object = static_cast<ObjHeader *>(rt_new(target, target->size));
                std::memset(reinterpret_cast<char *>(object) + sizeof(ObjHeader), 0,
                            static_cast<size_t>(target->size) - sizeof(ObjHeader));
                pointerAt(slot) = object;
                objects_.push_back(object);
            }
            cursors_.push_back({node, 0, static_cast<uint32_t>(type.fields.size()), object});
            return;
        }
        const SchemaNode &element = schema_[type.child];
        size_t size = scalarSize(element.kind);
        uint64_t count = length(size ? size : 1);
        if (!error_.empty())
            return;
        const char *bytes = size ? take(count * size) : nullptr;
        if (size && !bytes)
            return;
        if (size)
            checkScalars(element, bytes, count);
        if (build_) {
            object = static_cast<ObjHeader *>(rt_array_new(target, static_cast<int64_t>(count)));
            auto *array = reinterpret_cast<ArrayHeader *>(object);
            array->len = static_cast<int64_t>(count);
            if (count && size)
                std::memcpy(array->data, bytes, count * size);
            else if (count)
                std::memset(array->data, 0, count * static_cast<size_t>(target->elemSize));
            pointerAt(slot) = object;
            objects_.push_back(object);
        }
        if (!size)
            cursors_.push_back({node, 0, static_cast<uint32_t>(count), object});
    }
    void step() {
        Cursor &top = cursors_.back();
        if (top.next == top.count) {
            cursors_.pop_back();
            return;
        }
        uint32_t index = top.next++;
        const SchemaNode &type = schema_[top.node];
        char *slot = nullptr;
        const TypeDesc *target = nullptr;
        uint32_t child = type.kind == '{' ? type.fields[index] : type.child;
        if (build_ && type.kind == '{') {
            const FieldDesc &field = top.object->desc->fields[index];
            slot = reinterpret_cast<char *>(top.object) + field.offset;
            target = field.type;
        } else if (build_) {
            auto *array = reinterpret_cast<ArrayHeader *>(top.object);
            slot = static_cast<char *>(array->data) + index * array->desc->elemSize;
            target = array->desc->elem;
        }
        start(child, slot, target);
    }

    const Schema &schema_;
    std::string_view data_;
    bool build_;
    std::string error_;
    std::vector<Cursor> cursors_;
    std::vector<uint32_t> types_;      // of object number i
    std::vector<ObjHeader *> objects_; // building round only
};

// The one element of a `T[]`: the slot of the value and the descriptor of what it points to.
char *valueSlot(ArrayHeader *box) { return static_cast<char *>(box->data); }

std::string readInto(ArrayHeader *box, std::string_view data, std::string_view typeText) {
    if (data.size() < kMagic.size() + 8 || data.substr(0, kMagic.size()) != kMagic)
        return "this is not serialized data";
    uint64_t digest;
    std::memcpy(&digest, data.data() + kMagic.size(), 8);
    // mutation 1014: data of another type is read
    if (digest != digestOf(typeText) && compilerMutation() != 1014)
        return "the data was written from another type";
    Schema schema(typeText);
    std::string_view body = data.substr(kMagic.size() + 8);
    Reader check(schema, body, false);
    std::string error = check.read(nullptr, nullptr);
    if (!error.empty())
        return error;
    rt_array_reserve(box, 1);
    std::memset(box->data, 0, static_cast<size_t>(box->desc->elemSize));
    box->len = 1; // everything built hangs from here at once
    Reader(schema, body, true).read(valueSlot(box), box->desc->elem);
    return "";
}

void writeBytes(ArrayHeader *values, ArrayHeader *bytes, std::string_view type) {
    Schema schema(type);
    Writer writer(schema);
    writer.out = kMagic;
    uint64_t digest = digestOf(type);
    writer.out.append(reinterpret_cast<const char *>(&digest), 8);
    writer.value(schema.root(), valueSlot(values), values->desc->elem);
    if (writer.out.size() > static_cast<size_t>(INT32_MAX)) // the longest array
        rt_panic(PANIC_OOM, nullptr, 0, 0);
    rt_array_reserve(bytes, static_cast<int64_t>(writer.out.size()));
    std::memcpy(bytes->data, writer.out.data(), writer.out.size());
    bytes->len = static_cast<int64_t>(writer.out.size());
}

} // namespace

extern "C" {

using namespace saqut::rt;

// Appends to the empty `byte[]` `out` the bytes of the one element of `box`.
void rt_serialize_write(void *box, void *out, const void *typeText) {
    stackHeadroom();
    try {
        writeBytes(static_cast<ArrayHeader *>(box), static_cast<ArrayHeader *>(out),
                   stringBytes(typeText));
    } catch (const std::bad_alloc &) {
        rt_panic(PANIC_OOM, nullptr, 0, 0);
    }
}

// Reads `data` into the empty `box`; "" and one element, or the reason and nothing.
void *rt_serialize_read(void *box, void *data, const void *typeText) {
    stackHeadroom();
    auto *bytes = static_cast<ArrayHeader *>(data);
    std::string error;
    try {
        error = readInto(static_cast<ArrayHeader *>(box),
                         {static_cast<const char *>(bytes->data), static_cast<size_t>(bytes->len)},
                         stringBytes(typeText));
    } catch (const std::bad_alloc &) {
        error = "out of memory";
    }
    return makeString(error);
}

} // extern "C"
} // namespace saqut::rt
