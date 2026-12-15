// Source location: file id + byte range [begin, end). Line/column are not stored, they are computed
// from the SourceFile (issue #311 step 1). Byte offsets refer to the text without the BOM.
#pragma once

#include <cstddef>
#include <cstdint>

namespace saqut::frontend {

struct SourceSpan {
    uint32_t file = 0;
    size_t begin = 0;
    size_t end = 0;

    size_t length() const { return end - begin; }
    bool operator==(const SourceSpan &other) const = default;
};

} // namespace saqut::frontend
