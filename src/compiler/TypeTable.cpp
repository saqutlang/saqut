// Type interning (compiler/TypeTable.h).
#include "compiler/TypeTable.h"

#include <stdexcept>

namespace saqut::compiler {

namespace {
thread_local TypeTable *currentTable = nullptr;
} // namespace

TypeTable::Use::Use(TypeTable &table) : previous_(currentTable) { currentTable = &table; }

TypeTable::Use::~Use() { currentTable = previous_; }

TypeTable &TypeTable::current() {
    if (currentTable == nullptr)
        throw std::logic_error("a composite type was built outside a check or an emission");
    return *currentTable;
}

const TyData *TypeTable::find(const Key &key) const {
    if (base_ != nullptr)
        if (const TyData *inherited = base_->find(key))
            return inherited;
    auto found = nodes_.find(key);
    return found == nodes_.end() ? nullptr : found->second.get();
}

const TyData *TypeTable::intern(TyData data) {
    Key key{data.kind,     data.element,       data.structInfo, data.parameters,
            data.enumInfo, data.typeParameter, data.shared};
    if (const TyData *known = find(key))
        return known;
    auto node = std::make_unique<TyData>(std::move(data));
    const TyData *result = node.get();
    nodes_.emplace(std::move(key), std::move(node));
    return result;
}

} // namespace saqut::compiler
