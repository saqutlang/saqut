// .lir printer. Writes every instruction type explicitly; nothing is left to inference.
//
//   file #1 "src/main.sqt"
//
//   func i64 @f(i64 %n) @1:3:1 {
//     var i64 $acc = 0
//     %c = sge i64 $acc, %n      @1:4:5
//     br %c ? done : body
//     body {
//       $acc = add i64 $acc, 1
//       br done
//     }
//     done {
//       ret i64 $acc
//     }
//   }

#include "lightir/IR.h"

#include <cstdio>
#include <unordered_map>
#include <unordered_set>

namespace saqut::lir {

namespace {

std::string escapeBytes(const std::vector<uint8_t> &b) {
    std::string s = "\"";
    for (uint8_t c : b) {
        if (c >= 32 && c < 127 && c != '"' && c != '\\') s += (char)c;
        else {
            char buf[5];
            std::snprintf(buf, sizeof buf, "\\%02X", c);
            s += buf;
        }
    }
    return s + "\"";
}

std::string escapeStr(const std::string &s) { return escapeBytes(std::vector<uint8_t>(s.begin(), s.end())); }

std::string formatFloat(double d) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", d);
    std::string s = buf;
    if (s.find_first_of(".eEni") == std::string::npos) s += ".0";
    return s;
}

bool nameChars(const std::string &s) {
    if (s.empty()) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.'))
            return false;
    return true;
}

bool isIdent(const std::string &s) { return nameChars(s) && !(s[0] >= '0' && s[0] <= '9') && s[0] != '.'; }

std::string constText(const Value *v) {
    switch (v->vkind) {
    case ValueKind::ConstInt: {
        auto *c = static_cast<const ConstInt *>(v);
        if (c->type->bits == 1) return c->value ? "true" : "false";
        i128 s = (i128)c->value; // show as signed
        if (c->type->bits < 128 && (c->value >> (c->type->bits - 1)) & 1)
            s = (i128)(c->value | ~((((u128)1) << c->type->bits) - 1));
        return formatI128(s);
    }
    case ValueKind::ConstFloat: return formatFloat(static_cast<const ConstFloat *>(v)->value);
    case ValueKind::ConstDec: return formatDecimal(static_cast<const ConstDec *>(v)->raw) + "d";
    case ValueKind::ConstZero: return v->type->isPtr() ? "null" : "zeroinit";
    case ValueKind::ConstFunc: return "@" + static_cast<const ConstFunc *>(v)->func->name;
    case ValueKind::Global: return "@" + v->name;
    case ValueKind::ConstBytes: return escapeStr(static_cast<const ConstBytes *>(v)->bytes);
    case ValueKind::ConstSizeOf: return "sizeof(" + static_cast<const ConstSizeOf *>(v)->of->str() + ")";
    case ValueKind::ConstOffsetOf: {
        auto *c = static_cast<const ConstOffsetOf *>(v);
        return "offsetof(" + c->of->str() + ", " + std::to_string(c->field) + ")";
    }
    default: return "?";
    }
}

std::string locStr(const SrcLoc &l) {
    if (!l.valid()) return "";
    return "  @" + std::to_string(l.file) + ":" + std::to_string(l.line) + ":" + std::to_string(l.col);
}

std::string attrStr(uint32_t a) {
    std::string s;
    auto add = [&](uint32_t f, const char *n) { if (a & f) s += std::string(" ") + n; };
    add(FnAttr::NoInline, "noinline");
    add(FnAttr::AlwaysInline, "alwaysinline");
    add(FnAttr::Cold, "cold");
    add(FnAttr::Hot, "hot");
    add(FnAttr::NoReturn, "noreturn");
    add(FnAttr::ReadNone, "readnone");
    add(FnAttr::ReadOnly, "readonly");
    add(FnAttr::Returns, "returns");
    add(FnAttr::MinSize, "minsize");
    return s;
}

std::string paramAttrStr(const ParamAttrs &p) {
    std::string s;
    if (p.noAlias) s += "noalias ";
    if (p.nonNull) s += "nonnull ";
    if (p.readOnly) s += "readonly ";
    if (p.noCapture) s += "nocapture ";
    if (p.dereferenceable) s += "deref(" + std::to_string(p.dereferenceable) + ") ";
    if (p.align) s += "align(" + std::to_string(p.align) + ") ";
    return s;
}

class FnPrinter {
public:
    FnPrinter(std::string &o, const Function *f) : o_(o), f_(f) {}

