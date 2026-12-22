#include <rapture/core/events/Events.h>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using Rapture::EventBus;
using Rapture::EventListenerId;
using Rapture::EventRegistry;

TEST(EventBusTest, CallsListenersInTheOrderTheyWereAdded)
{
    EventBus<int> bus;
    std::vector<int> calls;
    bus.addListener([&](int value) { calls.push_back(value); });
    const EventListenerId removed = bus.addListener([&](int value) { calls.push_back(value * 10); });
    bus.addListener([&](int value) { calls.push_back(value * 100); });

    bus.publish(1);
    bus.removeListener(removed);
    bus.publish(2);
    EXPECT_EQ(calls, (std::vector<int>{1, 10, 100, 2, 200}));
}

TEST(EventBusTest, AListenerCanRemoveItselfAndAddAnother)
{
    EventBus<> bus;
    int firstCalls = 0;
    int secondCalls = 0;
    EventListenerId first = 0;
    first = bus.addListener([&]() {
        ++firstCalls;
        bus.removeListener(first);
        bus.addListener([&]() { ++secondCalls; });
    });

    bus.publish();
    bus.publish();
    EXPECT_EQ(firstCalls, 1);
    EXPECT_EQ(secondCalls, 1);
}

TEST(EventBusTest, RemovingAListenerWaitsForItsCallToFinish)
{
    EventBus<> bus;
    std::atomic<bool> entered = false;
    std::atomic<bool> finished = false;
    const EventListenerId id = bus.addListener([&]() {
        entered = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        finished = true;
    });

    std::thread publisher([&]() { bus.publish(); });
    while (!entered) {
        std::this_thread::yield();
    }
    bus.removeListener(id);
    EXPECT_TRUE(finished);
    publisher.join();
}

TEST(EventBusTest, NeverCallsAListenerWhoseOwnerIsGone)
{
    static constexpr int THREAD_COUNT = 8;
    static constexpr int ROUNDS = 2000;
    static constexpr int ALIVE = 1234;

    std::atomic<int> callsToTheDead = 0;
    std::atomic<bool> done = false;
    std::thread publisher([&]() {
        while (!done) {
            EventRegistry::getInstance().getEventBus<int>("EventBusTestShared").publish(1);
        }
    });

    std::vector<std::thread> owners;
    for (int t = 0; t < THREAD_COUNT; ++t) {
        owners.emplace_back([&, t]() {
            for (int round = 0; round < ROUNDS; ++round) {
                EventRegistry::getInstance().getEventBus<>("EventBusTest" + std::to_string(t) + "_" + std::to_string(round % 50));
                EventBus<int> &bus = EventRegistry::getInstance().getEventBus<int>("EventBusTestShared");
                auto state = std::make_unique<std::atomic<int>>(ALIVE);
                const EventListenerId id = bus.addListener([&callsToTheDead, owner = state.get()](int) {
                    if (*owner != ALIVE) {
                        ++callsToTheDead;
                    }
                });
                bus.removeListener(id);
                *state = 0;
            }
        });
    }
    for (std::thread &owner : owners) {
        owner.join();
    }
    done = true;
    publisher.join();
    EXPECT_EQ(callsToTheDead, 0);
}
