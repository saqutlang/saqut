// The letter table of a string and the byte offset of a letter (letters.h).
#include "runtime/letters.h"

#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace saqut::rt {

namespace {

struct StringBlock {
    ObjHeader header;
    int64_t length;
    int64_t letters; // -1 while not known
    unsigned char bytes[];

    unsigned char *tail() { return bytes + length; }
    unsigned char *table() { return tail() + kStringTailBytes; }
    bool hasTable() { return tail()[kLetterTableFlag] != 0; }
};
static_assert(sizeof(StringBlock) == 32);

bool startsLetter(unsigned char byte) { return (byte & 0xC0) != 0x80; }

constexpr int64_t kReplacementLetter = 65533; // U+FFFD

// The code point of the `width` bytes at `bytes`, all but the first of them continuation bytes;
// U+FFFD unless they are one well-formed UTF-8 sequence of two to four bytes.
int64_t codePointOf(const unsigned char *bytes, int64_t width) {
    unsigned lead = bytes[0];
    auto low = [&](int i) { return static_cast<unsigned>(bytes[i] & 0x3F); };
    if (width == 2 && lead >= 0xC2 && lead <= 0xDF) // 0xC0 and 0xC1 are overlong
        return (lead & 0x1F) << 6 | low(1);
    if (width == 3 && lead >= 0xE0 && lead <= 0xEF) {
        // mutation 116: a 3-byte sequence takes its lead bits with a 6-bit mask (the 2-byte mask
        // 0x1F would be the same here: bit 4 of a 3-byte lead is always 0)
        unsigned mask = compilerMutation() == 116 ? 0x3F : 0x0F;
        unsigned code = (lead & mask) << 12 | low(1) << 6 | low(2);
        bool surrogate = code >= 0xD800 && code <= 0xDFFF;
        return code >= 0x800 && !surrogate ? code : kReplacementLetter;
    }
    // mutation 118: there is no 4-byte branch
    if (width == 4 && lead >= 0xF0 && lead <= 0xF4 && compilerMutation() != 118) {
        unsigned code = (lead & 0x07) << 18 | low(1) << 12 | low(2) << 6 | low(3);
        return code >= 0x10000 && code <= 0x10FFFF ? code : kReplacementLetter;
    }
    return kReplacementLetter;
}

// The letter starts among 8 bytes, without a branch per byte: a continuation byte (10xxxxxx) has
// bit 7 set and bit 6 clear; the multiplication adds up the eight marks in the top byte.
int64_t startsInWord(const unsigned char *bytes) {
    uint64_t word;
    std::memcpy(&word, bytes, sizeof word);
    uint64_t continuation = word & ~(word << 1) & 0x8080808080808080ULL;
    if (compilerMutation() == 703) // mutation 703: continuation bytes count as letters
        continuation = 0;
    return 8 - static_cast<int64_t>(((continuation >> 7) * 0x0101010101010101ULL) >> 56);
}

int64_t tableEntry(const unsigned char *table, int64_t block) {
    int64_t letters;
    std::memcpy(&letters, table + (block - 1) * 8, sizeof letters);
    return letters;
}

void addTable(StringBlock &string) {
    writeLetterTable(string.bytes, string.length, string.table());
    string.tail()[kLetterTableFlag] = 1;
}

// The last block with at most `letter` letters before it: the letter starts in it or later.
int64_t blockOf(const unsigned char *table, int64_t blocks, int64_t letter) {
    int64_t low = 0;
    int64_t high = blocks;
    while (low < high) {
        int64_t middle = low + (high - low + 1) / 2;
        if (tableEntry(table, middle) <= letter)
            low = middle;
        else
            high = middle - 1;
    }
    return low;
}

// The offset of the start number `letter` (from 0); the text's length when it has only `letter`
// starts, -1 when it has fewer.
int64_t startOffset(StringBlock &string, int64_t letter) {
    int64_t blocks = string.length >> kLetterBlockShift;
    int64_t offset = 0;
    int64_t seen = 0;
    if (blocks > 0 && !string.hasTable() && string.header.rc >= 0)
        addTable(string);
    if (blocks > 0 && string.hasTable()) {
        int64_t block = blockOf(string.table(), blocks, letter);
        if (block > 0) {
            offset = block << kLetterBlockShift;
            seen = tableEntry(string.table(), block);
        }
    }
    // mutation 704: also skips a word whose first letter start is the one looked for
    int64_t reach = compilerMutation() == 704 ? letter + 1 : letter;
    for (; offset + 8 <= string.length; offset += 8) {
        int64_t starts = startsInWord(string.bytes + offset);
        if (seen + starts > reach)
            break;
        seen += starts;
    }
    for (; offset < string.length; ++offset)
        if (startsLetter(string.bytes[offset]) && seen++ == letter)
            return offset;
    return seen == letter ? string.length : -1;
}

// A one letter ASCII string that exists for the whole run: its count is never written
// (RT_IMMORTAL), so every thread may share it. Same layout as StringBlock plus the zero tail.
struct ReadyLetter {
    ObjHeader header;
    int64_t length;
    int64_t letters;
    unsigned char bytes[1 + kStringTailBytes];
};
static_assert(offsetof(ReadyLetter, bytes) == sizeof(StringBlock));

constexpr int kReadyLetters = 128;

constexpr std::array<ReadyLetter, kReadyLetters> makeReadyLetters() {
    std::array<ReadyLetter, kReadyLetters> letters{};
    for (int byte = 0; byte < kReadyLetters; ++byte)
        letters[byte] = {{RT_IMMORTAL, &rt_desc_string}, 1, 1, {static_cast<unsigned char>(byte)}};
    return letters;
}

constinit std::array<ReadyLetter, kReadyLetters> gReadyLetters = makeReadyLetters();

} // namespace

