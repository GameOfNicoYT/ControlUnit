#include "TxQueue.h"
#include <cstring>

// QueueItem

void QueueItem::set(TxPriority priority, const uint8_t *data, uint16_t length)
{
    std::memcpy(data_, data, length);
    priority_ = priority;
    length_ = length;
    occupied_ = true;
}

void QueueItem::clear()
{
    occupied_ = false;
    length_ = 0;
}

bool QueueItem::isOccupied() const
{
    return occupied_;
}

TxPriority QueueItem::getPriority() const
{
    return priority_;
}

uint8_t* QueueItem::getData()
{
    return data_;
}

uint16_t QueueItem::getLength() const
{
    return length_;
}

// TXQueue

void TXQueue::drop(TxPriority priority)
{
    if (priority >= TxPriority::PARTIAL)
        ++droppedDebugFrames_;
    else
        ++droppedReplies_;
}

uint8_t TXQueue::findFreeSlot() const
{
    for (uint8_t i = 0; i < QUEUE_SIZE; ++i)
    {
        if (!queue_[i].isOccupied())
            return i;
    }
    return QUEUE_SIZE;
}

bool TXQueue::addQueue(TxPriority priority,
                      const uint8_t* data,
                      uint16_t length)
{
    if (data == nullptr || length == 0 || length > Moxa::maxEncodedSize)
        return false;

    const uint8_t freeSlots = QUEUE_SIZE - pendingCount_ - (activeIndex_ >= 0 ? 1 : 0);
    const uint8_t reserved = priority >= TxPriority::PARTIAL ? RESERVED_SLOTS
                           : priority == TxPriority::NORMAL ? 1 : 0;
    if (freeSlots <= reserved)
    {
        drop(priority);
        return false;
    }

    const uint8_t slot = findFreeSlot();
    if (slot == QUEUE_SIZE)
        return false;

    queue_[slot].set(priority, data, length);
    uint8_t position = pendingCount_;
    // Insert after all frames with the same priority.
    while (position > 0 && queue_[pending_[position - 1]].getPriority() > priority)
    {
        pending_[position] = pending_[position - 1];
        --position;
    }
    pending_[position] = slot;
    ++pendingCount_;
    return true;
}

bool TXQueue::sendFrame(const MoxaFrameEncoder &frame, TxPriority priority)
{
    return addQueue(priority, frame.data(), frame.size());
}

bool TXQueue::sendWords(const uint16_t *words, uint8_t count, TxPriority priority)
{
    MoxaFrameEncoder frame;
    if (words == nullptr || !frame.begin(count))
        return false;

    for (uint8_t i = 0; i < count; ++i)
        frame.append(words[i]);
    return sendFrame(frame, priority);
}

void TXQueue::removeNextFrame()
{
    for (uint8_t i = 1; i < pendingCount_; ++i)
        pending_[i - 1] = pending_[i];
    --pendingCount_;
}

void TXQueue::tick()
{
    if (activeIndex_ >= 0)
    {
        if (txError_ && !aborting_)
        {
            abortComplete_ = false;
            aborting_ = true;
            if (HAL_UART_AbortTransmit_IT(&uart_) != HAL_OK)
                aborting_ = false;
            return;
        }

        if (aborting_ ? !abortComplete_ : !txComplete_)
            return;

        if (aborting_)
        {
            ++errors_;
            drop(queue_[activeIndex_].getPriority());
        }
        else
        {
            ++completedFrames_;
        }
        queue_[activeIndex_].clear();
        activeIndex_ = -1;
        aborting_ = false;
    }

    if (pendingCount_ == 0)
        return;
    const uint8_t next = pending_[0];

    txComplete_ = false;
    txError_ = false;
    activeIndex_ = next;

    auto &item = queue_[next];
    const HAL_StatusTypeDef status = uart_.hdmatx != nullptr
        ? HAL_UART_Transmit_DMA(&uart_, item.getData(), item.getLength()) : HAL_ERROR;
    if (status == HAL_BUSY)
    {
        activeIndex_ = -1;
        return;
    }

    removeNextFrame();
    if (status != HAL_OK)
    {
        activeIndex_ = -1;
        ++errors_;
        drop(item.getPriority());
        item.clear();
    }
}

void TXQueue::onTxComplete()
{
    txComplete_ = true;
}

void TXQueue::onUartError(uint32_t error)
{
    // The UART can retain its DMA error bit after a failed transfer start.
    if ((error & HAL_UART_ERROR_DMA) != 0 && uart_.hdmatx != nullptr &&
        (HAL_DMA_GetError(uart_.hdmatx) & HAL_DMA_ERROR_TE) != 0)
        txError_ = true;
}

void TXQueue::onAbortComplete()
{
    abortComplete_ = true;
}
