#pragma once

#include <cstdint>

class Crypto
{
public:
    static uint16_t calculateCRC(const uint8_t *data, uint16_t length,
                                 uint16_t crc = 0xFFFF);
};
