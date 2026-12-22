// .hir printer: the exact opposite of Parser.cpp; print -> parse -> print gives the same text.
// The module level is here; PrinterFunction.cpp prints bodies, PrinterInstruction.cpp instructions.
#include "heavyir/PrinterFunction.h"
#include "heavyir/PrinterText.h"

namespace saqut::hir {

namespace printing {

namespace {

void printTypes(std::string &o, const Module &m) {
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
}

void printGlobals(std::string &o, const Module &m) {
    if (!m.globals().empty())
        o += "\n";
    for (auto &g : m.globals())
        o += "global " + g->type->str() + " @" + g->name + "\n";
}

void printTypeDebugTags(std::string &o, const Module &m) {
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
}

void printFunctionDebugTag(std::string &o, const Function *f) {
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
}

void printVariableDebugTags(std::string &o, const Function *f, ValueNames &names) {
    for (auto &v : f->vars)
        if (!v->dbgName.empty() || v->dbgArtificial) {
            o += "debug var @" + f->name + " " + names.name(v.get());
            if (!v->dbgName.empty())
                o += " name " + escape(v->dbgName);
            if (v->dbgArtificial)
                o += " artificial";
            o += "\n";
        }
}

void printFunction(std::string &o, const Function *f) {
    ValueNames names;
    o += "\n";
    o += f->isExtern ? "extern " : "func ";
    if (f->alwaysInline)
        o += "alwaysinline ";
    o += f->retType->str() + " @" + f->name + "(";
    for (size_t i = 0; i < f->params.size(); ++i) {
        auto *p = f->params[i].get();
        o += (i ? ", " : "") + std::string(p->owned ? "owned " : "") + p->type->str();
        if (!f->isExtern || !p->name.empty())
            o += " " + names.name(p);
    }
    o += ")" + locStr(f->loc);
    if (f->isExtern) {
        o += "\n";
        return;
    }
    o += " {\n";
    printBody(o, f, names);
    o += "}\n";
    printFunctionDebugTag(o, f);
    printVariableDebugTags(o, f, names);
}

void printFunctionTableImplementations(std::string &o, const Module &m) {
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
}

} // namespace

} // namespace printing

std::string print(const Module &m) {
    std::string o = "; module " + m.name + "\n";
    for (size_t i = 0; i < m.files.size(); ++i)
        o += "file #" + std::to_string(i + 1) + " " + printing::escape(m.files[i]) + "\n";
    printing::printTypes(o, m);
    printing::printGlobals(o, m);
    printing::printTypeDebugTags(o, m);
    for (auto &f : m.functions())
        printing::printFunction(o, f.get());
    printing::printFunctionTableImplementations(o, m);
    return o;
}

} // namespace saqut::hir
