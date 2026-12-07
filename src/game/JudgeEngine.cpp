#include "JudgeEngine.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kPitchToleranceCents = 30.0f;
constexpr float kAutoStartToleranceCents = 35.0f;
constexpr float kPurityThreshold = 0.60f;
constexpr double kPerfectWindowMs = 40.0;
constexpr float kMinConfidence = 0.50f;
} // namespace

void JudgeEngine::reset(uint64_t currentOnsetCount) {
    currentNoteIdx_ = 0;
    lastConsumedOnsetCount_ = currentOnsetCount;
    pendingOnsetCount_ = currentOnsetCount;
    pendingOnsetClockMs_ = 0.0;
    hasPendingOnset_ = false;
    combo_ = 0;
    maxCombo_ = 0;
    perfectCount_ = 0;
    goodCount_ = 0;
    noisyCount_ = 0;
    missCount_ = 0;
    timingErrorSumMs_ = 0.0;
    timingHitCount_ = 0;
    lastFeedback_ = JudgeFeedback{};
}

bool JudgeEngine::checkAutoStartTrigger(const TabLesson& lesson, const AudioAnalysisResult& analysis) {
    if (lesson.notes.empty()) return false;
    if (!analysis.isOnset && analysis.onsetCount == lastConsumedOnsetCount_) return false;
    if (analysis.detectedFreq <= 0.0f || analysis.confidence < kMinConfidence) return false;

    float cents = std::abs(1200.0f * std::log2(analysis.detectedFreq / lesson.notes[0].targetFreq));
    if (cents <= kAutoStartToleranceCents) {
        lastConsumedOnsetCount_ = analysis.onsetCount;
        return true;
    }
    return false;
}

void JudgeEngine::update(TabLesson& lesson,
                         double rawClockMs,
                         const AudioAnalysisResult& analysis,
                         float syncOffsetMs,
                         float judgmentWindowMs,
                         float deltaTime) {
    if (lastFeedback_.timerSec > 0.0f) {
        lastFeedback_.timerSec = std::max(0.0f, lastFeedback_.timerSec - deltaTime);
    }

    const double adjustedClockMs = rawClockMs - static_cast<double>(syncOffsetMs);

    // 1. Mark overdue notes as MISS
    while (currentNoteIdx_ < lesson.notes.size()) {
        NoteEvent& note = lesson.notes[currentNoteIdx_];
        if (adjustedClockMs > note.timeMs + static_cast<double>(judgmentWindowMs)) {
            note.judgeResult = JudgeResult::MISS;
            ++missCount_;
            combo_ = 0;
            lastFeedback_ = {JudgeResult::MISS, 0.0f, 0.75f, note.stringIdx};
            ++currentNoteIdx_;
        } else {
            break;
        }
    }

    if (currentNoteIdx_ >= lesson.notes.size()) {
        return;
    }

    // 2. Capture new onset timestamp and wait ~25ms for the 2048-sample FFT/MPM window
    //    to fill with the newly plucked note (prevents judging with the previous note's tail)
    if (analysis.onsetCount != lastConsumedOnsetCount_ &&
        analysis.onsetCount != pendingOnsetCount_) {
        pendingOnsetCount_ = analysis.onsetCount;
        pendingOnsetClockMs_ = adjustedClockMs;
        hasPendingOnset_ = true;
    }

    NoteEvent& activeNote = lesson.notes[currentNoteIdx_];
    if (hasPendingOnset_) {
        const double onsetAgeMs = adjustedClockMs - pendingOnsetClockMs_;
        if (onsetAgeMs > 70.0) {
            // Timed out waiting for valid matching pitch -> wrong note
            lastConsumedOnsetCount_ = pendingOnsetCount_;
            hasPendingOnset_ = false;
            return;
        }

        // Wait at least 20ms so the new note dominates the analysis window
        if (onsetAgeMs >= 20.0 &&
            analysis.detectedFreq > 0.0f &&
            analysis.confidence >= kMinConfidence) {
            const double deltaMs = pendingOnsetClockMs_ - activeNote.timeMs;
            const double absDeltaMs = std::abs(deltaMs);
            if (absDeltaMs <= static_cast<double>(judgmentWindowMs)) {
                float cents = std::abs(1200.0f * std::log2(analysis.detectedFreq / activeNote.targetFreq));
                if (cents <= kPitchToleranceCents) {
                    lastConsumedOnsetCount_ = pendingOnsetCount_;
                    hasPendingOnset_ = false;
                    timingErrorSumMs_ += deltaMs;
                    ++timingHitCount_;

                    if (analysis.purity < kPurityThreshold) {
                        activeNote.judgeResult = JudgeResult::NOISY;
                        ++noisyCount_;
                        combo_ = 0;
                    } else if (absDeltaMs <= kPerfectWindowMs) {
                        activeNote.judgeResult = JudgeResult::PERFECT;
                        ++perfectCount_;
                        ++combo_;
                        maxCombo_ = std::max(maxCombo_, combo_);
                    } else {
                        activeNote.judgeResult = JudgeResult::GOOD;
                        ++goodCount_;
                        ++combo_;
                        maxCombo_ = std::max(maxCombo_, combo_);
                    }

                    lastFeedback_ = {activeNote.judgeResult, static_cast<float>(deltaMs), 0.85f, activeNote.stringIdx};
                    ++currentNoteIdx_;
                }
            } else {
                lastConsumedOnsetCount_ = pendingOnsetCount_;
                hasPendingOnset_ = false;
            }
        }
    }
}
