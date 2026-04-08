#include "utf8.h"
#include <cassert>
#include <stdio.h>

// U-00000000 - U-0000007F:   0xxxxxxx 7 bits
#define type1_lower_bound 0b00000000
#define type1_mask 0b10000000

// U-00000080 - U-000007FF:   110xxxxx 10xxxxxx 11 bits
#define type2_lower_bound 0b11000000
#define type2_mask 0b11100000
#define type2_inv_mask 0b00011111

// U-00000800 - U-0000FFFF:   1110xxxx 10xxxxxx 10xxxxxx 16 bits
#define type3_lower_bound 0b11100000
#define type3_mask 0b11110000

// U-00010000 - U-001FFFFF:   11110xxx 10xxxxxx 10xxxxxx 10xxxxxx 21 bits
#define type4_lower_bound 0b11110000
#define type4_mask 0b11111000

// U-00200000 - U-03FFFFFF:   111110xx 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx 26 bits
#define type5_lower_bound 0b11111000
#define type5_mask 0b11111100

// U+04000000 – U+7FFFFFFF : 1111110x 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx (31 bits)
#define type6_lower_bound 0b11111100
#define type6_mask 0b11111110

// U+08000000 – U+FFFFFFFF : 11111110 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx (36
// bits)
#define type7_lower_bound 0b11111110
#define type7_mask 0b11111111

// Body byte: 10xxxxxx
#define body_lower_bound 0b10000000
#define body_mask 0b11000000
#define body_inv_mask 0b00111111

#define max_utf_encoding_len 6
#define num_utf8_body_bits 6
#define min_multi_len 2

// Utf16 marcro
#define surrogate_mask 0b1111111111
#define surrogate_pref_mask 0b1111110000000000

#define is_surrogate_pair(p, bound)                                                                \
    (bound == nullptr || p + 1 < bound) && ((*p & 0b1111110000000000) == 0xD800) &&                \
        ((*(p + 1) & 0b1111110000000000) == 0xDC00)

size_t SizeOfUtf8(Unicode c) {
    if (c <= 0x7F) {
        return 1;
    }
    if (c <= 0x7FF) {
        return 2;
    }
    if (c <= 0xFFFF) {
        return 3;
    }
    if (c <= 0x1FFFFF) {
        return 4;
    }
    if (c <= 0x3FFFFFF) {
        return 5;
    }
    if (c <= 0x7FFFFFFF) {
        return 6;
    }
    return 3;
}

size_t SizeOfUtf16(Unicode c) {
    if (c <= 0xFFFF) // 0x0000 through 0xFFFF
    {
        return 2;
    }
    if (c <= 0x10FFFF) // 0x010000 through 0x10FFFF
    {
        return 4;
    }
    return 2; // 0x110000 and above because it will be represented as replacement character
}

size_t IndicatedLength(const Utf8 *p) {
    const auto curr = *p;
    if (curr < type1_mask) {
        return 1;
    }
    if ((curr & type2_mask) == type2_lower_bound) {
        return 2;
    }
    if ((curr & type3_mask) == type3_lower_bound) {
        return 3;
    }
    if ((curr & type4_mask) == type4_lower_bound) {
        return 4;
    }
    if ((curr & type5_mask) == type5_lower_bound) {
        return 5;
    }
    if ((curr & type6_mask) == type6_lower_bound) {
        return 6;
    }
    if (curr == type7_lower_bound) {
        return 7;
    }
    return 1;
}

