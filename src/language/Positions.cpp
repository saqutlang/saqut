#include "language/Positions.h"

#include <algorithm>

namespace saqut::language {

namespace {

struct Unit {
    size_t bytes;
    uint32_t units;
};

// The character starting at `at`; a byte that starts no complete sequence counts as one unit.
Unit characterAt(std::string_view text, size_t at) {
    auto lead = static_cast<unsigned char>(text[at]);
    size_t length = lead >= 0xF0 && lead <= 0xF4   ? 4
                    : lead >= 0xE0 && lead <= 0xEF ? 3
                    : lead >= 0xC2 && lead <= 0xDF ? 2
                                                   : 1;
    if (at + length > text.size())
        return {1, 1};
    for (size_t i = 1; i < length; ++i)
        if ((static_cast<unsigned char>(text[at + i]) & 0xC0) != 0x80)
            return {1, 1};
    return {length, length == 4 ? 2u : 1u};
}

} // namespace

LineIndex::LineIndex(std::string_view text) : text_(text) {
    starts_.push_back(0);
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] == '\n' || (text[i] == '\r' && (i + 1 == text.size() || text[i + 1] != '\n')))
            starts_.push_back(i + 1);
}

size_t LineIndex::lineEnd(size_t line) const {
    if (line + 1 == starts_.size())
        return text_.size();
    size_t end = starts_[line + 1] - 1;
    if (text_[end] == '\n' && end > starts_[line] && text_[end - 1] == '\r')
        --end;
    return end;
}

size_t LineIndex::offsetAt(Position position) const {
    if (position.line >= starts_.size())
        return text_.size();
    size_t at = starts_[position.line];
    size_t end = lineEnd(position.line);
    uint32_t character = 0;
    while (at < end) {
        Unit unit = characterAt(text_, at);
        if (character + unit.units > position.character)
            break;
        character += unit.units;
        at += unit.bytes;
    }
    return at;
}

Position LineIndex::positionAt(size_t offset) const {
    offset = std::min(offset, text_.size());
    size_t line = std::upper_bound(starts_.begin(), starts_.end(), offset) - starts_.begin() - 1;
    size_t stop = std::min(offset, lineEnd(line));
    Position position{static_cast<uint32_t>(line), 0};
    for (size_t at = starts_[line]; at < stop;) {
        Unit unit = characterAt(text_, at);
        if (at + unit.bytes > stop)
            break;
        position.character += unit.units;
        at += unit.bytes;
    }
    return position;
}

} // namespace saqut::language
