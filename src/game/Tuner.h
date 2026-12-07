#pragma once

#include <array>

struct GuitarStringInfo {
    const char* name;
    int stringNumber; // 6 (lowest E2) down to 1 (highest E4)
    float frequencyHz;
};

struct TunerResult {
    bool isValid = false;
    int stringIndex = -1; // 0: E2 (6th) ~ 5: E4 (1st)
    const char* stringName = "--";
    float targetFreq = 0.0f;
    float detectedFreq = 0.0f;
    float cents = 0.0f;
    bool inTune = false;  // |cents| <= 5.0
};

class Tuner {
public:
    static constexpr int STRING_COUNT = 6;

    static const std::array<GuitarStringInfo, STRING_COUNT>& getStandardStrings();
    static TunerResult analyze(float detectedFreq, float confidence, float minConfidence = 0.50f);
};