inline Unicode ReadUtf8Helper(const Utf8 **p, const Utf8 *bound, bool is_integer) {
    const Utf8 *&ptr = *p;
    if (bound && ptr >= bound) {
        return 0;
    }
    const Utf8 first = *ptr;
    ++ptr;
    if (first < type1_mask) {
        return first;
    }

#define checkAndReplace(len)                                                                       \
    if (bound && ptr + len > bound) {                                                              \
        ptr = bound;                                                                               \
        return ReplacementCharacter;                                                               \
    }

#define addAndIncr()                                                                               \
    curr = *ptr;                                                                                   \
    if ((curr & body_mask) != body_lower_bound) {                                                  \
        return ReplacementCharacter;                                                               \
    }                                                                                              \
    c = (c << num_utf8_body_bits) | (curr & body_inv_mask);                                        \
    ++ptr;

    Unicode c;
    Utf8 curr;

    if ((first & type2_mask) == type2_lower_bound) {
        checkAndReplace(1);
        c = first & 0b00011111; // Getting header byte
        addAndIncr();
        if (is_integer) {
            return c;
        }
        return c <= 0x7F ? ReplacementCharacter : c;
    }
    if ((first & type3_mask) == type3_lower_bound) {
        checkAndReplace(2);
        c = first & 0b00001111;
        addAndIncr();
        addAndIncr();
        if (!is_integer && (c <= 0x7FF || (0xD800 <= c && c <= 0xDFFF) ||
                            (0xFDD0 <= c && c <= 0xFDEF) || c == 0xFFFE || c == 0xFFFF)) {
            return ReplacementCharacter;
        }
        return c;
    }
    if ((first & type4_mask) == type4_lower_bound) {
        checkAndReplace(3);
        c = first & 0b00000111;
        addAndIncr();
        addAndIncr();
        addAndIncr();
        if (is_integer) {
            return c;
        }
        return c <= 0xFFFF ? ReplacementCharacter : c;
    }
    if ((first & type5_mask) == type5_lower_bound) {
        checkAndReplace(4);
        c = first & 0b00000011;
        addAndIncr();
        addAndIncr();
        addAndIncr();
        addAndIncr();
        if (is_integer) {
            return c;
        }
        return c <= 0x1FFFFF ? ReplacementCharacter : c;
    }
    if ((first & type6_mask) == type6_lower_bound) {
        checkAndReplace(5);
        c = first & 0b00000001;
        addAndIncr();
        addAndIncr();
        addAndIncr();
        addAndIncr();
        addAndIncr();
        if (is_integer) {
            return c;
        }
        return c <= 0x3FFFFFF ? ReplacementCharacter : c;
    }
    if (first == type7_lower_bound) {
        checkAndReplace(6);
        c = first & 0b00000000;
        addAndIncr();
        addAndIncr();
        addAndIncr();
        addAndIncr();
        addAndIncr();
        addAndIncr();
        if (is_integer) {
            return c;
        }
        return c <= 0x7FFFFFF ? ReplacementCharacter : c;
    }
    return ReplacementCharacter;
}

Unicode ReadUtf8(const Utf8 **p, const Utf8 *bound) { return ReadUtf8Helper(p, bound, false); }

Unicode ReadUtf8Integer(const Utf8 **p, const Utf8 *bound) {
    return ReadUtf8Helper(p, bound, true);
}

const Utf8 *PreviousUtf8(const Utf8 *p, const Utf8 *bound) {
#define is_valid_body(p) ((*p & body_mask) == body_lower_bound)

    if (bound != nullptr) {
        while (--p >= bound) {
            if (!is_valid_body(p)) {
                return p;
            }
        }
        return bound;
    }
    while (is_valid_body(--p)) {
    }
    return p;
}

