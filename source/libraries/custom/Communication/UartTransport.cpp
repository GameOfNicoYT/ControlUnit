#include "UartTransport.h"

namespace
{
constexpr uint32_t receiveErrors = HAL_UART_ERROR_PE | HAL_UART_ERROR_NE |
    HAL_UART_ERROR_FE | HAL_UART_ERROR_ORE | HAL_UART_ERROR_RTO;
}

void UartTransport::init()
{
    armReceive();
}

void UartTransport::armReceive()
{
    rxNeedsArm_ = false;
    const auto status = HAL_UART_Receive_IT(&uart_, &rxByte_, 1);
    if (status != HAL_OK && status != HAL_BUSY)
        rxNeedsArm_ = true;
}

void UartTransport::onReceiveComplete()
{
    // HAL can call RxCplt before it reports a framing error or overrun.
    if ((HAL_UART_GetError(&uart_) & receiveErrors) != 0)
        return;

    const uint32_t now = HAL_GetTick();
    uint16_t entry = rxByte_;
    if (now - lastRxAt_ >= Moxa::interByteTimeout_ms)
        entry |= idleGap;
    lastRxAt_ = now;

    const uint16_t write = writeIndex_;
    const uint16_t next = (write + 1) % rxBufferSize;
    if (next != readIndex_)
    {
        rxBuffer_[write] = dataLost_ ? entry | dataLost : entry;
        __DMB();
        writeIndex_ = next;
        dataLost_ = false;
    }
    else if (!dataLost_)
    {
        dataLost_ = true;
        ++ringOverflows_;
        rxErrors_ = rxErrors_ + 1U;
    }

    armReceive();
}

void UartTransport::onError()
{
    const uint32_t error = HAL_UART_GetError(&uart_);
    // UART ErrorCode can still hold a DMA bit from a previous failed start.
    if ((error & HAL_UART_ERROR_DMA) != 0 && uart_.hdmatx != nullptr &&
        (HAL_DMA_GetError(uart_.hdmatx) & HAL_DMA_ERROR_TE) != 0)
        txQueue_.onTxError();

    if ((error & receiveErrors) != 0)
    {
        // HAL clears ErrorCode when RX is armed again.
        if (error & HAL_UART_ERROR_ORE)
            ++overruns_;
        if (error & HAL_UART_ERROR_FE)
            ++framingErrorsUart_;
        if (error & HAL_UART_ERROR_NE)
            ++noiseErrors_;
        dataLost_ = true;
        rxErrors_ = rxErrors_ + 1U;
        if (uart_.RxState == HAL_UART_STATE_READY)
            armReceive();
    }
}

bool UartTransport::tryReceiveFrame(MoxaWords &frame)
{
    for (uint16_t processed = 0; processed < receiveBudget; ++processed)
    {
        const uint16_t read = readIndex_;
        if (read == writeIndex_)
        {
            const uint32_t last = lastRxAt_;
            const uint32_t now = HAL_GetTick();
            if (read == writeIndex_ && now - last >= Moxa::interByteTimeout_ms)
                decoder_.expire();
            break;
        }

        __DMB();
        const uint16_t entry = rxBuffer_[read];
        __DMB();
        readIndex_ = (read + 1) % rxBufferSize;

        if ((entry & idleGap) != 0)
            decoder_.expire();
        if ((entry & dataLost) != 0)
            decoder_.reset();
        if (decoder_.push(static_cast<uint8_t>(entry), frame))
            return true;
    }
    return false;
}

bool UartTransport::sendFrame(const MoxaFrameEncoder &frame, TxPriority priority)
{
    return txQueue_.addQueue(priority, frame.data(), frame.size());
}

bool UartTransport::sendWords(const uint16_t *words, uint8_t count, TxPriority priority)
{
    MoxaFrameEncoder frame;
    if (words == nullptr || !frame.begin(count))
        return false;

    for (uint8_t i = 0; i < count; ++i)
        frame.append(words[i]);
    return sendFrame(frame, priority);
}

void UartTransport::tick()
{
    if (rxNeedsArm_)
        armReceive();
    txQueue_.tick();
}
