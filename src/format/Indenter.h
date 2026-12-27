// Where a line starts: the open blocks and brackets and the statement that is being written.
#pragma once

#include "format/Layout.h"

namespace saqut::format {

class Indenter {
  public:
    Indenter(const std::vector<Item> &items, const std::vector<Placed> &placed);

    // The indentation of a line that starts with item `i`.
    size_t indentOf(size_t i) const;
    // Item `i` got its place: opens and closes blocks and brackets.
    void take(size_t i);

  private:
    struct Frame {
        size_t open = 0; // the `{`, `(` or `[`; unused for the file frame
        bool isBlock = true;
        size_t base = 0;       // block: the indentation of its closing brace
        size_t itemIndent = 0; // block: of its statements
        size_t statement = 0;  // block: of the statement being written
        size_t written = 0;    // block: that statement's indentation in the source
        int value = -1;        // block: column behind `=`, `return`, `yield`
        int align = -1;        // bracket: column of what follows it
        int argument = -1;     // bracket: column of the element being written
        bool hanging = false;  // bracket: last on its line
    };

    size_t continuation(size_t i) const;
    size_t usualContinuation(size_t i) const;
    bool isAnchor(size_t column) const;
    size_t commentIndent(size_t i) const;
    size_t itemIndent(const Item &item) const;
    void noteValueColumn(size_t i);

    const std::vector<Item> &items_;
    const std::vector<Placed> &placed_;
    std::vector<Frame> frames_;
    int labelColumn_ = -1;      // source column of the last `case`
    int trailingSource_ = -1;   // the last trailing comment: its source column
    size_t trailingColumn_ = 0; // and where it was put
};

} // namespace saqut::format