Utf8 *WriteUtf8(Utf8 *p, Unicode c, Utf8 *bound) {
    if (bound != nullptr && p >= bound) {
        return p;
    }

    if (c > 0x7FFFFFFF) {
        c = ReplacementCharacter;
    }

#define checkBounds(i)                                                                             \
    if (p + i > bound)                                                                             \
        return p;

    if (c <= 0x7F) {
        checkBounds(1);
        *p = c;
        return p + 1;
    }
    if (c <= 0x7FF) {
        checkBounds(2);
        p[1] = body_lower_bound | (body_inv_mask & c);
        *p = (c >> 6) | 0b11000000;
        return p + 2;
    }
    if (c <= 0xFFFF) {
        checkBounds(3);
        p[2] = body_lower_bound | (body_inv_mask & c);
        p[1] = body_lower_bound | (body_inv_mask & (c >> 6));
        *p = (c >> 12) | 0b11100000;
        return p + 3;
    }
    if (c <= 0x1FFFFF) {
        checkBounds(4);
        p[3] = body_lower_bound | (body_inv_mask & c);
        p[2] = body_lower_bound | (body_inv_mask & (c >> 6));
        p[1] = body_lower_bound | (body_inv_mask & (c >> 12));
        *p = (c >> 18) | 0b11110000;
        return p + 4;
    }
    if (c <= 0x3FFFFFF) {
        checkBounds(5);
        p[4] = body_lower_bound | (body_inv_mask & c);
        p[3] = body_lower_bound | (body_inv_mask & (c >> 6));
        p[2] = body_lower_bound | (body_inv_mask & (c >> 12));
        p[1] = body_lower_bound | (body_inv_mask & (c >> 18));
        *p = (c >> 24) | 0b11111000;
        return p + 5;
    }
    if (c <= 0x7FFFFFFF) {
        checkBounds(6);
        p[5] = body_lower_bound | (body_inv_mask & c);
        p[4] = body_lower_bound | (body_inv_mask & (c >> 6));
        p[3] = body_lower_bound | (body_inv_mask & (c >> 12));
        p[2] = body_lower_bound | (body_inv_mask & (c >> 18));
        p[1] = body_lower_bound | (body_inv_mask & (c >> 24));
        *p = (c >> 30) | 0b11111100;
        return p + 6;
    }
    checkBounds(7);
    p[6] = body_lower_bound | (body_inv_mask & c);
    p[5] = body_lower_bound | (body_inv_mask & (c >> 6));
    p[4] = body_lower_bound | (body_inv_mask & (c >> 12));
    p[3] = body_lower_bound | (body_inv_mask & (c >> 18));
    p[2] = body_lower_bound | (body_inv_mask & (c >> 24));
    p[1] = body_lower_bound | (body_inv_mask & (c >> 30));
    *p = (c >> 36) | 0b11111110;
    return p + 7;
}

Unicode ReadUtf16(const Utf16 **p, const Utf16 *bound) {
    const Utf16 *&ptr = *p;
    if (bound != nullptr && ptr >= bound) {
        return 0;
    }
    const Utf16 first = *ptr++;
    if ((first & surrogate_pref_mask) == 0xD800) { // high surrogate found
        if (bound == nullptr || ptr < bound) {
            const Utf16 second = *ptr;
            if ((second & surrogate_pref_mask) == 0xDC00) {
                // high-low surrogate pair found
                ++ptr;
                return (static_cast<Unicode>(first & surrogate_mask) << 10) |
                       (second & surrogate_mask) | 0x10000;
            }
        }
    }
    return static_cast<Unicode>(first);
}

Utf16 *WriteUtf16(Utf16 *p, Unicode c, Utf16 *bound) {
    if (bound != nullptr && p >= bound) {
        return p;
    }

    if (c > 0x10ffff) {
        c = ReplacementCharacter;
    }

    if (c <= 0xFFFF) {
        *p = static_cast<Utf16>(c);
        return p + 1;
    }

    if (p + 1 >= bound) {
        return p;
    }
    c -= 0x10000;
    p[0] = 0xd800 | static_cast<Utf16>(c >> 10);
    p[1] = 0xdc00 | static_cast<Utf16>(c & 0b1111111111);

    return p + 2;
}

inline Unicode GetUtf8Helper(const Utf8 *p, const Utf8 *bound, bool is_integer) {
    const Utf8 *ptr = p;
    if (bound && ptr >= bound) {
        return 0;
    }
    const Utf8 first = *ptr++;
    if (first < type1_mask) {
        return first;
    }

#define checkAndReplaceG(len)                                                                      \
    if (bound && p + len > bound) {                                                                \
        return ReplacementCharacter;                                                               \
    }

#define addAndIncrG()                                                                              \
    curr = *ptr;                                                                                   \
    if ((curr & body_mask) != body_lower_bound) {                                                  \
        return ReplacementCharacter;                                                               \
    }                                                                                              \
    ++ptr;                                                                                         \
    c = (c << num_utf8_body_bits) | (curr & body_inv_mask);

    Unicode c;
    Utf8 curr;

    if ((first & type2_mask) == type2_lower_bound) {
        checkAndReplaceG(2);
        c = first & 0b00011111; // Getting header byte
        addAndIncrG();
        if (is_integer) {
            return c;
        }
        return c <= 0x7F ? ReplacementCharacter : c;
    }
    if ((first & type3_mask) == type3_lower_bound) {
        checkAndReplaceG(3);
        c = first & 0b00001111;
        addAndIncrG();
        addAndIncrG();
        if (!is_integer && (c <= 0x7FF || (0xD800 <= c && c <= 0xDFFF) ||
                            (0xFDD0 <= c && c <= 0xFDEF) || c == 0xFFFE || c == 0xFFFF)) {
            return ReplacementCharacter;
        }
        return c;
    }
    if ((first & type4_mask) == type4_lower_bound) {
        checkAndReplaceG(4);
        c = first & 0b00000111;
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        if (is_integer) {
            return c;
        }
        return c <= 0xFFFF ? ReplacementCharacter : c;
    }
    if ((first & type5_mask) == type5_lower_bound) {
        checkAndReplaceG(5);
        c = first & 0b00000011;
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        if (is_integer) {
            return c;
        }
        return c <= 0x1FFFFF ? ReplacementCharacter : c;
    }
    if ((first & type6_mask) == type6_lower_bound) {
        checkAndReplaceG(6);
        c = first & 0b00000001;
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        if (is_integer) {
            return c;
        }
        return c <= 0x3FFFFFF ? ReplacementCharacter : c;
    }
    if ((first & type7_mask) == type7_lower_bound) {
        checkAndReplaceG(7);
        c = first & 0b00000000;
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        addAndIncrG();
        if (is_integer) {
            return c;
        }
        return c <= 0x7FFFFFFFF ? ReplacementCharacter : c;
    }
    return ReplacementCharacter;
}

