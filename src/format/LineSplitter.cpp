// Lines over 100 characters are split behind a comma or an operator, outermost first. A one-line
// block is opened only when the line has no such place. A single long token stays as it is.
#include "format/Layout.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::format {

using frontend::TokenKind;

namespace {

struct Candidate {
    size_t next; // the item that would start the new line
    int rank;    // assignment last
    int depth;   // bracket nesting on this line: outer places first
    int kind;    // `,` `&&` `||` `??` before the other operators
    int open;    // the innermost bracket opened on this line, -1: none

    bool better(const Candidate &other) const {
        if (rank != other.rank)
            return rank < other.rank;
        if (depth != other.depth)
            return depth < other.depth;
        if (kind != other.kind)
            return kind < other.kind;
        return next > other.next;
    }
};

bool isAssignment(const Item &item) {
    switch (item.token.kind) {
    case TokenKind::Equal:
    case TokenKind::PlusEqual:
    case TokenKind::MinusEqual:
    case TokenKind::StarEqual:
    case TokenKind::SlashEqual:
    case TokenKind::PercentEqual:
        return true;
    default:
        return false;
    }
}

bool splitsBehind(const Item &item) {
    return item.is(TokenKind::Comma) || isAssignment(item) ||
           (item.has(kBinary) && !item.has(kGeneric));
}

std::vector<Candidate> candidatesOf(const std::vector<Item> &items,
                                    const std::vector<Placed> &placed, size_t begin, size_t end) {
    std::vector<Candidate> found;
    std::vector<int> open;
    int generics = 0;
    for (size_t i = begin; i + 1 < end; ++i) {
        const Item &item = items[i];
        if (item.is(TokenKind::LeftParen) || item.is(TokenKind::LeftBracket) ||
            item.is(TokenKind::LeftBrace))
            open.push_back(static_cast<int>(i));
        else if (item.partner >= 0 && item.partner < static_cast<int>(i) && !open.empty() &&
                 open.back() == item.partner)
            open.pop_back();
        // the commas of `<T, K>` are inside their brackets
        if (item.has(kGeneric) && item.is(TokenKind::Less))
            ++generics;
        else if (item.has(kGeneric) && item.is(TokenKind::Greater) && generics > 0)
            --generics;
        const Item &next = items[i + 1];
        // a line of only an operator helps nobody
        if (i == begin && !item.is(TokenKind::Comma))
            continue;
        bool stays = next.isComment() || next.is(TokenKind::RightParen) ||
                     next.is(TokenKind::RightBracket) || next.is(TokenKind::RightBrace) ||
                     next.has(kShiftSecond) || next.has(kBlockOpen);
        if (!splitsBehind(item) || stays || placed[i + 1].inInline)
            continue;
        bool loose = item.is(TokenKind::Comma) || item.is(TokenKind::AmpersandAmpersand) ||
                     item.is(TokenKind::PipePipe) || item.is(TokenKind::QuestionQuestion);
        found.push_back({i + 1, isAssignment(item) ? 1 : 0,
                         static_cast<int>(open.size()) + generics, loose ? 0 : 1,
                         open.empty() ? -1 : open.back()});
    }
    return found;
}

// The longest run of code on the line: a trailing comment does not count.
size_t codeEnd(const std::vector<Item> &items, const std::vector<Placed> &placed, size_t begin,
               size_t end) {
    while (end > begin && items[end - 1].isComment())
        --end;
    return end > begin ? placed[end - 1].end : 0;
}

// Breaks one long line as often as its places allow, guessing the columns of what moves down;
// the next layout corrects the guess.
bool splitLine(const std::vector<Item> &items, const std::vector<Placed> &placed, size_t begin,
               size_t end, Requests &requests) {
    std::vector<Candidate> found = candidatesOf(items, placed, begin, end);
    size_t last = codeEnd(items, placed, begin, end);
    size_t shift = 0; // how far the rest of the line has moved left
    size_t from = begin;
    bool added = false;
    while (last > kLineLimit + shift) {
        const Candidate *best = nullptr;
        const Candidate *first = nullptr;
        for (const Candidate &candidate : found) {
            if (candidate.next <= from)
                continue;
            if (!first)
                first = &candidate;
            bool fits = placed[candidate.next - 1].end <= kLineLimit + shift;
            if (fits && (!best || candidate.better(*best)))
                best = &candidate;
        }
        if (!best)
            best = first;
        if (!best)
            break;
        size_t target = best->open >= 0 ? placed[best->open + 1].column
                                        : placed[begin].lineIndent + kIndentWidth;
        size_t column = placed[best->next].column;
        requests.breakBefore[best->next] = true;
        added = true;
        from = best->next;
        size_t moved = column > target ? column - target : 0;
        if (moved <= shift)
            break;
        shift = moved;
    }
    return added;
}

bool expandBlock(const std::vector<Item> &items, const std::vector<bool> &oneLine, size_t begin,
                 size_t end, Requests &requests) {
    for (size_t i = begin; i < end; ++i)
        if (oneLine[i] && items[i].partner >= 0 && items[items[i].partner].partner >= 0) {
            requests.expanded[i] = true;
            return true;
        }
    return false;
}

} // namespace

bool splitLongLines(const std::vector<Item> &items, const std::vector<Placed> &placed,
                    Requests &requests) {
    if (compilerMutation() == 1235) // mutation 1235: long lines stay
        return false;
    std::vector<bool> oneLine = inlineBlocks(items, requests);
    bool changed = false;
    size_t begin = 0;
    for (size_t i = 1; i <= items.size(); ++i) {
        if (i < items.size() && !placed[i].breakBefore)
            continue;
        if (codeEnd(items, placed, begin, i) > kLineLimit) {
            if (splitLine(items, placed, begin, i, requests))
                changed = true;
            else if (expandBlock(items, oneLine, begin, i, requests))
                changed = true;
        }
        begin = i;
    }
    return changed;
}

} // namespace saqut::format
