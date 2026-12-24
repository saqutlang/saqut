// The letters (code points) of a string and where they start (DECISIONS.md K-87).
//
// A letter starts at byte 0 or at a byte that is not a continuation byte and ends before the next
// such byte, or at the end of the text; also in invalid UTF-8. `at` and the for-each both take the
// end from `rt_string_letter`. A string has `length` letters; continuation bytes at its very start
// are letter 0, so the last letter of such a text is out of reach.
//
// A string's block is {rc, desc, len, letters, bytes, tail, table}. The table makes `at` and
// `slice` of a text that is not ASCII independent of its length: entry k (k = 1 ..= len / 256) is
// the number of letters that start before byte k * 256. It has its room in every block (nothing for
// a text under 256 bytes) and is written once, when it is first asked for; the byte
// kLetterTableFlag of the tail says that it is there. A string several threads may read has it
// before they see it.
#pragma once

#include "runtime/rt.h"

#include <cstdint>

namespace saqut::rt {

inline constexpr int kLetterBlockShift = 8; // 256 bytes
inline constexpr int64_t kLetterBlockBytes = int64_t(1) << kLetterBlockShift;
inline constexpr int64_t kLetterTableFlag = 4; // in the tail, behind the zeros a decoder may read

constexpr int64_t letterTableBytes(int64_t length) {
    return (length >> kLetterBlockShift) * static_cast<int64_t>(sizeof(int64_t));
}

// Every byte that is not a continuation byte (10xxxxxx) starts a letter, also in invalid UTF-8.
int64_t countLetterStarts(const unsigned char *bytes, int64_t length);
// Fills the `letterTableBytes(length)` bytes at `table`, which need no alignment.
void writeLetterTable(const unsigned char *bytes, int64_t length, unsigned char *table);

// The immortal one letter string of the ASCII byte `byte` (0 .. 127): no allocation, never counted.
void *readyLetter(unsigned char byte);

// The letter count and the table of a string that several threads will read: none of them writes.
void indexLetters(ObjHeader *string);

} // namespace saqut::rt
