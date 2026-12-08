#include "Crypto.h"

uint16_t Crypto::calculateCRC(const uint8_t *data, uint16_t length, uint16_t crc)
{
    // CRC-16/CCITT-FALSE, polynomial 0x1021, four bits per lookup.
    static constexpr uint16_t remainders[] = {
        0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
        0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF
    };
    for (uint16_t i = 0; i < length; ++i)
    {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        crc = static_cast<uint16_t>((crc << 4) ^ remainders[crc >> 12]);
        crc = static_cast<uint16_t>((crc << 4) ^ remainders[crc >> 12]);
    }

    return crc;
}
