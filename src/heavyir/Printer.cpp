// .hir printer: the exact opposite of Parser.cpp; print -> parse -> print gives the same text.

#include "heavyir/HIR.h"

#include <cstdio>
#include <unordered_map>
#include <unordered_set>

namespace saqut::hir {

namespace {

std::string escape(const std::string &s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c >= 32 && c < 127 && c != '"' && c != '\\')
            o += (char)c;
        else {
            char b[5];
            std::snprintf(b, sizeof b, "\\%02X", c);
            o += b;
        }
    }
    return o + "\"";
}

std::string fmtInt(const ConstInt *c) {
    u128 v = c->value;
    bool neg = false;
    if (c->type->isSigned && (v >> (c->type->bits - 1)) & 1) {
        neg = true;
        v = ((((u128)1) << c->type->bits) - v) & ((((u128)1) << c->type->bits) - 1);
        if (v == 0)
            v = (u128)1 << (c->type->bits - 1);
    }
    std::string s;
    do {
        s.insert(s.begin(), char('0' + (int)(v % 10)));
        v /= 10;
    } while (v);
    return (neg ? "-" : "") + s;
}

std::string fmtFloat(double d) {
    char b[40];
    std::snprintf(b, sizeof b, "%.17g", d);
    std::string s = b;
    if (s.find_first_of(".eEni") == std::string::npos)
        s += ".0";
    return s;
}

bool nameOk(const std::string &s) {
    if (s.empty())
        return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '.'))
            return false;
    return true;
}

std::string locStr(const SrcLoc &l) {
    if (!l.valid())
        return "";
    return "  @" + std::to_string(l.file) + ":" + std::to_string(l.line) + ":" +
           std::to_string(l.col);
}

class FnPrinter {
  public:
    FnPrinter(std::string &o, const Function *f) : o_(o), f_(f) {}

    std::string name(const Value *v) {
        switch (v->vkind) {
        case ValueKind::ConstInt:
            return fmtInt(static_cast<const ConstInt *>(v));
        case ValueKind::ConstFloat:
            return fmtFloat(static_cast<const ConstFloat *>(v)->value);
        case ValueKind::ConstBool:
            return static_cast<const ConstBool *>(v)->value ? "true" : "false";
        case ValueKind::ConstNull:
            return "null";
        case ValueKind::ConstZero:
            return "zeroinit";
        case ValueKind::ConstStr:
            return escape(static_cast<const ConstStr *>(v)->text);
        default:
            break;
        }
        auto it = names_.find(v);
        if (it != names_.end())
            return it->second;
        bool isVar = v->vkind == ValueKind::Var;
        auto &used = isVar ? vused_ : used_;
        std::string base = nameOk(v->name)
                               ? v->name
                               : (isVar ? "v" : "") + std::to_string(isVar ? vnext_++ : next_++);
        std::string n = base;
        for (unsigned k = 1; used.count(n); ++k)
            n = base + "." + std::to_string(k);
        used.insert(n);
        return names_[v] = (isVar ? "$" : "%") + n;
    }
    std::string typed(const Value *v) { return v->type->str() + " " + name(v); }

    std::string block(const Block *b) {
        auto it = bn_.find(b);
        if (it != bn_.end())
            return it->second;
        std::string base =
            nameOk(b->name) && b->name != "entry" && !(b->name[0] >= '0' && b->name[0] <= '9')
                ? b->name
                : "bb";
        std::string n = base;
        for (unsigned k = 1; bused_.count(n); ++k)
            n = base + "." + std::to_string(k);
        bused_.insert(n);
        return bn_[b] = n;
    }

    void body() {
        bn_[f_->blocks[0].get()] = "entry";
        bused_.insert("entry");
        for (auto &b : f_->blocks)
            block(b.get());
        for (auto &v : f_->vars) {
            o_ += "  var " + v->type->str() + " " + name(v.get()) + " = ";
            if (v->initInst)
                inst(*v->initInst, false);
            else
                o_ += v->uninit ? "uninit" : v->init ? name(v->init) : "?";
            o_ += locStr(v->loc) + "\n";
        }
        for (size_t i = 0; i < f_->blocks.size(); ++i) {
            auto *b = f_->blocks[i].get();
            const char *ind = i ? "    " : "  ";
            if (i)
                o_ += "  " + block(b) + " {\n";
            for (auto &I : b->insts) {
                o_ += ind;
                inst(*I);
                o_ += "\n";
            }
            if (i)
                o_ += "  }\n";
        }
    }

  private:
    std::string &o_;
    const Function *f_;
    std::unordered_map<const Value *, std::string> names_;
    std::unordered_set<std::string> used_, vused_;
    unsigned next_ = 0, vnext_ = 0;
    std::unordered_map<const Block *, std::string> bn_;
    std::unordered_set<std::string> bused_;

