// See SerializeSchema.h.
#include "compiler/emit/SerializeSchema.h"

#include "compiler/ProgramInfo.h"

#include <unordered_map>

namespace saqut::compiler::emit {

namespace {

struct Writer {
    std::string text;
    std::unordered_map<const void *, size_t> structs; // -> its number in the text

    void add(Ty type) {
        type = type.unshared();
        switch (type.kind()) {
        case TyKind::Bool:
            text += 'b';
            break;
        case TyKind::Byte:
            text += 'y';
            break;
        case TyKind::Int:
            text += 'i';
            break;
        case TyKind::Uint:
            text += 'u';
            break;
        case TyKind::Long:
            text += 'l';
            break;
        case TyKind::Ulong:
            text += 'm';
            break;
        case TyKind::Double:
            text += 'f';
            break;
        case TyKind::Decimal:
            text += 'd';
            break;
        case TyKind::String:
            text += 's';
            break;
        case TyKind::Array:
            text += '[';
            add(type.element());
            break;
        case TyKind::Optional:
            text += '?';
            add(type.element());
            break;
        case TyKind::Enum:
            text += '<';
            for (const EnumMember &member : type.enumInfo()->members)
                text += member.name + "=" + std::to_string(member.value) + ",";
            text += '>';
            break;
        default:
            addStruct(type);
        }
    }

    void addStruct(Ty type) {
        auto [found, inserted] = structs.try_emplace(type.data(), structs.size());
        if (!inserted) {
            text += "@" + std::to_string(found->second) + ";";
            return;
        }
        text += '{';
        TypeBindings bindings = bindingsOf(type);
        for (const FieldInfo &field : type.structInfo()->fields) {
            text += field.name + ":";
            add(substitute(field.type, bindings));
            text += ',';
        }
        text += '}';
    }
};

} // namespace

std::string serializeSchema(Ty type) {
    Writer writer;
    writer.add(type);
    return writer.text;
}

} // namespace saqut::compiler::emit