Unicode GetUtf8(const Utf8 *p, const Utf8 *bound) { return GetUtf8Helper(p, bound, false); }

Unicode GetUtf8Integer(const Utf8 *p, const Utf8 *bound) { return GetUtf8Helper(p, bound, true); }

Unicode GetUtf16(const Utf16 *p, const Utf16 *bound) {
    if (bound != nullptr && p >= bound) {
        return 0;
    }

    const Utf16 first = *p;
    if ((first & surrogate_pref_mask) == 0xD800) { // high surrogate found
        if (bound == nullptr || p + 1 < bound) {
            const Utf16 second = *(p + 1);
            if ((second & surrogate_pref_mask) == 0xDC00) {
                // high-low surrogate pair found
                return (static_cast<Unicode>(first & surrogate_mask) << 10) |
                       (second & surrogate_mask) | 0x10000;
            }
        }
    }
    return static_cast<Unicode>(first);
}

const Utf8 *NextUtf8(const Utf8 *p, const Utf8 *bound) {
#define checkAndReplaceN(len)                                                                      \
    if (bound && p + len > bound) {                                                                \
        return bound;                                                                              \
    }

#define addAndIncrN()                                                                              \
    curr = *p;                                                                                     \
    if ((curr & body_mask) != body_lower_bound) {                                                  \
        return p;                                                                                  \
    }                                                                                              \
    ++p;

    if (bound && p >= bound) {
        return p;
    }
    const Utf8 first = *p++;
    if (first < type1_mask) {
        return p;
    }

    Utf8 curr;

    if ((first & type2_mask) == type2_lower_bound) {
        checkAndReplaceN(1);
        addAndIncrN();
    } else if ((first & type3_mask) == type3_lower_bound) {
        checkAndReplaceN(2);
        addAndIncrN();
        addAndIncrN();
    } else if ((first & type4_mask) == type4_lower_bound) {
        checkAndReplaceN(3);
        addAndIncrN();
        addAndIncrN();
        addAndIncrN();
    } else if ((first & type5_mask) == type5_lower_bound) {
        checkAndReplaceN(4);
        addAndIncrN();
        addAndIncrN();
        addAndIncrN();
        addAndIncrN();
    } else if ((first & type6_mask) == type6_lower_bound) {
        checkAndReplaceN(5);
        addAndIncrN();
        addAndIncrN();
        addAndIncrN();
        addAndIncrN();
        addAndIncrN();
    }
    return p;
}

const Utf16 *NextUtf16(const Utf16 *p, const Utf16 *bound) {
    if (bound != nullptr && p >= bound) {
        return p;
    }

    const Utf16 first = *p;
    if ((first & surrogate_pref_mask) == 0xD800) { // high surrogate found
        if (bound == nullptr || p + 1 < bound) {
            const Utf16 second = *(p + 1);
            if ((second & surrogate_pref_mask) == 0xDC00) {
                // high-low surrogate pair found
                return p + 2;
            }
        }
    }
    return p + 1;
}