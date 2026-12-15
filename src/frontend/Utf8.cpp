// Strict UTF-8 validation (RFC 3629 table).
#include "frontend/Utf8.h"

#include "frontend/FrontendMutation.h"

namespace saqut::frontend {

namespace {

bool inRange(unsigned char byte, unsigned char low, unsigned char high) {
    return byte >= low && byte <= high;
}

} // namespace

size_t utf8SequenceLength(std::string_view text, size_t position) {
    auto at = [&](size_t offset) -> int {
        return position + offset < text.size() ? static_cast<unsigned char>(text[position + offset])
                                               : -1;
    };
    int lead = at(0);
    if (lead < 0)
        return 0;
    if (lead < 0x80)
        return 1;
    // The allowed range of the second byte depends on the lead byte (overlong / surrogate /
    // out-of-range are forbidden).
    unsigned char secondLow = 0x80, secondHigh = 0xBF;
    size_t length = 0;
    if (inRange(lead, 0xC2, 0xDF)) {
        length = 2;
    } else if (lead == 0xE0) {
        length = 3;
        secondLow = 0xA0;
    } else if (lead == 0xED) {
        length = 3;
        secondHigh = 0x9F;
    } else if (inRange(lead, 0xE1, 0xEF)) {
        length = 3;
    } else if (lead == 0xF0) {
        length = 4;
        secondLow = 0x90;
    } else if (lead == 0xF4) {
        length = 4;
        secondHigh = 0x8F;
    } else if (inRange(lead, 0xF1, 0xF3)) {
        length = 4;
    } else {
        return 0;
    }
    // Mutation 7: no second-byte range check (overlong/surrogate sequences are accepted).
    if (frontendMutation() == 7) {
        secondLow = 0x80;
        secondHigh = 0xBF;
    }
    int second = at(1);
    if (second < 0 || !inRange(static_cast<unsigned char>(second), secondLow, secondHigh))
        return 0;
    for (size_t i = 2; i < length; ++i) {
        int next = at(i);
        if (next < 0 || !inRange(static_cast<unsigned char>(next), 0x80, 0xBF))
            return 0;
    }
    return length;
}

} // namespace saqut::frontend