    std::string name(const Value *v) {
        if (v->isConstant()) return constText(v);
        auto it = names_.find(v);
        if (it != names_.end()) return it->second;
        bool isVar = v->vkind == ValueKind::Variable;
        auto &used = isVar ? vused_ : used_;
        std::string base = nameChars(v->name) ? v->name : (isVar ? "v" : "") + std::to_string(isVar ? vnext_++ : next_++);
        std::string n = base;
        for (unsigned k = 1; used.count(n); ++k) n = base + "." + std::to_string(k);
        used.insert(n);
        return names_[v] = (isVar ? "$" : "%") + n;
    }
    std::string typed(const Value *v) { return v->type->str() + " " + name(v); }

    std::string block(const BasicBlock *bb) {
        auto it = bnames_.find(bb);
        if (it != bnames_.end()) return it->second;
        std::string base = isIdent(bb->name) && bb->name != "entry" ? bb->name : "bb";
        std::string n = base;
        for (unsigned k = 1; bused_.count(n); ++k) n = base + "." + std::to_string(k);
        bused_.insert(n);
        return bnames_[bb] = n;
    }

    void body() {
        bnames_[f_->blocks[0].get()] = "entry";
        bused_.insert("entry");
        for (auto &bb : f_->blocks) block(bb.get());
        for (auto &v : f_->vars) {
            o_ += "  var " + v->type->str() + " " + name(v.get());
            if (v->init) o_ += " = " + name(v->init);
            o_ += locStr(v->loc) + "\n";
        }
        for (size_t i = 0; i < f_->blocks.size(); ++i) {
            auto *bb = f_->blocks[i].get();
            const char *ind = i == 0 ? "  " : "    ";
            if (i > 0) o_ += "  " + block(bb) + " {\n";
            for (auto &I : bb->insts) {
                o_ += ind;
                inst(*I);
                o_ += "\n";
            }
            if (i > 0) o_ += "  }\n";
        }
    }

private:
    std::string &o_;
    const Function *f_;
    std::unordered_map<const Value *, std::string> names_;
    std::unordered_set<std::string> used_, vused_;
    unsigned next_ = 0, vnext_ = 0;
    std::unordered_map<const BasicBlock *, std::string> bnames_;
    std::unordered_set<std::string> bused_;

    std::string list(const Instruction &I, size_t from) {
        std::string s;
        for (size_t i = from; i < I.ops.size(); ++i) s += (i > from ? ", " : "") + name(I.ops[i]);
        return s;
    }
    std::string typedArgs(const Instruction &I, size_t from) {
        std::string s = "(";
        for (size_t i = from; i < I.ops.size(); ++i) s += (i > from ? ", " : "") + typed(I.ops[i]);
        return s + ")";
    }

