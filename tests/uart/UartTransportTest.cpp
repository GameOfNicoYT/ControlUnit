#include "Crypto.h"
#include "UartTransport.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace
{
UART_HandleTypeDef *receiveUart = nullptr;
uint8_t *receiveBuffer = nullptr;
const uint8_t *transmitBuffer = nullptr;
uint16_t transmitSize = 0;
HAL_StatusTypeDef receiveStatus = HAL_OK;
HAL_StatusTypeDef transmitStatus = HAL_OK;
unsigned transmitAttempts = 0;
unsigned abortAttempts = 0;
uint32_t now = 0;

void require(bool condition, const char *message)
{
    if (!condition)
    {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::vector<uint8_t> encode(const std::vector<uint16_t> &words)
{
    MoxaFrameEncoder encoder;
    require(encoder.begin(static_cast<uint8_t>(words.size())), "Could not start frame");
    for (uint16_t word : words)
    {
        require(encoder.size() == 0, "Encoder exposed an incomplete frame");
        require(encoder.append(word), "Could not append word");
    }
    require(!encoder.append(0), "Encoder accepted too many words");
    return {encoder.data(), encoder.data() + encoder.size()};
}

void receiveByte(UartTransport &transport, uint8_t byte)
{
    require(receiveBuffer != nullptr, "UART RX was not armed");
    *receiveBuffer = byte;
    receiveBuffer = nullptr;
    receiveUart->RxState = HAL_UART_STATE_READY;
    transport.onReceiveComplete();
}

void feed(UartTransport &transport, const std::vector<uint8_t> &bytes)
{
    for (uint8_t byte : bytes)
        receiveByte(transport, byte);
}

std::vector<std::vector<uint16_t>> drain(UartTransport &transport)
{
    std::vector<std::vector<uint16_t>> frames;
    MoxaWords frame{};
    for (unsigned tick = 0; tick < 100; ++tick)
    {
        if (transport.tryReceiveFrame(frame))
            frames.emplace_back(frame.words, frame.words + frame.count);
    }
    return frames;
}

void testCodec(UartTransport &transport)
{
    require(Crypto::calculateCRC(reinterpret_cast<const uint8_t *>("123456789"), 9) == 0x29B1,
            "CRC-16/CCITT-FALSE check value mismatch");
    require(Crypto::calculateCRC(nullptr, 0) == 0xFFFF, "CRC initial value mismatch");
    const auto init = encode({0});
    require(init == std::vector<uint8_t>{0xA5, 0x5A, 2, 0, 0, 0xA2, 0xFC},
            "Minimum frame differs from the reference");
    require(encode({0xA55A}) == std::vector<uint8_t>{0xA5, 0x5A, 2, 0x7D, 0x85, 0x7D, 0x7A, 0xBB, 0xC8},
            "SOF bytes in the payload must be escaped");
    const auto escapedCrc = encode({0x0BD1});
    require(escapedCrc == std::vector<uint8_t>{0xA5, 0x5A, 2, 0x0B, 0xD1, 0x7D, 0x85, 0x7D, 0x7A},
            "Both CRC bytes must be escaped");

    MoxaFrameEncoder invalid;
    require(!invalid.begin(0) && !invalid.begin(65) && invalid.size() == 0,
            "Encoder accepted an invalid LEN");
    require(!transport.sendFrame(invalid, TxPriority::NORMAL), "An invalid frame reached TX");

    const std::vector<uint16_t> maxWords(Moxa::maxWordCount, 0xA57D);
    const auto maximum = encode(maxWords);
    require(maximum.size() >= 261 && maximum.size() <= Moxa::maxEncodedSize && maximum[2] == 128,
            "Maximum frame has the wrong size or LEN");
    feed(transport, maximum);
    MoxaWords frame{};
    require(!transport.tryReceiveFrame(frame), "One tick exceeded the RX byte budget");
    require(drain(transport) == std::vector<std::vector<uint16_t>>{maxWords},
            "A maximum-size escaped frame did not round-trip");

    const auto reserved = encode({0xA55A, 0x7D5A});
    for (size_t split = 1; split < reserved.size(); ++split)
    {
        feed(transport, {reserved.begin(), reserved.begin() + split});
        require(drain(transport).empty(), "An incomplete chunk produced words");
        ++now;
        feed(transport, {reserved.begin() + split, reserved.end()});
        require(drain(transport) == std::vector<std::vector<uint16_t>>{{0xA55A, 0x7D5A}},
                "A frame split across chunks was lost");
    }

    auto combined = init;
    combined.insert(combined.end(), escapedCrc.begin(), escapedCrc.end());
    feed(transport, combined);
    require(drain(transport) == std::vector<std::vector<uint16_t>>{{0}, {0x0BD1}},
            "Back-to-back frames did not retain order");
}

void testRecovery(UartTransport &transport)
{
    const auto good = encode({0xA351});
    auto badCrc = good;
    badCrc.back() ^= 1;
    auto lostByte = good;
    lostByte.erase(lostByte.begin() + 4);
    for (const auto &bad : std::vector<std::vector<uint8_t>>{
             badCrc, lostByte, {0xA5, 0x5A, 0}, {0xA5, 0x5A, 3}, {0xA5, 0x5A, 130},
             {0xA5, 0x5A, 2, 0x7D, 0x00}, {0xA5, 0x5A, 2, 0x7D},
             {0xA5, 0x5A, 2, 0x5A}, {0xA5, 0xA5}})
    {
        feed(transport, bad);
        feed(transport, good);
        require(drain(transport) == std::vector<std::vector<uint16_t>>{{0xA351}},
                "Decoder did not reject malformed input and resynchronize");
    }
    require(transport.crcErrors() == 1 && transport.framingErrors() >= 6,
            "RX error counts are wrong");

    feed(transport, {good.begin(), good.begin() + 4});
    require(drain(transport).empty(), "Partial frame produced a command");
    now += Moxa::interByteTimeout_ms;
    require(drain(transport).empty() && transport.receiveTimeouts() == 1,
            "An incomplete frame did not expire while idle");
    feed(transport, {good.begin() + 4, good.end()});
    require(drain(transport).empty(), "The decoder accepted a stale suffix");

    feed(transport, {good.begin(), good.begin() + 4});
    now += Moxa::interByteTimeout_ms;
    feed(transport, {good.begin() + 4, good.end()});
    require(drain(transport).empty() && transport.receiveTimeouts() == 2,
            "A receive gap hidden inside the ring did not expire the frame");

    feed(transport, std::vector<uint8_t>(507, 0x00));
    feed(transport, {good.begin(), good.begin() + 4});
    receiveByte(transport, 0x55);
    MoxaWords frame{};
    require(!transport.tryReceiveFrame(frame), "Noise produced a frame");
    feed(transport, {good.begin() + 4, good.end()});
    feed(transport, good);
    require(drain(transport) == std::vector<std::vector<uint16_t>>{{0xA351}},
            "RX overflow did not preserve the gap and recover on the next SOF");

    feed(transport, {good.begin(), good.end() - 1});
    *receiveBuffer = good.back();
    receiveBuffer = nullptr;
    receiveUart->RxState = HAL_UART_STATE_READY;
    receiveUart->ErrorCode = HAL_UART_ERROR_ORE;
    transport.onReceiveComplete();
    transport.onError();
    require(drain(transport).empty(), "UART validated a byte with a hardware RX error");
    feed(transport, good);
    require(drain(transport) == std::vector<std::vector<uint16_t>>{{0xA351}},
            "UART did not recover from overrun");
    require(transport.uartErrors() == 2, "Overrun and overflow errors were not counted");
    require(transport.overruns() == 1 && transport.ringOverflows() == 1,
            "Hardware and ring overruns were not distinguished");
    receiveUart->ErrorCode = HAL_UART_ERROR_FE | HAL_UART_ERROR_NE;
    transport.onError();
    receiveUart->ErrorCode = HAL_UART_ERROR_NONE;
    require(transport.framingErrorsUart() == 1 && transport.noiseErrors() == 1 &&
            transport.uartErrors() == 3, "Combined UART error flags miscounted");

    receiveStatus = HAL_ERROR;
    receiveByte(transport, 0);
    require(receiveBuffer == nullptr, "Mock failed to reject RX restart");
    receiveStatus = HAL_OK;
    transport.tick();
    require(receiveBuffer != nullptr, "Tick did not recover a failed RX restart");
}

void expectNext(TXQueue &queue, uint8_t value)
{
    queue.tick();
    require(transmitBuffer != nullptr && transmitBuffer[0] == value, "Incorrect TX order");
    transmitBuffer = nullptr;
    queue.onTxComplete();
}

void testQueue(UART_HandleTypeDef &uart)
{
    TXQueue queue(uart);
    uint8_t original[Moxa::maxEncodedSize];
    std::fill_n(original, sizeof(original), 0x42);
    require(queue.addQueue(TxPriority::FULL, original, sizeof(original)), "Could not enqueue active frame");
    original[0] = 0;
    transmitStatus = HAL_BUSY;
    queue.tick();
    require(transmitBuffer == nullptr && transmitAttempts == 1, "HAL_BUSY started DMA");
    transmitStatus = HAL_OK;
    queue.tick();
    const auto active = transmitBuffer;
    require(active != nullptr && active != original && transmitSize == sizeof(original),
            "TX did not retain a private, full-sized copy");

    for (uint8_t value = 0x50; value < 0x59; ++value)
        require(queue.addQueue(TxPriority::PARTIAL, &value, 1), "Debug filled too few slots");
    const uint8_t urgent = 0x11, normal = 0x22;
    require(!queue.addQueue(TxPriority::FULL, &normal, 1), "Debug used the response reserve");
    require(queue.addQueue(TxPriority::NORMAL, &normal, 1), "Missing normal response reserve");
    require(!queue.addQueue(TxPriority::NORMAL, &normal, 1), "Normal responses used the critical reserve");
    require(queue.addQueue(TxPriority::CRITICAL, &urgent, 1), "Missing critical response reserve");
    require(!queue.addQueue(TxPriority::CRITICAL, &urgent, 1), "Queue accepted a frame while full");
    require(queue.droppedReplies() == 2, "Dropped normal or critical reply not counted");
    queue.tick();
    require(transmitBuffer == active && std::all_of(active, active + transmitSize,
            [](uint8_t value) { return value == 0x42; }), "An active DMA frame was interrupted or overwritten");
    transmitBuffer = nullptr;
    queue.onTxComplete();

    expectNext(queue, urgent);
    expectNext(queue, normal);
    expectNext(queue, 0x50);
    const uint8_t newer = 0x60;
    // Reuse a low-numbered slot while older PARTIAL frames are still queued.
    require(queue.addQueue(TxPriority::PARTIAL, &newer, 1), "Could not reuse completed slot");
    for (uint8_t value = 0x51; value < 0x59; ++value)
        expectNext(queue, value);
    expectNext(queue, newer);
    queue.tick();
    require(queue.completedFrames() == 13 && queue.droppedDebugFrames() == 1,
            "Incorrect queue completion or drop accounting");

    require(queue.addQueue(TxPriority::FULL, &normal, 1), "Could not queue DMA error test");
    require(queue.addQueue(TxPriority::PARTIAL, &newer, 1), "Could not queue higher priority debug");
    transmitStatus = HAL_ERROR;
    queue.tick();
    require(queue.errors() == 1 && transmitBuffer == nullptr, "Hard start error was not discarded");
    transmitStatus = HAL_OK;
    queue.tick();
    require(transmitBuffer != nullptr && *transmitBuffer == normal, "Hard start error blocked the queue");
    uart.hdmatx->ErrorCode = HAL_DMA_ERROR_TE;
    queue.onUartError(HAL_UART_ERROR_DMA);
    uart.hdmatx->ErrorCode = 0;
    queue.tick();
    require(abortAttempts == 1, "DMA error did not initiate abort");
    require(queue.addQueue(TxPriority::CRITICAL, &urgent, 1), "Cannot queue during an abort");
    queue.tick();
    require(transmitBuffer != nullptr && *transmitBuffer == normal,
            "DMA buffer was released before abort completion");
    transmitBuffer = nullptr;
    queue.onAbortComplete();
    expectNext(queue, urgent);
    queue.tick();
    require(queue.errors() == 2 && queue.droppedDebugFrames() == 3, "TX errors were not counted");
}

void testErrorRouting(UartTransport &transport, UART_HandleTypeDef &uart)
{
    const uint16_t ack = 0x3000;
    require(transport.sendWords(&ack, 1, TxPriority::NORMAL), "Could not queue an ACK");
    transport.tick();
    const auto active = transmitBuffer;
    require(active != nullptr, "Transport failed to start DMA");
    const unsigned previousAborts = abortAttempts;

    uart.ErrorCode = HAL_UART_ERROR_FE | HAL_UART_ERROR_DMA;
    transport.onError();
    transport.tick();
    require(transmitBuffer == active && abortAttempts == previousAborts,
            "An RX framing error or stale DMA bit aborted TX");

    uart.ErrorCode = HAL_UART_ERROR_DMA;
    uart.hdmatx->ErrorCode = HAL_DMA_ERROR_TE;
    transport.onError();
    transport.tick();
    require(abortAttempts == previousAborts + 1, "DMA error did not reach TXQueue");
    transmitBuffer = nullptr;
    transport.onAbortTransmitComplete();
    transport.tick();
}
}

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *uart, uint8_t *data, uint16_t size)
{
    require(size == 1 && receiveBuffer == nullptr, "HAL must arm one byte into an idle RX");
    if (receiveStatus == HAL_OK)
    {
        receiveUart = uart;
        receiveBuffer = data;
        uart->RxState = HAL_UART_STATE_BUSY_RX;
        uart->ErrorCode = HAL_UART_ERROR_NONE;
    }
    return receiveStatus;
}

HAL_StatusTypeDef HAL_UART_Transmit_DMA(UART_HandleTypeDef *, const uint8_t *data, uint16_t size)
{
    require(transmitBuffer == nullptr, "HAL tried to start two transfers at once");
    ++transmitAttempts;
    if (transmitStatus == HAL_OK)
    {
        transmitBuffer = data;
        transmitSize = size;
    }
    return transmitStatus;
}

HAL_StatusTypeDef HAL_UART_AbortTransmit_IT(UART_HandleTypeDef *)
{
    ++abortAttempts;
    return HAL_OK;
}

uint32_t HAL_UART_GetError(UART_HandleTypeDef *uart) { return uart->ErrorCode; }
uint32_t HAL_GetTick() { return now; }

int main()
{
    DMA_HandleTypeDef dma;
    UART_HandleTypeDef uart{&dma};
    UartTransport transport(uart);
    transport.init();
    require(receiveUart == &uart, "Transport used a different UART handle");
    testCodec(transport);
    testRecovery(transport);
    UART_HandleTypeDef queueUart{&dma};
    testQueue(queueUart);
    testErrorRouting(transport, uart);
}
