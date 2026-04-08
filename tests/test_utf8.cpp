#include "utf8.h"
#include <cassert>
#include <cstdint>
#include <iostream>

int main() {
    {
        Utf8 buf[16] = {0};

        Utf8 *end = WriteUtf8(buf, 56426, buf + sizeof(buf));
        // for(int i = 0; i < 16; i++){
        //     std::cout << static_cast<int>(buf[i]) << std::endl;
        // }

        const Utf8 *ptr = buf;

        uint32_t roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));

        std::cout << roundtrip << std::endl;
        assert(roundtrip == 56426); // this fails: roundtrip becomes 65533

        // UTF16 Surrogate code pairs
        ptr = buf;
        end = WriteUtf8(buf, 0xD800, buf + sizeof(buf));
        roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));
        assert(roundtrip == 0xD800);

        ptr = buf;
        end = WriteUtf8(buf, 0xD9FF, buf + sizeof(buf));
        roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));
        assert(roundtrip == 0xD9FF);

        ptr = buf;
        end = WriteUtf8(buf, 0xDFFF, buf + sizeof(buf));
        roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));
        assert(roundtrip == 0xDFFF);

        // non characters
        ptr = buf;
        end = WriteUtf8(buf, 0xFDD0, buf + sizeof(buf));
        roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));
        assert(roundtrip == 0xFDD0);

        ptr = buf;
        end = WriteUtf8(buf, 0xFACF, buf + sizeof(buf));
        roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));
        assert(roundtrip == 0xFACF);

        ptr = buf;
        end = WriteUtf8(buf, 0xFDEF, buf + sizeof(buf));
        roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));
        assert(roundtrip == 0xFDEF);

        // reserved?
        ptr = buf;
        end = WriteUtf8(buf, 0xFFFE, buf + sizeof(buf));
        roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));
        assert(roundtrip == 0xFFFE);

        ptr = buf;
        end = WriteUtf8(buf, 0xFFFF, buf + sizeof(buf));
        roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, end));
        assert(roundtrip == 0xFFFF);
    }
    // CHECKING OVERLONG CHARACTERS
    {
        Utf8 buf[16] = {0};
        buf[0] = 0xC0;
        buf[1] = 0xAF;
        // 2 byte overlong sequence for slash
        const Utf8 *ptr = buf;
        uint32_t roundtrip = static_cast<uint32_t>(ReadUtf8Integer(&ptr, buf + 16));
        assert(roundtrip == 47);
    }
}
