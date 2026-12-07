#include "Tuner.h"

#include <algorithm>
#include <cmath>
#include <limits>

const std::array<GuitarStringInfo, Tuner::STRING_COUNT>& Tuner::getStandardStrings() {
    static const std::array<GuitarStringInfo, STRING_COUNT> kStrings = {{
        {"E2", 6, 82.41f},
        {"A2", 5, 110.00f},
        {"D3", 4, 146.83f},
        {"G3", 3, 196.00f},
        {"B3", 2, 246.94f},
        {"E4", 1, 329.63f}
    }};
    return kStrings;
}

TunerResult Tuner::analyze(float detectedFreq, float confidence, float minConfidence) {
    TunerResult result;
    if (detectedFreq <= 0.0f || confidence < minConfidence) {
        return result;
    }

    const auto& strings = getStandardStrings();
    int bestIdx = 0;
    float bestAbsCents = std::numeric_limits<float>::max();
    float bestCents = 0.0f;

    for (int i = 0; i < STRING_COUNT; ++i) {
        float cents = 1200.0f * std::log2(detectedFreq / strings[i].frequencyHz);
        float absCents = std::abs(cents);
        if (absCents < bestAbsCents) {
            bestAbsCents = absCents;
            bestCents = cents;
            bestIdx = i;
        }
    }

    result.isValid = true;
    result.stringIndex = bestIdx;
    result.stringName = strings[bestIdx].name;
    result.targetFreq = strings[bestIdx].frequencyHz;
    result.detectedFreq = detectedFreq;
    result.cents = bestCents;
    result.inTune = (std::abs(bestCents) <= 5.0f);
    return result;
}
