/*
MIT License

Copyright (c) 2026 Torsten Steitz

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

// Writes three digits at a time, front to back, without counting digits first.
//
// - A 4 KB table holds the digits of 0..999 and, in the fourth byte, the number
//   of leading zeros. The first group is shifted by that number, so values
//   below 1000 need no branch on their length.
// - Up to nine digits are scaled once to a 32.32 fixed-point number. The integer
//   part is the first group, each multiplication by 1000 yields the next one.
//   The fixed-point idea is James Anhalt's, see itoa_jeaiii.cpp.
// - Longer values are split into blocks of nine digits.
//
// Each group is stored with a 4-byte write. The surplus byte is overwritten by
// the next group or by the terminating null.

// The table entries are stored as whole words, which needs little-endian.
#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__

#include <stdint.h>
#include <string.h>
#include "test.h"

namespace {

struct DigitTriplets {
    uint32_t entry[1000];

    constexpr DigitTriplets() : entry() {
        for (uint32_t i = 0; i < 1000; ++i) {
            entry[i] = ('0' + i / 100) |
                       (('0' + i / 10 % 10) << 8) |
                       (('0' + i % 10) << 16) |
                       ((i < 10 ? 2u : i < 100 ? 1u : 0u) << 24);
        }
    }
};

alignas(64) constexpr DigitTriplets kTriplets;

const uint32_t kBlock = 1000000000;

// All functions return the position behind the last digit.

// value < 1000, always 3 digits
inline char* PutTriplet(char* p, uint64_t value) {
    memcpy(p, &kTriplets.entry[value], 4);
    return p + 3;
}

// value < 1000, no leading zeros
inline char* PutLeadTriplet(char* p, uint64_t value) {
    uint32_t digits = kTriplets.entry[value];
    const uint32_t zeros = digits >> 24;
    digits >>= 8 * zeros;
    memcpy(p, &digits, 4);
    return p + 3 - zeros;
}

inline char* PutNextTriplet(char* p, uint64_t& fixed) {
    fixed = (fixed & 0xFFFFFFFFu) * 1000;
    return PutTriplet(p, fixed >> 32);
}

// value / 10^6 as 32.32 fixed-point number, value < 10^9. The factor is
// 2^52 / 10^6 rounded up; + 1 makes up for the bits shifted out.
inline uint64_t Scale9(uint64_t value) {
    return (value * 4503599628u >> 20) + 1;
}

// value < 10^9, always 9 digits
inline char* PutBlock9(char* p, uint64_t value) {
    uint64_t fixed = Scale9(value);
    p = PutTriplet(p, fixed >> 32);
    p = PutNextTriplet(p, fixed);
    return PutNextTriplet(p, fixed);
}

// value < 10^9, no leading zeros
inline char* PutLeadBlock9(char* p, uint64_t value) {
    if (value < 1000)
        return PutLeadTriplet(p, value);

    if (value < 1000000) {
        uint64_t fixed = value * 4294968u;  // 2^32 / 1000, rounded up
        p = PutLeadTriplet(p, fixed >> 32);
        return PutNextTriplet(p, fixed);
    }

    uint64_t fixed = Scale9(value);
    p = PutLeadTriplet(p, fixed >> 32);
    p = PutNextTriplet(p, fixed);
    return PutNextTriplet(p, fixed);
}

inline char* Put(char* p, uint32_t value) {
    if (value < kBlock)
        return PutLeadBlock9(p, value);

    const uint32_t high = value / kBlock;  // 4 at most
    *p++ = static_cast<char>('0' + high);
    return PutBlock9(p, value - high * kBlock);
}

inline char* Put(char* p, uint64_t value) {
    if (value < kBlock)
        return PutLeadBlock9(p, value);

    const uint64_t high = value / kBlock;
    const uint64_t low = value - high * kBlock;

    if (high < kBlock) {
        p = PutLeadBlock9(p, high);
    } else {
        const uint64_t top = high / kBlock;  // 18 at most
        p = PutLeadTriplet(p, top);
        p = PutBlock9(p, high - top * kBlock);
    }
    return PutBlock9(p, low);
}

}  // namespace

void u32toa_triplet(uint32_t value, char* buffer) {
    *Put(buffer, value) = '\0';
}

void i32toa_triplet(int32_t value, char* buffer) {
    // Always write the sign, but step over it only if value is negative: no
    // branch to mispredict. Idea by Tobi Schluter (zmij).
    const bool negative = value < 0;
    const uint32_t u = static_cast<uint32_t>(value);
    *buffer = '-';
    buffer += negative;
    u32toa_triplet(negative ? 0 - u : u, buffer);
}

void u64toa_triplet(uint64_t value, char* buffer) {
    *Put(buffer, value) = '\0';
}

void i64toa_triplet(int64_t value, char* buffer) {
    // See i32toa_triplet.
    const bool negative = value < 0;
    const uint64_t u = static_cast<uint64_t>(value);
    *buffer = '-';
    buffer += negative;
    u64toa_triplet(negative ? 0 - u : u, buffer);
}

REGISTER_TEST(triplet);

#endif
