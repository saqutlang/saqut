// Kaynak konumu: dosya kimliği + bayt aralığı [begin, end). Satır/sütun saklanmaz, SourceFile'dan
// hesaplanır (issue #311 adım 1). Bayt kaymaları BOM'suz metne göredir.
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
