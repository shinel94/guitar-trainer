#pragma once

#include "audio/AudioAnalyzer.h"
#include "game/TabLesson.h"

#include <cstddef>
#include <cstdint>

struct JudgeFeedback {
    JudgeResult result = JudgeResult::NONE;
    float signedErrorMs = 0.0f; // negative = FAST, positive = SLOW
    float timerSec = 0.0f;
    int stringIdx = 0;
};

class JudgeEngine {
public:
    void reset(uint64_t currentOnsetCount = 0);

    // Returns true if the first note of the lesson is played (|cents| <= 30 & onset)
    bool checkAutoStartTrigger(const TabLesson& lesson, const AudioAnalysisResult& analysis);

    void update(TabLesson& lesson,
                double rawClockMs,
                const AudioAnalysisResult& analysis,
                float syncOffsetMs,
                float judgmentWindowMs,
                float deltaTime);

    int getCombo() const { return combo_; }
    int getMaxCombo() const { return maxCombo_; }
    int getPerfectCount() const { return perfectCount_; }
    int getGoodCount() const { return goodCount_; }
    int getNoisyCount() const { return noisyCount_; }
    int getMissCount() const { return missCount_; }
    int getTotalScore() const { return perfectCount_ * 100 + goodCount_ * 70 + noisyCount_ * 30; }

    bool hasTimingSamples() const { return timingHitCount_ > 0; }
    float getAverageTimingErrorMs() const {
        return (timingHitCount_ > 0)
            ? static_cast<float>(timingErrorSumMs_ / static_cast<double>(timingHitCount_))
            : 0.0f;
    }

    const JudgeFeedback& getLastFeedback() const { return lastFeedback_; }

private:
    size_t currentNoteIdx_ = 0;
    uint64_t lastConsumedOnsetCount_ = 0;
    uint64_t pendingOnsetCount_ = 0;
    double pendingOnsetClockMs_ = 0.0;
    bool hasPendingOnset_ = false;

    int combo_ = 0;
    int maxCombo_ = 0;
    int perfectCount_ = 0;
    int goodCount_ = 0;
    int noisyCount_ = 0;
    int missCount_ = 0;

    double timingErrorSumMs_ = 0.0;
    int timingHitCount_ = 0;

    JudgeFeedback lastFeedback_{};
};