    std::string ops(const Instruction &I, size_t from) {
        std::string s;
        for (size_t k = from; k < I.ops.size(); ++k)
            s += (k > from ? ", " : "") + name(I.ops[k]);
        return s;
    }

    void inst(const Instruction &I, bool withResult = true) {
        std::string &o = o_;
        if (!withResult) {
        } else if (I.dest)
            o += name(I.dest) + " = ";
        else if (!I.type->isVoid())
            o += name(&I) + " = ";
        std::string on = opName(I.op);
        switch (I.op) {
        case Op::ConvWrap:
            o += "conv_wrap " + typed(I.ops[0]) + " to " + I.type->str();
            break;
        case Op::Conv:
            o += "conv " + typed(I.ops[0]) + " to " + I.type->str();
            break;
        case Op::Select:
            o += "select " + I.aux->str() + " " + ops(I, 0);
            break;
        case Op::StructNew:
        case Op::ObjNew:
            o += on + " " + I.aux->str() + " {";
            for (size_t k = 0; k < I.ops.size(); ++k)
                o += std::string(k ? ", " : " ") + I.aux->def->fields[I.fieldOrder[k]].name + ": " +
                     typed(I.ops[k]);
            o += " }";
            break;
        case Op::FieldGet:
            o += "field_get " + I.aux->str() + " " + name(I.ops[0]) + ", " +
                 I.aux->def->fields[I.field].name;
            break;
        case Op::FieldSet:
            o += "field_set " + I.aux->str() + " " + name(I.ops[0]) + ", " +
                 I.aux->def->fields[I.field].name + ", " + typed(I.ops[1]);
            break;
        case Op::GlobalLoad:
            o += "global_load " + I.aux->str() + " @" + I.global->name;
            break;
        case Op::GlobalStore:
            o += "global_store " + I.aux->str() + " @" + I.global->name + ", " + name(I.ops[0]);
            break;
        case Op::StringConst:
            o += "string_const " + escape(I.str);
            break;
        case Op::StringLen:
        case Op::StringLetters:
        case Op::BytesFind:
        case Op::StringSetLetters:
        case Op::StringNew:
        case Op::StringNewUninit:
        case Op::StringSetUnchecked:
        case Op::BytesCopy:
        case Op::StringConcat:
        case Op::StringEq:
        case Op::StringGet:
        case Op::StringGetUnchecked:
            o += on + " " + ops(I, 0);
            break;
        case Op::OptNone:
            o += "opt_none " + I.aux->str();
            break;
        case Op::FnRef:
            o += "fn_ref " + I.type->str() + " @" + I.callee->name;
            break;
        case Op::CallRuntime: {
            o += "call_runtime " + I.type->str() + " @" + I.str + "(";
            for (size_t k = 0; k < I.ops.size(); ++k)
                o += (k ? ", " : "") + typed(I.ops[k]);
            o += ")";
            break;
        }
        case Op::Call:
        case Op::CallIndirect: {
            o += "call " + I.type->str() + " ";
            size_t from = 0;
            if (I.op == Op::Call)
                o += "@" + I.callee->name;
            else {
                o += name(I.ops[0]);
                from = 1;
            }
            o += "(";
            for (size_t k = from; k < I.ops.size(); ++k)
                o += (k > from ? ", " : "") + typed(I.ops[k]);
            o += ")";
            break;
        }
        case Op::Bind:
            o += "bind " + I.aux->str() + " " + ops(I, 0);
            break;
        case Op::AnyObjFrom:
            o += "anyobj_from " + I.table->name + " " + ops(I, 0);
            break;
        case Op::CallTable:
            o += "call_table " + I.type->str() + " " + I.table->name + "." +
                 I.table->slots[I.field].name + " " + name(I.ops[0]) + "(";
            for (size_t k = 1; k < I.ops.size(); ++k)
                o += (k > 1 ? ", " : "") + typed(I.ops[k]);
            o += ")";
            break;
        case Op::CallBound:
            o += "call_bound " + I.type->str() + " " + name(I.ops[0]) + "(";
            for (size_t k = 1; k < I.ops.size(); ++k)
                o += (k > 1 ? ", " : "") + typed(I.ops[k]);
            o += ")";
            break;
        case Op::Ret:
            o += I.ops.empty() ? "ret void" : "ret " + typed(I.ops[0]);
            break;
        case Op::Br:
            o += "br " + block(I.blocks[0]);
            break;
        case Op::CondBr:
            o += "br " + name(I.ops[0]) + " ? " + block(I.blocks[0]) + " : " + block(I.blocks[1]);
            break;
        case Op::Unreachable:
            o += "unreachable";
            break;
        case Op::Safepoint:
            o += "safepoint";
            break;
        default: // "<op> T a, b, ..." form: arithmetic, comparison, copy, array_*, opt_*,
                 // retain/release
            o += on + " " + I.aux->str() + " " + ops(I, 0);
            break;
        }
        if (withResult)
            o += locStr(I.loc);
    }
};

} // namespace

