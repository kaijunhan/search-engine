#include "utf8.h"
#include <cassert>
#include <cstdint>
#include <iostream>

int main() {
    Utf8 buf[16] = {0};

    Utf8 *end = WriteUtf8(buf, 56426, buf + sizeof(buf));
    for(int i = 0; i < 16; i++){
        std::cout << static_cast<int>(buf[i]) << std::endl;
    }

    const Utf8 *ptr = buf;

    uint32_t roundtrip = static_cast<uint32_t>(ReadUtf8(&ptr, end));
    
    std::cout << roundtrip << std::endl;
    assert(roundtrip == 56426); // this fails: roundtrip becomes 65533
}
