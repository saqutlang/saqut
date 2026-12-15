// SourceFile: loading (BOM, UTF-8, NUL), line table and position computation (issue #311 step 1).
#include "frontend/SourceFile.h"

#include "frontend/Diagnostic.h"
#include "frontend/FrontendMutation.h"
#include "frontend/Utf8.h"

#include <algorithm>

namespace saqut::frontend {

namespace {

constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";

std::string hexByte(unsigned char byte) {
    static const char digits[] = "0123456789ABCDEF";
    return std::string("0x") + digits[byte >> 4] + digits[byte & 15];
}

// An invalid byte and the stray continuation bytes after it form one diagnostic (prevents a flood).
void validateText(std::string_view text, uint32_t id, DiagnosticSink &sink) {
    size_t position = 0;
    while (position < text.size()) {
        unsigned char byte = static_cast<unsigned char>(text[position]);
        if (byte == 0 && frontendMutation() != 6) {
            sink.error(DiagnosticCode::NullByte, {id, position, position + 1},
                       "the source contains a NUL byte", "remove the NUL byte");
            ++position;
            continue;
        }
        size_t length = utf8SequenceLength(text, position);
        if (length > 0) {
            position += length;
            continue;
        }
        size_t end = position + 1;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
            ++end;
        sink.error(DiagnosticCode::InvalidUtf8, {id, position, end},
                   "invalid UTF-8 byte sequence (" + hexByte(byte) + "); the source must be UTF-8",
                   "save the file as UTF-8");
        position = end;
    }
}

} // namespace

SourceFile::SourceFile(std::string name, std::string text, uint32_t id)
    : name_(std::move(name)), text_(std::move(text)), id_(id) {
    buildLineTable();
}

SourceFile SourceFile::load(std::string name, std::string_view bytes, DiagnosticSink &sink,
                            uint32_t id) {
    if (bytes.starts_with(kByteOrderMark) && frontendMutation() != 4)
        bytes.remove_prefix(kByteOrderMark.size());
    validateText(bytes, id, sink);
    return SourceFile(std::move(name), std::string(bytes), id);
}

void SourceFile::buildLineTable() {
    lineStarts_.clear();
    lineStarts_.push_back(0);
    for (size_t i = 0; i < text_.size(); ++i) {
        char c = text_[i];
        if (c == '\r') {
            bool pair = i + 1 < text_.size() && text_[i + 1] == '\n';
            // Mutation 1: a lone CR is not a line break. Mutation 2: CRLF counts as two line
            // breaks.
            if (!pair && frontendMutation() == 1)
                continue;
            if (pair && frontendMutation() != 2)
                ++i;
            lineStarts_.push_back(i + 1);
        } else if (c == '\n') {
            lineStarts_.push_back(i + 1);
        }
    }
}

std::string_view SourceFile::lineText(size_t line) const {
    size_t begin = lineStart(line);
    size_t end = line < lineStarts_.size() ? lineStarts_[line] : text_.size();
    while (end > begin && (text_[end - 1] == '\n' || text_[end - 1] == '\r'))
        --end;
    return std::string_view(text_).substr(begin, end - begin);
}

LineColumn SourceFile::lineColumn(size_t offset) const {
    offset = std::min(offset, text_.size());
    // If a line starts exactly at `offset` it is that line; hence one step back from upper_bound.
    auto it = std::upper_bound(lineStarts_.begin(), lineStarts_.end(), offset);
    if (frontendMutation() == 5)
        it = std::lower_bound(lineStarts_.begin(), lineStarts_.end(), offset);
    size_t index = static_cast<size_t>(it - lineStarts_.begin());
    if (index > 0)
        --index;
    size_t column = offset - lineStarts_[index] + (frontendMutation() == 3 ? 0 : 1);
    return {index + 1, column};
}

} // namespace saqut::frontend