std::string print(const Module &m) {
    std::string o = "; module " + m.name + "\n";
    for (size_t i = 0; i < m.files.size(); ++i)
        o += "file #" + std::to_string(i + 1) + " " + escape(m.files[i]) + "\n";
    if (!m.types.defs().empty() || !m.types.tables().empty())
        o += "\n";
    for (auto &t : m.types.tables()) {
        o += "fntable " + t->name + " {";
        for (size_t i = 0; i < t->slots.size(); ++i)
            o += std::string(i ? ", " : " ") + t->slots[i].name + ": " + t->slots[i].type->str();
        o += " }\n";
    }
    for (const Type *t : m.shareable)
        o += "shareable " + t->str() + "\n";
    for (auto &d : m.types.defs()) {
        o += std::string(d->isObj ? "obj " : "struct ") + d->name +
             (d->prefix ? " : " + d->prefix->name : "") + (d->atomicRc ? " atomic_rc" : "") + " {";
        for (size_t i = 0; i < d->fields.size(); ++i)
            o += std::string(i ? ", " : " ") + d->fields[i].name + ": " + d->fields[i].type->str();
        o += " }\n";
    }
    if (!m.globals().empty())
        o += "\n";
    for (auto &g : m.globals())
        o += "global " + g->type->str() + " @" + g->name + "\n";
    // type/field debug tags
    bool anyT = false;
    for (auto &d : m.types.defs()) {
        if (!d->dbgName.empty() || !d->dbgKind.empty()) {
            o += std::string(anyT ? "" : "\n") + "debug type " + d->name;
            if (!d->dbgName.empty())
                o += " name " + escape(d->dbgName);
            if (!d->dbgKind.empty())
                o += " kind " + escape(d->dbgKind);
            o += "\n";
            anyT = true;
        }
        for (auto &f : d->fields)
            if (!f.dbgName.empty()) {
                o += std::string(anyT ? "" : "\n") + "debug field " + d->name + "." + f.name +
                     " name " + escape(f.dbgName) + "\n";
                anyT = true;
            }
    }
    for (auto &f : m.functions()) {
        o += "\n";
        o += f->isExtern ? "extern " : "func ";
        if (f->alwaysInline)
            o += "alwaysinline ";
        o += f->retType->str() + " @" + f->name + "(";
        FnPrinter fp(o, f.get());
        for (size_t i = 0; i < f->params.size(); ++i) {
            auto *p = f->params[i].get();
            o += (i ? ", " : "") + std::string(p->owned ? "owned " : "") + p->type->str();
            if (!f->isExtern || !p->name.empty())
                o += " " + fp.name(p);
        }
        o += ")" + locStr(f->loc);
        if (f->isExtern) {
            o += "\n";
            continue;
        }
        o += " {\n";
        fp.body();
        o += "}\n";
        // function and variable debug tags
        if (!f->dbgName.empty() || !f->dbgKind.empty() || f->dbgOwner || f->dbgSelf >= 0) {
            o += "debug func @" + f->name;
            if (!f->dbgName.empty())
                o += " name " + escape(f->dbgName);
            if (f->dbgOwner)
                o += " owner " + f->dbgOwner->name;
            if (!f->dbgKind.empty())
                o += " kind " + escape(f->dbgKind);
            if (f->dbgSelf >= 0)
                o += " self " + std::to_string(f->dbgSelf);
            o += "\n";
        }
        for (auto &v : f->vars)
            if (!v->dbgName.empty() || v->dbgArtificial) {
                o += "debug var @" + f->name + " " + fp.name(v.get());
                if (!v->dbgName.empty())
                    o += " name " + escape(v->dbgName);
                if (v->dbgArtificial)
                    o += " artificial";
                o += "\n";
            }
    }
    // function tables carried by each obj (after the functions they name)
    for (auto &d : m.types.defs()) {
        if (d->tables.empty())
            continue;
        o += "\nfntables " + d->name + " {";
        for (size_t i = 0; i < d->tables.size(); ++i) {
            o += std::string(i ? ", " : " ") + d->tables[i].table->name + ": [";
            for (size_t k = 0; k < d->tables[i].functions.size(); ++k)
                o += (k ? ", @" : "@") + d->tables[i].functions[k]->name;
            o += "]";
        }
        o += " }\n";
    }
    return o;
}

} // namespace saqut::hir
