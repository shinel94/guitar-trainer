#pragma once

#include "audio/AudioEngine.h"
#include "audio/SynthAudio.h"
#include "core/AppState.h"
#include "game/JudgeEngine.h"
#include "game/TabLesson.h"
#include "raylib.h"

#include <vector>

enum class LessonAction {
    NONE,
    START_ACTIVE,
    RESTART,
    RETURN_TO_MENU,
    FINISHED
};

class LessonScreen {
public:
    LessonScreen(AudioEngine& audioEngine, SynthAudio& synthAudio, AppSettings& settings);
    ~LessonScreen();

    void initialize();
    void shutdown();

    void loadLesson(LessonType type);
    void loadLessonEntry(const LessonEntry& entry);
    void startPlayback(bool triggeredByFirstNote = false);
    void resetToWait();

    LessonAction updateAndRender(int screenWidth, int screenHeight,
                                 AppState currentState, const Font& uiFont,
                                 float deltaTime);

private:
    void renderStageArea(Rectangle area, double currentClockMs, bool isActive, const Font& uiFont);
    void renderPixelGuitarist(float centerX, float groundY, float pixelScale, int frameIdx, float beatPulse) const;
    void renderStaffTrack(Rectangle area, double currentClockMs, float judgeX, float pixelsPerMs, const Font& uiFont) const;
    void renderTabTrack(Rectangle area, double currentClockMs, float judgeX, float pixelsPerMs, const Font& uiFont) const;
    void renderJudgmentAndCombo(float judgeX, float staffY, float tabY, float tabH, const Font& uiFont) const;
    void renderProgressBar(Rectangle area, double currentClockMs, const Font& uiFont) const;
    LessonAction renderWaitOverlay(int w, int h, const Font& uiFont) const;
    LessonAction renderPauseOverlay(int w, int h, const Font& uiFont);

    static void midiToWrittenStaffStep(int midiNote, int& outDiatonicStep, bool& outIsSharp);

    AudioEngine& audioEngine_;
    SynthAudio& synthAudio_;
    AppSettings& settings_;
    TabLesson lesson_;
    JudgeEngine judgeEngine_;

    std::vector<float> waveform_;
    Texture2D stageBgTexture_{};
    bool hasStageBg_ = false;

    double lessonStartAudioClockMs_ = 0.0;
    double fallbackClockMs_ = 0.0;
    bool useAudioClock_ = false;
    bool isPaused_ = false;
    size_t nextSynthNoteIdx_ = 0;
};
