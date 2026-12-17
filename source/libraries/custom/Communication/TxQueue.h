#pragma once

#include "MoxaFrame.h"
#include "PlatformHal.h"
#include <cstdint>

enum class TxPriority : uint8_t
{
    CRITICAL = 0,
    NORMAL   = 1,
    PARTIAL  = 2,
    FULL     = 3
};

class QueueItem
{
private:
    TxPriority priority_ = TxPriority::FULL;
    uint8_t data_[Moxa::maxEncodedSize];
    uint16_t length_ = 0;
    bool occupied_ = false;

public:
    void set(TxPriority priority, const uint8_t *data, uint16_t length);

    void clear();

    bool isOccupied() const;
    TxPriority getPriority() const;
    uint8_t* getData();
    uint16_t getLength() const;

};

class TXQueue
{
private:
    static constexpr uint8_t QUEUE_SIZE = 12;
    static constexpr uint8_t RESERVED_SLOTS = 2;

    QueueItem queue_[QUEUE_SIZE];
    uint8_t pending_[QUEUE_SIZE];
    uint8_t pendingCount_ = 0;

    UART_HandleTypeDef &uart_;

    uint32_t completedFrames_ = 0;
    uint32_t droppedDebugFrames_ = 0;
    uint32_t droppedReplies_ = 0;
    uint32_t errors_ = 0;

    int8_t activeIndex_ = -1;
    volatile bool txComplete_ = false;
    volatile bool txError_ = false;
    bool aborting_ = false;
    volatile bool abortComplete_ = false;

    uint8_t findFreeSlot() const;
    void removeNextFrame();
    void drop(TxPriority priority);

public:
    explicit TXQueue(UART_HandleTypeDef &uart) : uart_(uart) {}
    TXQueue(const TXQueue &) = delete;

    bool addQueue(TxPriority priority, const uint8_t* data,
                  uint16_t length);

    bool sendFrame(const MoxaFrameEncoder &frame, TxPriority priority);
    bool sendWords(const uint16_t *words, uint8_t count, TxPriority priority);

    void tick();

    void onTxComplete();
    void onUartError(uint32_t error);
    void onAbortComplete();

    uint32_t completedFrames() const { return completedFrames_; }
    uint32_t droppedDebugFrames() const { return droppedDebugFrames_; }
    uint32_t droppedReplies() const { return droppedReplies_; }
    uint32_t errors() const { return errors_; }
};
