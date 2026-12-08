#include "MoxaFrame.h"
#include "Crypto.h"

namespace
{
constexpr uint8_t sofHigh = 0xA5;
constexpr uint8_t sofLow = 0x5A;
constexpr uint8_t escape = 0x7D;
constexpr uint8_t escapeMask = 0x20;

bool needsStuffing(uint8_t byte)
{
    return byte == sofHigh || byte == sofLow || byte == escape;
}
}

bool MoxaFrameEncoder::begin(uint8_t wordCount)
{
    size_ = 0;
    remainingWords_ = 0;
    if (wordCount == 0 || wordCount > Moxa::maxWordCount)
        return false;

    const uint8_t length = wordCount * 2;
    buffer_[size_++] = sofHigh;
    buffer_[size_++] = sofLow;
    stuff(length);
    crc_ = Crypto::calculateCRC(&length, 1);
    remainingWords_ = wordCount;
    return true;
}

bool MoxaFrameEncoder::append(uint16_t word)
{
    if (remainingWords_ == 0)
        return false;

    const uint8_t bytes[] = {static_cast<uint8_t>(word >> 8), static_cast<uint8_t>(word)};
    crc_ = Crypto::calculateCRC(bytes, sizeof(bytes), crc_);
    stuff(bytes[0]);
    stuff(bytes[1]);
    if (--remainingWords_ == 0)
    {
        stuff(static_cast<uint8_t>(crc_ >> 8));
        stuff(static_cast<uint8_t>(crc_));
    }
    return true;
}

void MoxaFrameEncoder::stuff(uint8_t byte)
{
    if (needsStuffing(byte))
    {
        buffer_[size_++] = escape;
        byte ^= escapeMask;
    }
    buffer_[size_++] = byte;
}

void MoxaFrameDecoder::reset()
{
    state_ = State::WAIT_HIGH;
    escaped_ = false;
}

void MoxaFrameDecoder::expire()
{
    if (state_ != State::WAIT_HIGH)
    {
        ++timeouts_;
        reset();
    }
}

bool MoxaFrameDecoder::push(uint8_t byte, MoxaWords &frame)
{
    if (byte == sofHigh)
    {
        // A raw A5 cannot occur in a valid body, even after an escape byte.
        if (state_ != State::WAIT_HIGH && state_ != State::WAIT_LOW)
            ++framingErrors_;
        state_ = State::WAIT_LOW;
        escaped_ = false;
        return false;
    }
    if (state_ == State::WAIT_LOW)
    {
        state_ = byte == sofLow ? State::LENGTH : State::WAIT_HIGH;
        return false;
    }
    if (state_ == State::WAIT_HIGH)
        return false;

    if (escaped_)
    {
        escaped_ = false;
        byte ^= escapeMask;
        if (!needsStuffing(byte))
        {
            ++framingErrors_;
            reset();
            return false;
        }
    }
    else if (byte == escape)
    {
        escaped_ = true;
        return false;
    }
    else if (byte == sofLow)
    {
        ++framingErrors_;
        reset();
        return false;
    }

    switch (state_)
    {
    case State::LENGTH:
        if (byte == 0 || byte > Moxa::maxPayloadSize || (byte & 1U) != 0)
        {
            ++framingErrors_;
            reset();
            break;
        }
        length_ = byte;
        index_ = 0;
        crc_ = Crypto::calculateCRC(&byte, 1);
        state_ = State::PAYLOAD;
        break;
    case State::PAYLOAD:
        payload_[index_++] = byte;
        crc_ = Crypto::calculateCRC(&byte, 1, crc_);
        if (index_ == length_)
            state_ = State::CRC_HIGH;
        break;
    case State::CRC_HIGH:
        receivedCrc_ = static_cast<uint16_t>(byte << 8);
        state_ = State::CRC_LOW;
        break;
    case State::CRC_LOW:
        reset();
        if ((receivedCrc_ | byte) != crc_)
        {
            ++crcErrors_;
            break;
        }
        frame.count = length_ / 2;
        for (uint8_t i = 0; i < frame.count; ++i)
            frame.words[i] = static_cast<uint16_t>((payload_[2 * i] << 8) | payload_[2 * i + 1]);
        ++validFrames_;
        return true;
    case State::WAIT_HIGH:
    case State::WAIT_LOW:
        break;
    }
    return false;
}
