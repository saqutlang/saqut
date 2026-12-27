// Which items start a line and how many blanks stand in front of each. Line breaks the author
// wrote inside an expression are kept; bodies are always opened.
#include "format/Indenter.h"
#include "format/Spacing.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::format {

using frontend::TokenKind;

std::vector<bool> inlineBlocks(const std::vector<Item> &items, const Requests &requests) {
    std::vector<bool> result(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
        const Item &open = items[i];
        if (!open.has(kMayStayInline) || open.partner < 0 || requests.expanded[i] ||
            items[open.partner].line != open.line)
            continue;
        result[i] = true;
    }
    return result;
}

namespace {

class LayoutPass {
  public:
    LayoutPass(const std::vector<Item> &items, const Requests &requests)
        : items_(items), requests_(requests), inline_(inlineBlocks(items, requests)),
          placed_(items.size()), indenter_(items, placed_) {}

    std::vector<Placed> run() {
        for (size_t i = 0; i < items_.size(); ++i) {
            placed_[i].inInline = inlineEnd_ >= static_cast<int>(i);
            place(i);
            indenter_.take(i);
            if (inline_[i])
                inlineEnd_ = std::max(inlineEnd_, items_[i].partner);
        }
        return std::move(placed_);
    }

  private:
    bool isBlockBrace(size_t i) const {
        const Item &item = items_[i];
        if (item.is(TokenKind::RightBrace) && item.partner >= 0)
            return items_[item.partner].has(kBlockOpen);
        return item.has(kBlockOpen);
    }

    // The line break the author wrote in front of item `i` may stay.
    bool keepsWrittenBreak(size_t i) const {
        const Item &item = items_[i];
        const Item &previous = items_[i - 1];
        if (previous.endLine == item.line || requests_.refilled[i])
            return false;
        if (item.is(TokenKind::Comma) || item.is(TokenKind::Semicolon) || item.has(kBlockOpen) ||
            item.has(kCaseColon))
            return false;
        if (previous.is(TokenKind::RightBrace) && isBlockBrace(i - 1) &&
            (item.is(TokenKind::Else) || item.is(TokenKind::Catch)))
            return false;
        return !(previous.is(TokenKind::Else) && item.is(TokenKind::If));
    }

    bool holdsOnlyComments(size_t open) const {
        size_t i = open + 1;
        while (i < items_.size() && items_[i].isComment())
            ++i;
        return static_cast<int>(i) == items_[open].partner;
    }

    bool breaksBefore(size_t i) const {
        const Item &item = items_[i];
        const Item &previous = items_[i - 1];
        if (previous.is(TokenKind::LineComment))
            return true;
        if (item.isComment())
            return previous.endLine != item.line ||
                   (compilerMutation() != 1242 && // mutation 1242: the comment stays behind `{`
                    item.is(TokenKind::BlockComment) && previous.has(kBlockOpen) &&
                    !inline_[i - 1] && holdsOnlyComments(i - 1));
        if (placed_[i].inInline)
            return false;
        bool opened = previous.has(kBlockOpen) && !inline_[i - 1];
        bool closes = item.is(TokenKind::RightBrace) && isBlockBrace(i);
        if (opened || closes)
            return true;
        if (item.has(kMayFollowCase) && previous.endLine == item.line)
            return false;
        if (item.has(kItemStart) || requests_.breakBefore[i])
            return true;
        return keepsWrittenBreak(i);
    }

    // One blank line stays, but not at the start or the end of a block.
    bool blankBefore(size_t i) const {
        const Item &item = items_[i];
        const Item &previous = items_[i - 1];
        if (item.line <= previous.endLine + 1)
            return false;
        if (previous.has(kBlockOpen) || (item.is(TokenKind::RightBrace) && isBlockBrace(i)))
            return false;
        return compilerMutation() != 1234; // mutation 1234: blank lines are dropped
    }

    size_t trailingGap(size_t i) const {
        const Item &item = items_[i];
        const Item &previous = items_[i - 1];
        size_t written = item.column - previous.endColumn;
        if (previous.endLine != item.line || written <= 1)
            return 1;
        size_t line = placed_[i - 1].lineIndent;
        size_t target = item.column + line - std::min(item.indent, item.column + line);
        size_t end = placed_[i - 1].end;
        return target > end ? target - end : 1;
    }

    size_t gap(size_t i) const {
        const Item &item = items_[i];
        const Item &previous = items_[i - 1];
        if (item.isComment() && !previous.isComment() && !previous.has(kLiteralOpen) &&
            (i + 1 == items_.size() || items_[i + 1].line != item.endLine))
            return trailingGap(i);
        const Item *before = i > 1 ? &items_[i - 2] : nullptr;
        bool closesLiteral = item.partner >= 0 && item.is(TokenKind::RightBrace) &&
                             items_[item.partner].has(kLiteralOpen);
        return spaceBetween(before, previous, item, closesLiteral) ? 1 : 0;
    }

    void place(size_t i) {
        Placed &place = placed_[i];
        const Item &item = items_[i];
        place.breakBefore = i > 0 && breaksBefore(i);
        if (i == 0 || place.breakBefore) {
            place.blankBefore = i > 0 && blankBefore(i);
            place.spaces = place.column = place.lineIndent = indenter_.indentOf(i);
        } else {
            place.spaces = gap(i);
            place.column = placed_[i - 1].end + place.spaces;
            place.lineIndent = placed_[i - 1].lineIndent;
        }
        size_t newline = item.text.rfind('\n');
        place.end = newline == std::string::npos
                        ? place.column + characterCount(item.text)
                        : characterCount(std::string_view(item.text).substr(newline + 1));
    }

    const std::vector<Item> &items_;
    const Requests &requests_;
    std::vector<bool> inline_;
    std::vector<Placed> placed_;
    Indenter indenter_;
    int inlineEnd_ = -1;
};

} // namespace

std::vector<Placed> layOut(const std::vector<Item> &items, const Requests &requests) {
    return LayoutPass(items, requests).run();
}

} // namespace saqut::format
