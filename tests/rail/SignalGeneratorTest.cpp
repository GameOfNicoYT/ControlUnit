#include "SignalGenerator.h"

#include <cstdlib>
#include <iostream>

namespace
{
void expect(bool condition, const char *message)
{
    if (!condition)
    {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void expectPacket(SignalGenerator &generator, uint16_t word, uint8_t bitCount)
{
    uint16_t duration_us = 0;
    for (int bit = bitCount - 1; bit >= 0; --bit)
    {
        const auto first = generator.nextTimedLevel();
        const auto second = generator.nextTimedLevel();
        const bool one = (word & (1U << bit)) != 0;
        expect(first.level == (one ? RailLevel::HIGH : RailLevel::LOW), "Wrong first Manchester half-bit");
        expect(second.level == (one ? RailLevel::LOW : RailLevel::HIGH), "Wrong second Manchester half-bit");
        expect(first.duration_us == 50 && second.duration_us == 50, "Half-bit must last 50 us");
        duration_us += first.duration_us + second.duration_us;
    }

    const auto idle = generator.nextTimedLevel();
    expect(idle.level == RailLevel::HIGH, "Track must idle high between packets");
    expect(duration_us + idle.duration_us == 7500, "Packets must start 7.5 ms apart");
}

void expectCycle(SignalGenerator &generator, uint16_t pg, uint8_t activityWord,
                 uint16_t car0, uint16_t car3)
{
    expectPacket(generator, 0x1826, 13);      // OpenSlot PRG capture
    expectPacket(generator, pg, 10);          // Normal operation, TK alternates each cycle
    expectPacket(generator, activityWord, 8);
    expectPacket(generator, car0, 10);
    expectPacket(generator, 0x0320, 10);      // CAR[4]
    expectPacket(generator, 0x0260, 10);      // CAR[1]
    expectPacket(generator, 0x0360, 10);      // CAR[5]
    expectPacket(generator, 0x02A0, 10);      // CAR[2]
    expectPacket(generator, activityWord, 8);
    expectPacket(generator, car3, 10);
}

// Decode only transitions visible on an ideal wire. A half-bit boundary
// without a level change is invisible to the receiver.
void expectEdgeStream(uint8_t speed)
{
    SignalGenerator generator;
    for (uint8_t car = 0; car < 6; ++car)
        expect(generator.setCarCommand(car, speed, false), "Speed rejected");

    // Packet order and field definitions from https://openslot.de/docs/datenprotokoll
    constexpr int addresses[] = {-1, -1, -1, 0, 4, 1, 5, 2, -1, 3};
    constexpr unsigned lengths[] = {13, 10, 8, 10, 10, 10, 10, 10, 8, 10};
    unsigned packets = 0, bits = 0, word = 0;
    auto finishPacket = [&]() {
        const unsigned slot = packets % 10;
        expect(bits == lengths[slot], "Wrong number of bit-center edges");
        if (slot == 0)
            expect(word == 0x1826, "Unexpected PRG");
        else if (slot == 1)
            expect(word == (packets < 10 ? 0x3C8 : 0x3D8), "Unexpected PG clock");
        else if (addresses[slot] < 0)
            expect(word == (speed ? 0xFF : 0x80), "Unexpected activity");
        else
        {
            expect((word >> 6) == 8U + addresses[slot], "Wrong CAR start or address");
            expect((word & 0x21) == 0x20, "Unexpected switch or tank bit");
            expect(((word >> 1) & 15) == speed, "Decoded speed changed");
        }
        ++packets;
        bits = word = 0;
    };

    RailLevel previous = RailLevel::HIGH;
    unsigned time = 0, lastEdge = 0, lastCenter = 0;
    while (time < 150000)
    {
        const auto step = generator.nextTimedLevel();
        expect(step.duration_us > 0, "Empty signal step");
        if (step.level != previous)
        {
            const bool falling = step.level == RailLevel::LOW;
            if (!bits || time - lastEdge > 1000)
            {
                if (bits)
                    finishPacket();
                expect(falling && time == 50 + 7500 * packets, "Bad packet start edge");
            }
            else
            {
                expect(time - lastEdge == 50 || time - lastEdge == 100, "Bad edge spacing");
                expect(time - lastCenter <= 100, "Missing bit-center edge");
            }
            if (!bits || time - lastCenter == 100)
            {
                word = (word << 1) | (falling ? 1U : 0U);
                ++bits;
                lastCenter = time;
            }
            lastEdge = time;
            previous = step.level;
        }
        time += step.duration_us;
    }
    finishPacket();
    expect(time == 150000 && packets == 20 && previous == RailLevel::HIGH, "Bad cycle end");
}
}

int main()
{
    for (uint8_t speed = 0; speed <= 15; ++speed)
        expectEdgeStream(speed);

    SignalGenerator generator;
    expectCycle(generator, 0x3C8, 0x80, 0x220, 0x2E0);

    expect(!generator.setCarCommand(6, 1, false), "Reserved address was accepted");
    expect(!generator.setCarCommand(0, 16, false), "Invalid speed was accepted");
    expect(generator.setCarCommand(0, 15, false), "CAR[0] command was rejected");
    expect(generator.setCarCommand(3, 5, true), "CAR[3] command was rejected");
    expectCycle(generator, 0x3D8, 0xC9, 0x23E, 0x2CA);

    expect(generator.setCarCommand(3, 5, true), "Repeated request was rejected");
    expectCycle(generator, 0x3C8, 0xC9, 0x23E, 0x2EA);

    expect(generator.setCarCommand(3, 5, false), "Lane change reset was rejected");
    expect(generator.setCarCommand(3, 5, true), "New lane change was rejected");
    expect(generator.setCarCommand(3, 5, false), "Early lane change reset was rejected");
    expect(!generator.setCarCommand(3, 2, true), "Pending lane change was silently overwritten");
    expectCycle(generator, 0x3D8, 0xC9, 0x23E, 0x2CA);
    expect(generator.setCarCommand(3, 5, true), "Next lane change was rejected");
    expectCycle(generator, 0x3C8, 0xC9, 0x23E, 0x2EA);
    expectCycle(generator, 0x3D8, 0xC9, 0x23E, 0x2CA);

    expect(generator.setCarCommand(0, 0, false), "Stop command for CAR[0] was rejected");
    expect(generator.setCarCommand(3, 0, false), "Stop command for CAR[3] was rejected");
    expectCycle(generator, 0x3C8, 0x80, 0x220, 0x2E0);

    expect(generator.setCarCommand(3, 5, true), "Lane change before reset was rejected");
    generator.nextTimedLevel();  // Reset may happen in the middle of a packet.
    generator.reset();
    expectCycle(generator, 0x3C8, 0x80, 0x220, 0x2E0);
    expectCycle(generator, 0x3D8, 0x80, 0x220, 0x2E0);
}
