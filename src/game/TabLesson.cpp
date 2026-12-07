#include "TabLesson.h"
#include "core/JsonLite.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
constexpr int kOpenStringMidi[6] = {
    40, // 6th: E2
    45, // 5th: A2
    50, // 4th: D3
    55, // 3rd: G3
    59, // 2nd: B3
    64  // 1st: E4
};
} // namespace

int TabLesson::computeMidiNote(int stringIdx, int fret) {
    int clampedIdx = std::clamp(stringIdx, 0, 5);
    return kOpenStringMidi[clampedIdx] + fret;
}

float TabLesson::midiToFreq(int midiNote) {
    return 440.0f * std::pow(2.0f, static_cast<float>(midiNote - 69) / 12.0f);
}

std::vector<LessonEntry> TabLesson::scanLessons(const std::string& directory) {
    std::vector<LessonEntry> entries;
    if (std::filesystem::exists(directory) && std::filesystem::is_directory(directory)) {
        std::vector<std::filesystem::path> jsonFiles;
        for (const auto& entry : std::filesystem::directory_iterator(directory)) {
            if (entry.is_regular_file() && entry.path().extension() == ".json") {
                jsonFiles.push_back(entry.path());
            }
        }
        std::sort(jsonFiles.begin(), jsonFiles.end());

        for (const auto& p : jsonFiles) {
            TabLesson parsed;
            if (loadFromFile(p.string(), parsed)) {
                entries.push_back({p.string(), parsed.title, parsed.bpm, false, LessonType::CHROMATIC});
            }
        }
    }

    if (entries.empty()) {
        entries.push_back({"", "크로매틱 연습 (Chromatic)", 80.0, true, LessonType::CHROMATIC});
        entries.push_back({"", "C Major 스케일", 80.0, true, LessonType::C_MAJOR_SCALE});
    }
    return entries;
}

bool TabLesson::loadFromFile(const std::string& path, TabLesson& outLesson) {
    std::ifstream file(path);
    if (!file.is_open()) return false;

    std::stringstream ss;
    ss << file.rdbuf();
    const std::string content = ss.str();

    TabLesson lesson;
    lesson.title = JsonLite::extractString(content, "title");
    if (lesson.title.empty()) {
        lesson.title = std::filesystem::path(path).stem().string();
    }
    lesson.subtitle = JsonLite::extractString(content, "subtitle");

    double bpmVal = 80.0;
    if (JsonLite::extractNumber(content, "bpm", bpmVal)) {
        lesson.bpm = std::clamp(bpmVal, 30.0, 240.0);
    }

    const double beatMs = 60000.0 / lesson.bpm;
    lesson.leadInMs = 4.0 * beatMs;
    double currentMs = lesson.leadInMs;

    size_t notesKey = content.find("\"notes\"");
    if (notesKey == std::string::npos) return false;
    size_t arrStart = content.find('[', notesKey);
    size_t arrEnd = content.rfind(']');
    if (arrStart == std::string::npos || arrEnd == std::string::npos || arrEnd <= arrStart) {
        return false;
    }

    size_t pos = arrStart + 1;
    while (pos < arrEnd) {
        size_t objStart = content.find('{', pos);
        if (objStart == std::string::npos || objStart >= arrEnd) break;
        size_t objEnd = content.find('}', objStart);
        if (objEnd == std::string::npos || objEnd > arrEnd) break;

        std::string obj = content.substr(objStart, objEnd - objStart + 1);
        double stringNum = 6.0;
        double fretNum = 0.0;
        double beats = 1.0;

        if (JsonLite::extractNumber(obj, "string", stringNum) &&
            JsonLite::extractNumber(obj, "fret", fretNum)) {
            JsonLite::extractNumber(obj, "beats", beats);
            beats = std::clamp(beats, 0.125, 16.0);

            int strInt = std::clamp(static_cast<int>(std::round(stringNum)), 1, 6);
            int stringIdx = 6 - strInt; // 6th string -> 0, 1st string -> 5
            int fret = std::clamp(static_cast<int>(std::round(fretNum)), 0, 24);

            NoteEvent ev;
            ev.timeMs = currentMs;
            ev.durationMs = beats * beatMs * 0.9;
            ev.stringIdx = stringIdx;
            ev.fret = fret;
            ev.midiNote = computeMidiNote(stringIdx, fret);
            ev.targetFreq = midiToFreq(ev.midiNote);
            lesson.notes.push_back(ev);

            currentMs += beats * beatMs;
        }
        pos = objEnd + 1;
    }

    if (lesson.notes.empty()) return false;

    lesson.totalDurationMs = currentMs + 1500.0;
    outLesson = std::move(lesson);
    return true;
}

TabLesson TabLesson::createLesson(LessonType type, double bpm) {
    switch (type) {
        case LessonType::CHROMATIC:
            return createChromaticLesson(bpm);
        case LessonType::C_MAJOR_SCALE:
            return createCMajorScaleLesson(bpm);
    }
    return createChromaticLesson(bpm);
}

TabLesson TabLesson::createChromaticLesson(double bpm) {
    TabLesson lesson;
    lesson.title = "크로매틱 연습 (Chromatic)";
    lesson.subtitle = "Frets 1-2-3-4 across all 6 strings";
    lesson.bpm = bpm;

    const double beatMs = 60000.0 / bpm;
    lesson.leadInMs = 4.0 * beatMs;
    double currentMs = lesson.leadInMs;

    for (int strIdx = 0; strIdx < 6; ++strIdx) {
        for (int fret = 1; fret <= 4; ++fret) {
            NoteEvent ev;
            ev.timeMs = currentMs;
            ev.durationMs = beatMs * 0.9;
            ev.stringIdx = strIdx;
            ev.fret = fret;
            ev.midiNote = computeMidiNote(strIdx, fret);
            ev.targetFreq = midiToFreq(ev.midiNote);
            lesson.notes.push_back(ev);
            currentMs += beatMs;
        }
    }

    lesson.totalDurationMs = currentMs + 1500.0;
    return lesson;
}

TabLesson TabLesson::createCMajorScaleLesson(double bpm) {
    TabLesson lesson;
    lesson.title = "C Major 스케일";
    lesson.subtitle = "C3 -> G4 -> C3 ascending & descending";
    lesson.bpm = bpm;

    const double beatMs = 60000.0 / bpm;
    lesson.leadInMs = 4.0 * beatMs;

    struct TabStep {
        int stringIdx;
        int fret;
    };

    const TabStep steps[] = {
        {1, 3}, {2, 0}, {2, 2}, {2, 3}, {3, 0}, {3, 2},
        {4, 0}, {4, 1}, {4, 3}, {5, 0}, {5, 1}, {5, 3},
        {5, 1}, {5, 0}, {4, 3}, {4, 1}, {4, 0}, {3, 2},
        {3, 0}, {2, 3}, {2, 2}, {2, 0}, {1, 3}
    };

    double currentMs = lesson.leadInMs;
    for (const auto& step : steps) {
        NoteEvent ev;
        ev.timeMs = currentMs;
        ev.durationMs = beatMs * 0.9;
        ev.stringIdx = step.stringIdx;
        ev.fret = step.fret;
        ev.midiNote = computeMidiNote(step.stringIdx, step.fret);
        ev.targetFreq = midiToFreq(ev.midiNote);
        lesson.notes.push_back(ev);
        currentMs += beatMs;
    }

    lesson.totalDurationMs = currentMs + 1500.0;
    return lesson;
}