void *readyLetter(unsigned char byte) {
    int index = byte % kReadyLetters;
    if (compilerMutation() == 701) // mutation 701: the neighbour's string is handed out
        index = (byte + 1) % kReadyLetters;
    ReadyLetter &letter = gReadyLetters[index];
    // mutation 700: the ready letter is born counted, so a release frees static memory
    if (compilerMutation() == 700)
        letter.header.rc = 1;
    return &letter;
}

int64_t countLetterStarts(const unsigned char *bytes, int64_t length) {
    int64_t letters = 0;
    for (int64_t i = 0; i < length; ++i)
        letters += startsLetter(bytes[i]);
    return letters;
}

void writeLetterTable(const unsigned char *bytes, int64_t length, unsigned char *table) {
    int64_t letters = 0;
    for (int64_t block = 0; block < length >> kLetterBlockShift; ++block) {
        letters += countLetterStarts(bytes + (block << kLetterBlockShift), kLetterBlockBytes);
        // mutation 450: every entry is one letter short
        int64_t entry = compilerMutation() == 450 ? letters - 1 : letters;
        std::memcpy(table + block * 8, &entry, sizeof entry);
    }
}

void indexLetters(ObjHeader *object) {
    auto &string = *reinterpret_cast<StringBlock *>(object);
    if (string.letters < 0)
        string.letters = countLetterStarts(string.bytes, string.length);
    if (string.letters != string.length && !string.hasTable())
        addTable(string);
}

extern "C" {

// The byte offset of the letter `index` (0 ..= length), -1 when the text has fewer letters.
int32_t rt_string_letter_offset(void *text, int32_t index) {
    stackHeadroom();
    auto &string = *static_cast<StringBlock *>(text);
    // continuation bytes at the very start (invalid UTF-8) are a letter that no byte starts
    int64_t letter = index;
    if (string.length > 0 && !startsLetter(string.bytes[0])) {
        if (index == 0)
            return 0;
        letter -= 1;
    }
    return static_cast<int32_t>(startOffset(string, letter));
}

// The letter that starts at byte `start` (inside the text) and is not one ASCII byte on its own:
// its width in bytes in the high 32 bits, its code point in the low ones.
int64_t rt_string_letter(void *text, int64_t start) {
    stackHeadroom();
    auto &string = *static_cast<StringBlock *>(text);
    int64_t end = start + 1;
    while (end < string.length && !startsLetter(string.bytes[end]))
        ++end;
    return (end - start) << 32 | codePointOf(string.bytes + start, end - start);
}

// What a for-each needs to know before its first round. Counts the letters when the header does not
// have the count yet (as `length` does). -1 when there is a letter for every byte; otherwise the
// byte offset where the rounds stop: the end of the text, or, when it begins with a continuation
// byte and so has one letter less than it has pieces (letters.h), the last byte that starts a
// letter (0 when none does).
int64_t rt_string_loop_entry(void *text) {
    stackHeadroom();
    auto &string = *static_cast<StringBlock *>(text);
    int64_t letters = string.letters;
    if (letters < 0) {
        letters = countLetterStarts(string.bytes, string.length);
        if (string.header.rc >= 0)
            string.letters = letters;
    }
    if (letters == string.length)
        return -1;
    if (startsLetter(string.bytes[0]))
        return string.length;
    for (int64_t end = string.length - 1; end > 0; --end)
        if (startsLetter(string.bytes[end]))
            return end;
    return 0;
}

} // extern "C"

} // namespace saqut::rt
