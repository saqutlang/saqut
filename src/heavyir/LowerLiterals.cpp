#include "heavyir/LowerLiterals.h"
#include "runtime/letters.h"
#include "runtime/rt.h"

namespace saqut::hir::lowering {

L::Value *LiteralPool::constant(const Value *v) {
    switch (v->vkind) {
    case ValueKind::ConstInt:
        return out_.constInt(layout_.ty(v->type), static_cast<const ConstInt *>(v)->value);
    case ValueKind::ConstDec:
        return out_.constDecRaw(static_cast<const ConstDec *>(v)->raw);
    case ValueKind::ConstFloat:
        return out_.constFloat(layout_.ty(v->type), static_cast<const ConstFloat *>(v)->value);
    case ValueKind::ConstBool:
        return out_.constBool(static_cast<const ConstBool *>(v)->value);
    case ValueKind::ConstNull:
        return out_.constNull();
    case ValueKind::ConstZero:
        return out_.constZero(layout_.ty(v->type));
    case ValueKind::ConstStr:
        return stringConst(static_cast<const ConstStr *>(v)->text);
    default:
        return nullptr;
    }
}

// What follows the bytes of a literal: the zero tail and, for a long text that is not ASCII, the
// letter table (runtime/letters.h). A literal is read-only, so the runtime cannot add it later.
static std::string literalTail(const std::string &text, int64_t letters) {
    auto length = static_cast<int64_t>(text.size());
    std::string tail(rt::kStringTailBytes, '\0');
    int64_t table = rt::letterTableBytes(length);
    if (table == 0 || letters == length)
        return tail;
    tail[rt::kLetterTableFlag] = 1;
    tail.resize(static_cast<size_t>(rt::kStringTailBytes + table));
    rt::writeLetterTable(reinterpret_cast<const unsigned char *>(text.data()), length,
                         reinterpret_cast<unsigned char *>(&tail[rt::kStringTailBytes]));
    return tail;
}

// Immortal string literal: { rc = -1, desc = rt_desc_string, len, letters, bytes } a read-only
// global
L::Value *LiteralPool::stringConst(const std::string &s) {
    auto length = static_cast<int64_t>(s.size());
    int64_t letters =
        rt::countLetterStarts(reinterpret_cast<const unsigned char *>(s.data()), length);
    std::string bytes = s + literalTail(s, letters);
    auto *t = lt_.structTy({lt_.i64(), lt_.ptr(), lt_.i64(), lt_.i64(),
                            lt_.arrayTy(lt_.i8(), bytes.size())});
    auto *g = out_.addGlobal("str." + std::to_string(++strN_), t, true);
    g->elems = {out_.constInt(lt_.i64(), (L::u128)(__int128)rt::RT_IMMORTAL),
                runtime_.rtDescString_, out_.constInt(lt_.i64(), s.size()),
                out_.constInt(lt_.i64(), letters), out_.constBytes(bytes)};
    return g;
}

L::Value *LiteralPool::fileName(unsigned file) {
    if (!file || file > hm_.files.size())
        return b_.null();
    auto &g = fileStr_[file];
    if (!g)
        g = out_.addString("file." + std::to_string(file), hm_.files[file - 1], true);
    return g;
}

L::Value *LiteralPool::i32k(uint32_t v) { return out_.constInt(lt_.i32(), v); }
L::Value *LiteralPool::i64k(int64_t v) { return out_.constInt(lt_.i64(), (L::u128)(__int128)v); }

} // namespace saqut::hir::lowering
