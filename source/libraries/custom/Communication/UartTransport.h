#pragma once

#include "MoxaFrame.h"
#include "TxQueue.h"

class UartTransport
{
public:
    explicit UartTransport(UART_HandleTypeDef &uart) : uart_(uart), txQueue_(uart) {}

    void init();
    bool tryReceiveFrame(MoxaWords &frame);
    bool sendFrame(const MoxaFrameEncoder &frame, TxPriority priority);
    bool sendWords(const uint16_t *words, uint8_t count, TxPriority priority);
    void tick();

    void onReceiveComplete();
    void onTransmitComplete() { txQueue_.onTxComplete(); }
    void onAbortTransmitComplete() { txQueue_.onAbortComplete(); }
    TXQueue &transmitter() { return txQueue_; }
    void onError();

    uint32_t receivedFrames() const { return decoder_.validFrames(); }
    uint32_t transmittedFrames() const { return txQueue_.completedFrames(); }
    uint32_t crcErrors() const { return decoder_.crcErrors(); }
    uint32_t framingErrors() const { return decoder_.framingErrors(); }
    uint32_t receiveTimeouts() const { return decoder_.timeouts(); }
    uint32_t uartErrors() const { return rxErrors_ + txQueue_.errors(); }
    uint32_t overruns() const { return overruns_; }
    uint32_t framingErrorsUart() const { return framingErrorsUart_; }
    uint32_t noiseErrors() const { return noiseErrors_; }
    uint32_t ringOverflows() const { return ringOverflows_; }
    uint32_t droppedDebugFrames() const { return txQueue_.droppedDebugFrames(); }

private:
    static constexpr uint16_t rxBufferSize = 512;
    static constexpr uint16_t receiveBudget = 16;
    static constexpr uint16_t idleGap = 0x100;
    static constexpr uint16_t dataLost = 0x200;

    void armReceive();

    UART_HandleTypeDef &uart_;
    TXQueue txQueue_;
    MoxaFrameDecoder decoder_;

    // USART ISR produces entries. The main loop is the only consumer.
    uint16_t rxBuffer_[rxBufferSize];
    volatile uint16_t readIndex_ = 0;
    volatile uint16_t writeIndex_ = 0;
    uint8_t rxByte_ = 0;
    bool dataLost_ = false;
    volatile bool rxNeedsArm_ = false;
    volatile uint32_t lastRxAt_ = 0;
    volatile uint32_t rxErrors_ = 0;
    // Per-cause counters for SWD inspection. One UART error can set multiple flags.
    volatile uint32_t overruns_ = 0;
    volatile uint32_t framingErrorsUart_ = 0;
    volatile uint32_t noiseErrors_ = 0;
    volatile uint32_t ringOverflows_ = 0;
};
