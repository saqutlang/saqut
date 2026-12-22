// The places of a function that own a reference a dying thread could not find again: locals and
// call temporaries of handle and `shared` types. Their values are mirrored in a per-thread list
// (runtime/held.cpp) that the panic cleanup walks (docs/ADR.md ADR-9/10). A function without such
// a place is not touched.
#pragma once

#include "heavyir/Builder.h"

#include <map>
#include <unordered_map>

namespace saqut::compiler {

class PanicRoots {
  public:
    explicit PanicRoots(hir::Builder &builder) : builder_(builder) {}

    // `variable` of the open function owns a reference until it is released.
    void keep(hir::Var *variable);
    // A temporary of the open function that a call borrows: `drop` when the call has returned.
    // Returns the slot to give back to `drop`.
    int hold(hir::Value *reference);
    void drop(int slot);
    // Adds the list updates to the open function; call once, before `endFunction`.
    void instrument(hir::Function *function);

  private:
    struct Frame {
        hir::Var *base = nullptr;                 // the list position of this call
        std::map<unsigned, hir::Var *> variables; // slot -> variable, in slot order
        unsigned slots = 0;
    };
    Frame &frame();
    void set(Frame &frame, unsigned slot, hir::Value *bits);
    void clear(Frame &frame, unsigned slot);

    hir::Builder &builder_;
    std::unordered_map<const hir::Function *, Frame> frames_;
};

} // namespace saqut::compiler