    void inst(const Instruction &I) {
        std::string &o = o_;
        if (I.dest) o += name(I.dest) + " = ";
        else if (!I.type->isVoid()) o += name(&I) + " = ";
        auto ord = [&] { if (I.ordering != Ordering::NotAtomic) o += std::string(" ") + orderingName(I.ordering); };
        auto vol = [&] { if (I.isVolatile) o += " volatile"; };
        auto cls = [&] {
            if (I.memoryClass == MemoryClass::ArrayHeader) o += " arrayheader";
            if (I.memoryClass == MemoryClass::ArrayElement) o += " arrayelement";
            if (I.memoryClass == MemoryClass::IsolateRecord) o += " isolaterecord";
            if (I.memoryClass == MemoryClass::IsolateGlobal) o += " isolateglobal";
        };
        switch (I.op) {
        case Opcode::FNeg:
        case Opcode::DNeg: o += std::string(opcodeName(I.op)) + " " + typed(I.ops[0]); break;
        case Opcode::ICmp:
        case Opcode::FCmp:
            o += std::string(predName(I.pred)) + " " + I.ops[0]->type->str() + " " + list(I, 0);
            break;
        case Opcode::Trunc: case Opcode::ZExt: case Opcode::SExt: case Opcode::FPTrunc: case Opcode::FPExt:
        case Opcode::FPToSI: case Opcode::FPToUI: case Opcode::SIToFP: case Opcode::UIToFP:
        case Opcode::PtrToInt: case Opcode::IntToPtr: case Opcode::Bitcast:
        case Opcode::IntToDec: case Opcode::DecToInt:
            o += std::string(opcodeName(I.op)) + " " + typed(I.ops[0]) + " to " + I.type->str();
            break;
        case Opcode::Alloca: o += "alloca " + I.auxType->str(); break;
        case Opcode::Load:
            o += "load";
            vol();
            ord();
            cls();
            o += " " + I.type->str() + " " + name(I.ops[0]);
            break;
        case Opcode::Store:
            o += "store";
            vol();
            ord();
            cls();
            o += " " + typed(I.ops[0]) + ", " + name(I.ops[1]);
            break;
        case Opcode::GEP:
            o += "gep " + I.auxType->str() + ", " + name(I.ops[0]);
            for (size_t i = 1; i < I.ops.size(); ++i) o += ", " + typed(I.ops[i]);
            break;
        case Opcode::AtomicRMW:
            o += std::string("atomicrmw ") + rmwName(I.rmw) + " " + I.type->str() + " " + list(I, 0);
            ord();
            break;
        case Opcode::CmpXchg:
            o += "cmpxchg " + I.ops[1]->type->str() + " " + list(I, 0);
            ord();
            break;
        case Opcode::Fence: o += "fence"; ord(); break;
        case Opcode::ExtractValue:
            o += "extractvalue " + typed(I.ops[0]);
            for (auto i : I.indices) o += ", " + std::to_string(i);
            break;
        case Opcode::InsertValue:
            o += "insertvalue " + typed(I.ops[0]) + ", " + typed(I.ops[1]);
            for (auto i : I.indices) o += ", " + std::to_string(i);
            break;
        case Opcode::Call:
            o += std::string(I.tail ? "tail call " : "call ") + I.type->str() + " @" + I.callee->name + typedArgs(I, 0);
            break;
        case Opcode::CallIndirect:
            o += std::string(I.tail ? "tail call " : "call ") + I.type->str() + " " + name(I.ops[0]) + typedArgs(I, 1);
            break;
        case Opcode::Intrinsic:
            o += "call " + I.type->str() + " " + intrinName(I.intrin) + typedArgs(I, 0);
            break;
        case Opcode::InlineAsm:
            o += "asm " + I.type->str() + (I.asmSideEffect ? " sideeffect " : " ") + escapeStr(I.asmText) + ", " +
                 escapeStr(I.asmConstraints);
            for (auto *v : I.ops) o += ", " + typed(v);
            break;
        case Opcode::Syscall: o += "syscall i64 " + list(I, 0); break;
        case Opcode::GcRootStore: o += "gcroot.store " + std::to_string(I.slot) + ", " + name(I.ops[0]); break;
        case Opcode::GcRootLoad: o += "gcroot.load " + std::to_string(I.slot); break;
        case Opcode::DbgDeclare:
            o += "dbg.declare " + name(I.ops[0]) + ", " + escapeStr(I.name) + " : " + I.auxType->str();
            break;
        case Opcode::Copy: o += "copy " + typed(I.ops[0]); break;
        case Opcode::Select: o += "select " + I.type->str() + " " + list(I, 0); break;
        case Opcode::Ret: o += I.ops.empty() ? "ret void" : "ret " + typed(I.ops[0]); break;
        case Opcode::Br: o += "br " + block(I.blocks[0]); break;
        case Opcode::CondBr:
            o += "br " + name(I.ops[0]) + " ? " + block(I.blocks[0]) + " : " + block(I.blocks[1]);
            if (I.hint == BranchHint::Likely) o += " !likely";
            if (I.hint == BranchHint::Unlikely) o += " !unlikely";
            break;
        case Opcode::Switch:
            o += "switch " + typed(I.ops[0]) + ", default " + block(I.blocks[0]) + " [";
            for (size_t i = 1; i < I.ops.size(); ++i) o += (i > 1 ? ", " : "") + name(I.ops[i]) + ": " + block(I.blocks[i]);
            o += "]";
            break;
        case Opcode::Unreachable: o += "unreachable"; break;
        default: // binary arithmetic
            o += std::string(opcodeName(I.op)) + " " + I.type->str() + " " + list(I, 0);
            break;
        }
        o += locStr(I.loc);
    }
};

} // namespace

