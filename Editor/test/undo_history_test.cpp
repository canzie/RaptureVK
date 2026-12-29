#include "undo/UndoHistory.h"

#include <gtest/gtest.h>

#include <memory>

class CountedRecord : public UndoRecordBase {
  public:
    explicit CountedRecord(int &undoCount) : m_undoCount(&undoCount) {}

    void undo() override { (*m_undoCount)++; }
    void redo() override { (*m_undoCount)--; }
    size_t byteSize() const override { return 10; }

  private:
    int *m_undoCount = nullptr;
};

static int s_countUndoableSteps(UndoHistory &history, const int &undoCount)
{
    while (history.undo()) {
    }
    return undoCount;
}

static void s_recordSteps(UndoHistory &history, int &undoCount, int stepCount)
{
    for (int i = 0; i < stepCount; i++) {
        history.record(std::make_unique<CountedRecord>(undoCount));
        history.commit();
    }
}

TEST(UndoHistoryTest, LoweringTheStepLimitForgetsTheOldestSteps)
{
    int undoCount = 0;
    UndoHistory history({.maxSteps = 10, .maxBytes = 1000});
    s_recordSteps(history, undoCount, 5);
    history.setLimits({.maxSteps = 2, .maxBytes = 1000});
    EXPECT_EQ(s_countUndoableSteps(history, undoCount), 2);
}

TEST(UndoHistoryTest, LoweringTheMemoryLimitForgetsTheOldestSteps)
{
    int undoCount = 0;
    UndoHistory history({.maxSteps = 10, .maxBytes = 1000});
    s_recordSteps(history, undoCount, 5);
    history.setLimits({.maxSteps = 10, .maxBytes = 35});
    EXPECT_EQ(s_countUndoableSteps(history, undoCount), 3);
}
