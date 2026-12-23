#include "heavyir/LowerLiterals.h"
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

// The letters of a text: every byte that is not a continuation byte (10xxxxxx) starts one; the
// same definition as the std `letterCount`, also for invalid UTF-8.
static int64_t letterCountOf(const std::string &s) {
    int64_t count = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80)
            ++count;
    return count;
}

// Immortal string literal: { rc = -1, desc = rt_desc_string, len, letters, bytes } a read-only
// global
L::Value *LiteralPool::stringConst(const std::string &s) {
    auto *t = lt_.structTy(
        {lt_.i64(), lt_.ptr(), lt_.i64(), lt_.i64(),
         lt_.arrayTy(lt_.i8(), s.size() + rt::kStringTailBytes)}); // + NUL and 3 more zeros
    auto *g = out_.addGlobal("str." + std::to_string(++strN_), t, true);
    g->elems = {out_.constInt(lt_.i64(), (L::u128)(__int128)rt::RT_IMMORTAL),
                runtime_.rtDescString_, out_.constInt(lt_.i64(), s.size()),
                out_.constInt(lt_.i64(), letterCountOf(s)),
                out_.constBytes(s + std::string(rt::kStringTailBytes, '\0'))};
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