std::string print(const Module &m) {
    auto &tc = const_cast<TypeContext &>(m.types);
    std::string o = "; module " + m.name + "\n";
    for (size_t i = 0; i < m.files.size(); ++i) o += "file #" + std::to_string(i + 1) + " " + escapeStr(m.files[i]) + "\n";

    auto structs = tc.namedStructs();
    for (auto *t : structs) {
        o += "\ntype " + t->name + " = { ";
        for (size_t i = 0; i < t->fields.size(); ++i) o += (i ? ", " : "") + t->fields[i]->str();
        o += " }";
    }
    if (!structs.empty()) o += "\n";

    // debug types:  !N = ditype ...
    std::unordered_map<const DIType *, unsigned> did;
    for (auto &t : m.diTypes()) did[t.get()] = (unsigned)did.size();
    auto dref = [&](const DIType *t) { return t ? "!" + std::to_string(did.at(t)) : std::string("void"); };
    for (auto &t : m.diTypes()) {
        o += (did[t.get()] ? "" : "\n") + dref(t.get()) + " = ditype ";
        switch (t->kind) {
        case DIType::Kind::Basic: {
            static const char *enc[] = {"signed", "unsigned", "float", "bool", "char"};
            o += "basic " + escapeStr(t->name) + " " + std::to_string(t->bits) + " " + enc[(unsigned)t->enc];
            break;
        }
        case DIType::Kind::Pointer: o += "pointer " + escapeStr(t->name) + " " + dref(t->target); break;
        case DIType::Kind::FlexArray: o += "flexarray " + dref(t->target); break;
        case DIType::Kind::Struct:
            o += std::string(t->isClass ? "class " : "struct ") + escapeStr(t->name) + " layout " + t->layout->str() + " {";
            for (size_t i = 0; i < t->members.size(); ++i) {
                auto &mb = t->members[i];
                o += std::string(i ? ", " : " ") + escapeStr(mb.name) + " " + std::to_string(mb.field) + " " + dref(mb.type);
                if (mb.artificial) o += " artificial";
            }
            o += " }";
            break;
        }
        o += "\n";
    }

    FnPrinter gp(o, nullptr); // globals (constants only)
    for (auto &g : m.globals()) {
        const char *link = g->linkage == Linkage::Internal ? "internal " : g->linkage == Linkage::Extern ? "extern " : "";
        o += "\n@" + g->name + " = " + link + (g->isConstant ? "const " : "global ") + g->valueType->str();
        if (g->align) o += " align " + std::to_string(g->align);
        if (!g->section.empty()) o += " section " + escapeStr(g->section);
        if (g->linkage == Linkage::Extern) continue;
        if (!g->bytes.empty()) o += " " + escapeBytes(g->bytes);
        else if (!g->elems.empty()) {
            o += " [";
            for (size_t i = 0; i < g->elems.size(); ++i) o += (i ? ", " : "") + gp.typed(g->elems[i]);
            o += "]";
        } else if (g->init) o += " " + gp.name(g->init);
        else o += " zeroinit";
    }
    if (!m.globals().empty()) o += "\n";

    for (auto &f : m.functions()) {
        o += "\n";
        bool decl = f->isDeclaration();
        o += decl ? "extern" : (f->linkage == Linkage::Internal ? "func internal" : "func");
        if (f->cc == CallConv::Fast) o += " fastcc";
        o += " " + f->retType->str() + " @" + f->name + "(";
        FnPrinter fp(o, f.get());
        for (size_t i = 0; i < f->args.size(); ++i) {
            auto *a = f->args[i].get();
            o += (i ? ", " : "") + paramAttrStr(f->paramAttrs[i]) + a->type->str();
            if (!decl || !a->name.empty()) o += " " + fp.name(a);
        }
        o += ")" + attrStr(f->attrs);
        if (f->gcSlots) o += " gc(" + std::to_string(f->gcSlots) + ", ctx=" + std::to_string(f->gcCtxArg) + ")";
        if (decl) { o += "\n"; continue; }
        o += locStr(f->loc) + " {\n";
        fp.body();
        o += "}\n";
        if (!f->dbgName.empty() || f->dbgOwner || f->dbgSelf >= 0 || f->dbgRet || !f->dbgParams.empty()) {
            o += "debug func @" + f->name;
            if (!f->dbgName.empty()) o += " name " + escapeStr(f->dbgName);
            if (f->dbgOwner) o += " owner " + dref(f->dbgOwner);
            if (f->dbgSelf >= 0) o += " self " + std::to_string(f->dbgSelf);
            if (f->dbgRet) o += " ret " + dref(f->dbgRet);
            if (!f->dbgParams.empty()) {
                o += " params [";
                for (size_t i = 0; i < f->dbgParams.size(); ++i) o += (i ? ", " : "") + dref(f->dbgParams[i]);
                o += "]";
            }
            o += "\n";
        }
        for (auto &v : f->vars)
            if (v->dbgType || !v->dbgName.empty() || v->dbgArtificial) {
                o += "debug var @" + f->name + " " + fp.name(v.get());
                if (v->dbgType) o += " type " + dref(v->dbgType);
                if (!v->dbgName.empty()) o += " name " + escapeStr(v->dbgName);
                if (v->dbgArtificial) o += " artificial";
                o += "\n";
            }
    }
    return o;
}

} // namespace saqut::lir
