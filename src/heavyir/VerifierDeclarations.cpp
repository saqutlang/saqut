#include "heavyir/VerifierDeclarations.h"
#include "heavyir/VerifierTypeRules.h"

#include <functional>
#include <unordered_set>

namespace saqut::hir::verification {

namespace {

// Errors about one declaration: at its text location, or else under its name
class Declaration {
  public:
    Declaration(Report &report, unsigned line, unsigned column, const std::string &name)
        : report_(report), line_(line), column_(column), name_(name) {}
    void operator()(const std::string &message) const {
        report_.add(line_ ? Report::position(line_, column_) + message : name_ + ": " + message);
    }

  private:
    Report &report_;
    unsigned line_, column_;
    const std::string &name_;
};

void checkFields(const TypeDef &d, const Declaration &where) {
    std::unordered_set<std::string> seen;
    for (auto &f : d.fields) {
        if (!seen.insert(f.name).second)
            where(d.name + "." + f.name + " defined twice");
        std::string why;
        if (!isWellFormed(f.type, why))
            where(d.name + "." + f.name + ": " + why);
        else if (d.isObj && f.type->isStackBound())
            where(d.name + "." + f.name + ": an obj field cannot be stack-bound; " +
                  kStackBoundRule);
    }
}

// a value-type struct cannot contain itself (directly or through inner structs)
void checkFiniteSize(const TypeDef &d, const Declaration &where) {
    if (d.isObj)
        return;
    std::unordered_set<const TypeDef *> path;
    std::function<bool(const TypeDef *)> cyc = [&](const TypeDef *x) {
        if (!path.insert(x).second)
            return x == &d;
        for (auto &f : x->fields)
            if (f.type->isStruct() && cyc(f.type->def))
                return true;
        path.erase(x);
        return false;
    };
    if (cyc(&d))
        where("struct " + d.name + " contains itself by value (infinite size); use obj or array");
}

// obj D : P  -> D's first fields are exactly P's fields, P's tables come first in D (same
// order)
void checkLayoutPrefix(const TypeDef &d, size_t typeCount, const Declaration &where) {
    if (!d.prefix)
        return;
    if (!d.isObj || !d.prefix->isObj) {
        where(d.name + ": only an obj can have a layout prefix, and only an obj can be one");
        return;
    }
    size_t steps = 0;
    for (const TypeDef *x = d.prefix; x; x = x->prefix)
        if (x == &d || ++steps > typeCount) {
            where(d.name + ": its layout prefix chain loops");
            return;
        }
    const TypeDef &p = *d.prefix;
    if (p.fields.size() > d.fields.size()) {
        where(d.name + " has fewer fields than its prefix " + p.name);
        return;
    }
    for (size_t i = 0; i < p.fields.size(); ++i)
        if (p.fields[i].name != d.fields[i].name || p.fields[i].type != d.fields[i].type)
            where(d.name + ": field " + std::to_string(i) + " must be " + p.fields[i].name + ": " +
                  p.fields[i].type->str() + " (the layout of prefix " + p.name + ")");
    if (p.tables.size() > d.tables.size()) {
        where(d.name + " must carry every function table of its prefix " + p.name + " first");
        return;
    }
    for (size_t i = 0; i < p.tables.size(); ++i)
        if (p.tables[i].table != d.tables[i].table)
            where(d.name + ": function table " + std::to_string(i) + " must be " +
                  p.tables[i].table->name + " (the order of prefix " + p.name + ")");
}

// one slot of a table of `d` against the function given for it
void checkSlotFunction(const TypeDef &d, const FnTable &t, const FnTable::Slot &slotDeclaration,
                       const Function &f, const Declaration &where) {
    const Type *slot = slotDeclaration.type;
    std::string at = d.name + ": " + t.name + "." + slotDeclaration.name + " = @" + f.name + ": ";
    if (f.params.size() != slot->params.size() + 1) {
        where(at + "it must take the receiver and " + std::to_string(slot->params.size()) +
              " argument(s)");
        return;
    }
    const Type *self = f.params[0]->type;
    if (!self->isObj() || !d.hasPrefix(self->def))
        where(at + "the receiver is " + self->str() + ", expected " + d.name +
              " or one of its prefixes");
    for (size_t i = 0; i < slot->params.size(); ++i)
        if (f.params[i + 1]->type != slot->params[i])
            where(at + "parameter " + std::to_string(i + 2) + " is " +
                  f.params[i + 1]->type->str() + ", the slot wants " + slot->params[i]->str());
    if (f.retType != slot->elem)
        where(at + "it returns " + f.retType->str() + ", the slot returns " + slot->elem->str());
    for (auto &p : f.params)
        if (p->owned)
            where(at + "parameter " + std::to_string(p->index + 1) +
                  " is owned; a table call borrows its arguments");
}

// every slot is implemented by a function taking the receiver first (this type or a prefix of
// it)
void checkTableImplementations(const TypeDef &d, const Declaration &where) {
    if (!d.tables.empty() && !d.isObj) {
        where(d.name + ": only an obj can carry function tables");
        return;
    }
    std::unordered_set<const FnTable *> seen;
    for (auto &impl : d.tables) {
        const FnTable &t = *impl.table;
        if (!seen.insert(&t).second)
            where(d.name + " carries function table " + t.name + " twice");
        if (impl.functions.size() != t.slots.size()) {
            where(d.name + ": function table " + t.name + " has " + std::to_string(t.slots.size()) +
                  " slot(s), " + std::to_string(impl.functions.size()) + " function(s) given");
            continue;
        }
        for (size_t k = 0; k < t.slots.size(); ++k)
            checkSlotFunction(d, t, t.slots[k], *impl.functions[k], where);
    }
}

} // namespace

void verifyTypeDefinitions(Report &report, const TypeContext &types) {
    for (auto &d : types.defs()) {
        Declaration where(report, d->textLine, d->textCol, d->name);
        checkFields(*d, where);
        checkFiniteSize(*d, where);
        checkLayoutPrefix(*d, types.defs().size(), where);
        checkTableImplementations(*d, where);
    }
}

void verifyFunctionTables(Report &report, const TypeContext &types) {
    for (auto &t : types.tables()) {
        Declaration where(report, t->textLine, t->textCol, t->name);
        std::unordered_set<std::string> seen;
        for (auto &slot : t->slots) {
            if (!seen.insert(slot.name).second)
                where(t->name + "." + slot.name + " defined twice");
            std::string why;
            if (!slot.type->isFn())
                where(t->name + "." + slot.name + ": a slot must have a function type");
            else if (!isWellFormed(slot.type, why))
                where(t->name + "." + slot.name + ": " + why);
        }
    }
}

void verifyGlobals(Report &report, const Module &module) {
    for (auto &variable : module.globals()) {
        std::string why;
        std::string where = variable->textLine
                                ? Report::position(variable->textLine, variable->textCol)
                                : "@" + variable->name + ": ";
        if (!isWellFormed(variable->type, why))
            report.add(where + "global @" + variable->name + ": " + why);
        else if (variable->type->isStackBound())
            report.add(where + "global @" + variable->name + ": " + kStackBoundRule);
    }
}

// C code could keep the address past the call
void verifyExternFunction(Report &report, const Function &f) {
    for (auto &p : f.params)
        if (p->owned)
            report.add("@" + f.name + ": parameter " + std::to_string(p->index + 1) +
                       " is owned but an extern function has no body to release it");
    for (auto &p : f.params)
        if (p->type->isStackBound())
            report.add("@" + f.name + ": an extern function cannot take " + p->type->str() + "; " +
                       kStackBoundRule);
}

} // namespace saqut::hir::verification
