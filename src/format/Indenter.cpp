// The indentation of a line (DECISIONS.md K-187): blocks indent by 4; a line that continues a
// statement lines up behind the open bracket, or behind `=` / `return` / `yield`.
#include "format/Indenter.h"
#include "support/CompilerMutation.h"

namespace saqut::format {

using frontend::TokenKind;

namespace {

bool isOpener(const Item &item) {
    return item.is(TokenKind::LeftParen) || item.is(TokenKind::LeftBracket) ||
           item.is(TokenKind::LeftBrace);
}

bool isCloser(const Item &item) {
    return item.is(TokenKind::RightParen) || item.is(TokenKind::RightBracket) ||
           item.is(TokenKind::RightBrace);
}

bool startsValue(const Item &item) {
    switch (item.token.kind) {
    case TokenKind::Equal:
    case TokenKind::PlusEqual:
    case TokenKind::MinusEqual:
    case TokenKind::StarEqual:
    case TokenKind::SlashEqual:
    case TokenKind::PercentEqual:
    case TokenKind::Return:
    case TokenKind::Yield:
        return true;
    default:
        return false;
    }
}

} // namespace

Indenter::Indenter(const std::vector<Item> &items, const std::vector<Placed> &placed)
    : items_(items), placed_(placed), frames_(1) {}

size_t Indenter::itemIndent(const Item &item) const {
    size_t deeper = item.has(kCaseBodyItem) ? kIndentWidth : 0;
    return frames_.back().itemIndent + deeper;
}

// A column a continued line may stand in: behind an open bracket, at the start of the element
// being written, under the value of the statement, or one or two levels in.
bool Indenter::isAnchor(size_t column) const {
    for (size_t f = frames_.size(); f-- > 0;) {
        const Frame &frame = frames_[f];
        if (!frame.isBlock) {
            size_t line = placed_[frame.open].lineIndent;
            if (static_cast<int>(column) == frame.align ||
                static_cast<int>(column) == frame.argument ||
                (frame.hanging && column == line + kIndentWidth))
                return true;
            continue;
        }
        return static_cast<int>(column) == frame.value ||
               column == frame.statement + kIndentWidth ||
               column == frame.statement + 2 * kIndentWidth;
    }
    return false;
}

// What the author wrote stays when it is one of the anchors, moved with its statement.
size_t Indenter::continuation(size_t i) const {
    const Item &item = items_[i];
    bool closes = item.partner >= 0 && item.partner < static_cast<int>(i);
    const Item &previous = items_[i - 1];
    if (!closes && previous.endLine != item.line && !item.is(TokenKind::LeftBrace) &&
        !item.is(TokenKind::Else)) {
        size_t f = frames_.size() - 1;
        while (!frames_[f].isBlock)
            --f;
        long moved = static_cast<long>(item.column) + static_cast<long>(frames_[f].statement) -
                     static_cast<long>(frames_[f].written);
        // a line that leads with `+` or `.` may stand anywhere further in than its statement
        bool leads = item.has(kBinary) || item.is(TokenKind::Dot);
        bool free = leads && frames_.back().isBlock &&
                    moved >= static_cast<long>(frames_[f].statement + kIndentWidth);
        if (moved >= 0 && (free || isAnchor(static_cast<size_t>(moved))))
            return static_cast<size_t>(moved);
    }
    return usualContinuation(i);
}

size_t Indenter::usualContinuation(size_t i) const {
    const Item &item = items_[i];
    const Frame &frame = frames_.back();
    if (!frame.isBlock) {
        bool closes = item.partner == static_cast<int>(frame.open);
        size_t line = placed_[frame.open].lineIndent;
        if (closes)
            return frame.hanging ? line : placed_[frame.open].column;
        if (frame.hanging || frame.align < 0)
            return line + kIndentWidth;
        // behind a `,` the next element lines up with the first; inside one, with its start
        bool nextElement = items_[i - 1].is(TokenKind::Comma);
        return static_cast<size_t>(nextElement ? frame.align : frame.argument);
    }
    if (item.is(TokenKind::LeftBrace) || item.is(TokenKind::Else))
        return frame.statement;
    bool leads = item.has(kBinary) || item.is(TokenKind::Dot); // `+ "text"`, `.replace(...)`
    if (frame.value >= 0 && !leads &&
        compilerMutation() != 1233) // mutation 1233: no alignment behind `=`
        return static_cast<size_t>(frame.value);
    return frame.statement + kIndentWidth;
}

// A comment on a line of its own stands where the code below it will stand.
size_t Indenter::commentIndent(size_t i) const {
    const Item &comment = items_[i];
    if (trailingSource_ == static_cast<int>(comment.column) && i > 0 && items_[i - 1].isComment() &&
        items_[i - 1].endLine + 1 == comment.line)
        return trailingColumn_;
    size_t next = i + 1;
    while (next < items_.size() && items_[next].isComment())
        ++next;
    const Frame &frame = frames_.back();
    if (next == items_.size())
        return frame.itemIndent;
    const Item &code = items_[next];
    if (frame.isBlock && code.partner == static_cast<int>(frame.open) && frames_.size() > 1) {
        bool underCase = labelColumn_ >= 0 && static_cast<int>(comment.column) > labelColumn_;
        return frame.itemIndent + (underCase ? kIndentWidth : 0);
    }
    if (code.has(kItemStart)) {
        bool underCase = code.has(kCaseLabel) && comment.column > code.column;
        return itemIndent(code) + (underCase ? kIndentWidth : 0);
    }
    if (!frame.isBlock)
        return continuation(next);
    return code.has(kBlockOpen) || code.is(TokenKind::Else) ? frame.statement : continuation(next);
}

size_t Indenter::indentOf(size_t i) const {
    const Item &item = items_[i];
    const Frame &frame = frames_.back();
    if (item.isComment())
        return commentIndent(i);
    if (frame.isBlock && frames_.size() > 1 && item.partner == static_cast<int>(frame.open) &&
        item.is(TokenKind::RightBrace))
        return frame.base;
    if (item.has(kItemStart))
        return itemIndent(item);
    return continuation(i);
}

void Indenter::noteValueColumn(size_t i) {
    Frame &frame = frames_.back();
    if (!frame.isBlock || frame.value >= 0 || i == 0 || placed_[i].breakBefore)
        return;
    if (startsValue(items_[i - 1]))
        frame.value = static_cast<int>(placed_[i].column);
}

void Indenter::take(size_t i) {
    const Item &item = items_[i];
    const Placed &place = placed_[i];
    if (item.isComment()) {
        if (!place.breakBefore) {
            trailingSource_ = static_cast<int>(item.column);
            trailingColumn_ = place.column;
        }
        return;
    }
    Frame &top = frames_.back();
    if (top.isBlock && item.has(kItemStart)) {
        top.statement = place.breakBefore ? place.lineIndent : itemIndent(item);
        top.value = -1;
        top.written = item.indent;
    }
    if (item.has(kCaseLabel))
        labelColumn_ = static_cast<int>(item.column);
    noteValueColumn(i);
    // the first code behind a bracket tells how its lines are aligned; a comment does not
    bool first = !top.isBlock && top.align < 0;
    if (first) {
        top.align = static_cast<int>(place.column);
        top.hanging = place.breakBefore;
    }
    if (first || (!top.isBlock && items_[i - 1].is(TokenKind::Comma)))
        top.argument = static_cast<int>(place.column);
    if (isCloser(item) && frames_.size() > 1 && item.partner == static_cast<int>(top.open)) {
        frames_.pop_back();
        return;
    }
    if (!isOpener(item) || item.partner < 0)
        return;
    Frame frame;
    frame.open = i;
    frame.isBlock = item.has(kBlockOpen);
    if (frame.isBlock) {
        size_t anchor = item.anchor < 0 ? i : static_cast<size_t>(item.anchor);
        frame.base = placed_[anchor].lineIndent;
        frame.itemIndent = frame.statement = frame.base + kIndentWidth;
    }
    frames_.push_back(frame);
}

} // namespace saqut::format
