#include <rapture/core/events/Events.h>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Rapture;

TEST(EventBusTest, CallsListenersInTheOrderTheyWereAdded)
{
    EventBus<EventDelivery::IMMEDIATE, int> bus;
    std::vector<int> calls;
    EventSubscription first = bus.addListener([&](int value) { calls.push_back(value); });
    EventSubscription second = bus.addListener([&](int value) { calls.push_back(value * 10); });
    EventSubscription third = bus.addListener([&](int value) { calls.push_back(value * 100); });

    bus.publish(1);
    second.unsubscribe();
    bus.publish(2);
    EXPECT_EQ(calls, (std::vector<int>{1, 10, 100, 2, 200}));
}

TEST(EventBusTest, ImmediateListenersReachTheOriginalOfAReference)
{
    EventBus<EventDelivery::IMMEDIATE, int &> bus;
    EventSubscription subscription = bus.addListener([](int &value) { ++value; });
    int value = 1;
    bus.publish(value);
    EXPECT_EQ(value, 2);
}

TEST(EventBusTest, AListenerIsRemovedWithItsSubscription)
{
    EventBus<EventDelivery::IMMEDIATE> bus;
    int calls = 0;
    EventSubscription outer;
    {
        EventSubscription inner = bus.addListener([&]() { ++calls; });
        EventSubscription moved = bus.addListener([&]() { calls += 10; });
        outer = std::move(moved);
        bus.publish();
        EXPECT_EQ(calls, 11);
    }
    bus.publish();
    EXPECT_EQ(calls, 21);
}

TEST(EventBusTest, ASubscriptionCanOutliveItsEvent)
{
    EventSubscription subscription;
    {
        EventBus<EventDelivery::IMMEDIATE> bus;
        subscription = bus.addListener([]() {});
    }
    subscription.unsubscribe();
}

TEST(EventBusTest, AListenerCanRemoveItselfAndAddAnother)
{
    EventBus<EventDelivery::IMMEDIATE> bus;
    int firstCalls = 0;
    int secondCalls = 0;
    EventSubscription first;
    EventSubscription second;
    first = bus.addListener([&]() {
        ++firstCalls;
        first.unsubscribe();
        second = bus.addListener([&]() { ++secondCalls; });
    });

    bus.publish();
    bus.publish();
    EXPECT_EQ(firstCalls, 1);
    EXPECT_EQ(secondCalls, 1);
}

TEST(EventBusTest, UnsubscribingWaitsForTheListenersCallToFinish)
{
    EventBus<EventDelivery::IMMEDIATE> bus;
    std::atomic<bool> entered = false;
    std::atomic<bool> finished = false;
    EventSubscription subscription = bus.addListener([&]() {
        entered = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        finished = true;
    });

    std::thread publisher([&]() { bus.publish(); });
    while (!entered) {
        std::this_thread::yield();
    }
    subscription.unsubscribe();
    EXPECT_TRUE(finished);
    publisher.join();
}

TEST(EventBusTest, NeverCallsAListenerWhoseOwnerIsGone)
{
    static constexpr int THREAD_COUNT = 8;
    static constexpr int ROUNDS = 2000;
    static constexpr int ALIVE = 1234;

    EventBus<EventDelivery::IMMEDIATE, int> bus;
    std::atomic<int> callsToTheDead = 0;
    std::atomic<bool> done = false;
    std::thread publisher([&]() {
        while (!done) {
            bus.publish(1);
        }
    });

    std::vector<std::thread> owners;
    for (int t = 0; t < THREAD_COUNT; ++t) {
        owners.emplace_back([&]() {
            for (int round = 0; round < ROUNDS; ++round) {
                auto state = std::make_unique<std::atomic<int>>(ALIVE);
                EventSubscription subscription = bus.addListener([&callsToTheDead, owner = state.get()](int) {
                    if (*owner != ALIVE) {
                        ++callsToTheDead;
                    }
                });
                subscription.unsubscribe();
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

class QueuedEventTest : public ::testing::Test {
  protected:
    void SetUp() override { EventQueue::getInstance().clear(); }
    void TearDown() override { EventQueue::getInstance().clear(); }
};

TEST_F(QueuedEventTest, IsDeliveredLaterInPublishOrderAcrossEvents)
{
    EventBus<EventDelivery::QUEUED, std::string> names;
    EventBus<EventDelivery::QUEUED, int> numbers;
    std::vector<std::string> calls;
    EventSubscription onName = names.addListener([&](const std::string &name) { calls.push_back(name); });
    EventSubscription onNumber = numbers.addListener([&](int number) { calls.push_back(std::to_string(number)); });

    names.publish("a");
    numbers.publish(1);
    names.publish("b");
    EXPECT_TRUE(calls.empty());

    EventQueue::getInstance().deliverPending();
    EXPECT_EQ(calls, (std::vector<std::string>{"a", "1", "b"}));
    EventQueue::getInstance().deliverPending();
    EXPECT_EQ(calls.size(), 3u);
}

TEST_F(QueuedEventTest, PublishedDuringDeliveryWaitsForTheNextOne)
{
    EventBus<EventDelivery::QUEUED, int> bus;
    std::vector<int> calls;
    EventSubscription subscription = bus.addListener([&](int value) {
        calls.push_back(value);
        bus.publish(value + 1);
    });

    bus.publish(1);
    EventQueue::getInstance().deliverPending();
    EXPECT_EQ(calls, (std::vector<int>{1}));
    EventQueue::getInstance().deliverPending();
    EXPECT_EQ(calls, (std::vector<int>{1, 2}));
}

TEST_F(QueuedEventTest, IsNotDeliveredToAListenerRemovedInBetween)
{
    EventBus<EventDelivery::QUEUED, int> bus;
    int calls = 0;
    EventSubscription subscription = bus.addListener([&](int) { ++calls; });
    bus.publish(1);
    subscription.unsubscribe();
    EventQueue::getInstance().deliverPending();
    EXPECT_EQ(calls, 0);
}

TEST_F(QueuedEventTest, CollectsFromManyThreadsAndCallsOnTheDeliveringThread)
{
    static constexpr int THREAD_COUNT = 8;
    static constexpr int EVENTS_PER_THREAD = 1000;

    EventBus<EventDelivery::QUEUED, int> bus;
    const std::thread::id deliveringThread = std::this_thread::get_id();
    int calls = 0;
    int callsElsewhere = 0;
    EventSubscription subscription = bus.addListener([&](int) {
        ++calls;
        if (std::this_thread::get_id() != deliveringThread) {
            ++callsElsewhere;
        }
    });

    std::vector<std::thread> publishers;
    for (int t = 0; t < THREAD_COUNT; ++t) {
        publishers.emplace_back([&]() {
            for (int i = 0; i < EVENTS_PER_THREAD; ++i) {
                bus.publish(i);
            }
        });
    }
    while (calls < THREAD_COUNT * EVENTS_PER_THREAD / 2) {
        EventQueue::getInstance().deliverPending();
    }
    for (std::thread &publisher : publishers) {
        publisher.join();
    }
    EventQueue::getInstance().deliverPending();
    EXPECT_EQ(calls, THREAD_COUNT * EVENTS_PER_THREAD);
    EXPECT_EQ(callsElsewhere, 0);
}
