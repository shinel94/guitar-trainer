#pragma once

#include <string>

enum class AppState {
    MAIN_MENU,
    SETTINGS_TUNING,
    LESSON_WAIT,
    LESSON_ACTIVE,
    LESSON_RESULT
};

struct AppSettings {
    int audioApiId = 0;
    std::string inputDeviceName;
    unsigned int inputChannel = 0;
    unsigned int sampleRate = 48000;
    unsigned int bufferSize = 128;
    float inputGain = 1.0f;
    float syncOffsetMs = 0.0f;       // -200.0 ~ +200.0 ms
    float judgmentWindowMs = 90.0f;  // 30.0 ~ 100.0 ms
};
