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

} // extern "C"

} // namespace saqut::rt
