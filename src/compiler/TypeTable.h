// The composite type nodes of one program (DECISIONS.md L-2, L-7). Each node is unique inside its
// table, so type equality stays pointer equality, and the nodes die with the program that made
// them: a process that checks many times (the LSP) does not grow.
#pragma once

#include "compiler/Types.h"

#include <map>
#include <memory>
#include <tuple>

namespace saqut::compiler {

class TypeTable {
  public:
    // `base`: a finished table whose nodes are reused and never written (the emitter's own types go
    // into a table of its own on top of the checker's).
    explicit TypeTable(const TypeTable *base = nullptr) : base_(base) {}

    // While alive, Ty::arrayOf and the other constructors of this thread intern into `table`.
    class Use {
      public:
        explicit Use(TypeTable &table);
        ~Use();
        Use(const Use &) = delete;
        Use &operator=(const Use &) = delete;

      private:
        TypeTable *previous_;
    };
    // The table in use on this thread; std::logic_error when there is none.
    static TypeTable &current();

    const TyData *intern(TyData data);
    size_t size() const { return nodes_.size(); } // without the base

  private:
    using Key = std::tuple<TyKind, const TyData *, StructInfo *, std::vector<const TyData *>,
                           EnumInfo *, TypeParameterInfo *, bool>;
    const TyData *find(const Key &key) const;

    const TypeTable *base_;
    std::map<Key, std::unique_ptr<TyData>> nodes_;
};

} // namespace saqut::compiler
