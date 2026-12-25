// The memory of the `struct`s of `extern` blocks (DECISIONS.md K-164, docs/PLAN.md "Dilim 4").
// saQut code never sees an address of its own objects given to C: the fields are written into a
// copy in the frame of the call, and what C gives is read back into a new object. The layout is the
// compiler's: it hands over one field at a time.
#include "runtime/RuntimeFunctions.h"
#include "runtime/foreign_values.h"
#include "runtime/handle.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"

#include <cstring>

namespace saqut::rt {

namespace {

size_t widthOf(ForeignKind kind) {
    switch (kind) {
    case ForeignKind::Bool:
    case ForeignKind::Byte:
    case ForeignKind::Int8:
        return 1;
    case ForeignKind::Int16:
    case ForeignKind::Uint16:
        return 2;
    case ForeignKind::Int32:
    case ForeignKind::Uint32:
    case ForeignKind::Float32:
        return 4;
    default:
        return 8;
    }
}

uint64_t load(const void *from, size_t width) {
    uint64_t bits = 0;
    std::memcpy(&bits, from, width);
    return bits;
}

char *at(int64_t base, int64_t offset) { return reinterpret_cast<char *>(base) + offset; }

// Field `field` of a saQut object.
const char *fieldOf(const void *object, int32_t field) {
    auto *header = static_cast<const ObjHeader *>(object);
    return static_cast<const char *>(object) + header->desc->fields[field].offset;
}

// How wide saQut holds what C holds as `kind`: its own types are `bool`, `byte`, `int`, `uint`,
// `long`, `ulong` and `double`.
size_t heldWidth(ForeignKind kind) {
    switch (kind) {
    case ForeignKind::Bool:
    case ForeignKind::Byte:
        return 1;
    case ForeignKind::Int8:
    case ForeignKind::Int16:
    case ForeignKind::Uint16:
    case ForeignKind::Int32:
    case ForeignKind::Uint32:
        return 4;
    default:
        return 8;
    }
}

} // namespace

extern "C" {

// Argument `index` is a struct of `size` bytes: zeroed memory that lives until the next call of
// this thread, whose address C is given; NULL without an `object`, for the `null` of an `opt`. The
// address is kept in the cell of the argument for the way back of `out`.
int64_t rt_foreign_struct(int32_t index, int64_t size, void *object) {
    ForeignFrame &call = currentThread()->foreign;
    int64_t address = 0;
    if (object != nullptr) {
        call.structs.push_back(std::make_unique<uint64_t[]>((size + 7) / 8));
        address = reinterpret_cast<int64_t>(call.structs.back().get());
    }
    call.words[index] = static_cast<uint64_t>(address);
    call.realMask &= ~(uint64_t{1} << index);
    call.cells[index] = static_cast<uint64_t>(address);
    return address;
}

// The struct in field `field` of an object, as reference bits.
int64_t rt_foreign_inner(void *object, int32_t field) {
    return object == nullptr ? 0
                             : static_cast<int64_t>(load(fieldOf(object, field), sizeof(void *)));
}

// Field `field` of `object` into C's memory at `base + offset`. Nothing for a NULL struct.
void rt_foreign_pack(int64_t base, int64_t offset, void *object, int32_t field, int32_t kind) {
    if (base == 0 || object == nullptr)
        return;
    ForeignKind what = static_cast<ForeignKind>(kind);
    uint64_t held = load(fieldOf(object, field), heldWidth(what));
    uint64_t bits;
    if (what == ForeignKind::Float32 || what == ForeignKind::Float64) {
        bits = foreignRealBits(foreignRealFromBits(held, ForeignKind::Float64), what);
    } else {
        bool narrow =
            what == ForeignKind::Int8 || what == ForeignKind::Int16 || what == ForeignKind::Uint16;
        // the narrow C types are `int` in saQut, whose value has a sign
        int64_t value = narrow ? static_cast<int32_t>(held) : static_cast<int64_t>(held);
        bits = foreignIntegerBits(value, what);
    }
    std::memcpy(at(base, offset), &bits, widthOf(what));
}

// What C holds at `base + offset`; 0 for a NULL struct.
int64_t rt_foreign_unpack(int64_t base, int64_t offset, int32_t kind) {
    ForeignKind what = static_cast<ForeignKind>(kind);
    return base == 0 ? 0 : foreignFromBits(load(at(base, offset), widthOf(what)), what);
}

double rt_foreign_unpack_real(int64_t base, int64_t offset, int32_t kind) {
    ForeignKind what = static_cast<ForeignKind>(kind);
    return base == 0 ? 0 : foreignRealFromBits(load(at(base, offset), widthOf(what)), what);
}

// A copy of the text whose address C holds at `base + offset`, as reference bits; 0 for NULL. The
// object of a NULL struct is dropped again: its texts are empty, or `null` where they may be.
int64_t rt_foreign_unpack_text(int64_t base, int64_t offset, int32_t optional) {
    const char *text = "";
    if (base != 0)
        std::memcpy(&text, at(base, offset), sizeof text);
    else if (optional)
        text = nullptr;
    return text == nullptr ? 0 : reinterpret_cast<int64_t>(makeString(text));
}

// A `string` field, after every handle of the call is owned.
void rt_foreign_require_field(int64_t text, void *name) {
    if (text == 0) {
        setForeignPanic("the C function `" + foreignFunctionName() + "` left NULL in the field `" +
                        std::string(stringBytes(name)) +
                        "`; declare it `opt<string>` to accept that");
        foreignFail();
    }
}

// The object read from `base`, as reference bits; a NULL struct has none.
int64_t rt_foreign_keep(void *object, int64_t base) {
    if (base != 0)
        return reinterpret_cast<int64_t>(object);
    releaseReference(static_cast<ObjHeader *>(object));
    return 0;
}

} // extern "C"
} // namespace saqut::rt
