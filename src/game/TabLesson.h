#pragma once

#include <string>
#include <vector>

enum class JudgeResult {
    NONE,
    PERFECT,
    GOOD,
    NOISY,
    MISS
};

struct NoteEvent {
    double timeMs = 0.0;
    double durationMs = 500.0;
    int stringIdx = 0; // 0: 6th (E2) ~ 5: 1st (E4)
    int fret = 0;
    int midiNote = 40;
    float targetFreq = 82.41f;
    JudgeResult judgeResult = JudgeResult::NONE;
};

enum class LessonType {
    CHROMATIC,
    C_MAJOR_SCALE
};

struct LessonEntry {
    std::string filePath;
    std::string title;
    double bpm = 80.0;
    bool isBuiltInFallback = false;
    LessonType fallbackType = LessonType::CHROMATIC;
};

struct TabLesson {
    std::string title;
    std::string subtitle;
    double bpm = 80.0;
    double leadInMs = 2000.0;
    double totalDurationMs = 0.0;
    std::vector<NoteEvent> notes;

    static int computeMidiNote(int stringIdx, int fret);
    static float midiToFreq(int midiNote);

    static std::vector<LessonEntry> scanLessons(const std::string& directory = "assets/lessons");
    static bool loadFromFile(const std::string& path, TabLesson& outLesson);

    static TabLesson createLesson(LessonType type, double bpm = 80.0);
    static TabLesson createChromaticLesson(double bpm = 80.0);
    static TabLesson createCMajorScaleLesson(double bpm = 80.0);
};
