#pragma once

#include <cstdint>

namespace Moxa
{
constexpr uint8_t maxPayloadSize = 128;
constexpr uint8_t maxWordCount = maxPayloadSize / 2;
constexpr uint16_t maxEncodedSize = 2 + 2 * (1 + maxPayloadSize + 2);
constexpr uint32_t interByteTimeout_ms = 50;
}

struct MoxaWords
{
    uint16_t words[Moxa::maxWordCount];
    uint8_t count = 0;
};

class MoxaFrameEncoder
{
public:
    bool begin(uint8_t wordCount);
    bool append(uint16_t word);
    const uint8_t *data() const { return buffer_; }
    uint16_t size() const { return remainingWords_ == 0 ? size_ : 0; }

private:
    void stuff(uint8_t byte);

    uint8_t buffer_[Moxa::maxEncodedSize];
    uint16_t size_ = 0;
    uint16_t crc_ = 0;
    uint8_t remainingWords_ = 0;
};

class MoxaFrameDecoder
{
public:
    // Only publishes words from a complete, CRC-validated frame.
    bool push(uint8_t byte, MoxaWords &frame);
    void reset();
    void expire();
    uint32_t crcErrors() const { return crcErrors_; }
    uint32_t framingErrors() const { return framingErrors_; }
    uint32_t timeouts() const { return timeouts_; }
    uint32_t validFrames() const { return validFrames_; }

private:
    enum class State : uint8_t { WAIT_HIGH, WAIT_LOW, LENGTH, PAYLOAD, CRC_HIGH, CRC_LOW };

    State state_ = State::WAIT_HIGH;
    bool escaped_ = false;
    uint8_t length_ = 0;
    uint8_t index_ = 0;
    uint8_t payload_[Moxa::maxPayloadSize];
    uint16_t crc_ = 0;
    uint16_t receivedCrc_ = 0;
    uint32_t crcErrors_ = 0;
    uint32_t framingErrors_ = 0;
    uint32_t timeouts_ = 0;
    uint32_t validFrames_ = 0;
};
