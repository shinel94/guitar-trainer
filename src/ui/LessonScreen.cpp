#include "LessonScreen.h"
#include "ResultModal.h"
#include "UiHelpers.h"
#include "core/ConfigManager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

LessonScreen::LessonScreen(AudioEngine& audioEngine, SynthAudio& synthAudio, AppSettings& settings)
    : audioEngine_(audioEngine)
    , synthAudio_(synthAudio)
    , settings_(settings) {
    waveform_.reserve(AudioEngine::WAVEFORM_BUFFER_SIZE);
    loadLesson(LessonType::CHROMATIC);
}

LessonScreen::~LessonScreen() {
    shutdown();
}

void LessonScreen::initialize() {
    if (hasStageBg_) return;
    const char* candidates[] = {
        "assets/images/lesson_stage_bg.png",
        "assets/images/lesson_stage_bg.jpg"
    };
    for (const char* path : candidates) {
        if (std::filesystem::exists(path)) {
            stageBgTexture_ = LoadTexture(path);
            if (stageBgTexture_.id != 0) {
                hasStageBg_ = true;
                SetTextureFilter(stageBgTexture_, TEXTURE_FILTER_POINT);
                break;
            }
        }
    }
}

void LessonScreen::shutdown() {
    if (hasStageBg_) {
        UnloadTexture(stageBgTexture_);
        stageBgTexture_ = Texture2D{};
        hasStageBg_ = false;
    }
}

void LessonScreen::loadLesson(LessonType type) {
    lesson_ = TabLesson::createLesson(type, 80.0);
    resetToWait();
}

void LessonScreen::loadLessonEntry(const LessonEntry& entry) {
    if (!entry.isBuiltInFallback && !entry.filePath.empty()) {
        TabLesson loaded;
        if (TabLesson::loadFromFile(entry.filePath, loaded)) {
            lesson_ = std::move(loaded);
            resetToWait();
            return;
        }
    }
    loadLesson(entry.fallbackType);
}

void LessonScreen::resetToWait() {
    lessonStartAudioClockMs_ = 0.0;
    fallbackClockMs_ = 0.0;
    useAudioClock_ = false;
    isPaused_ = false;
    nextSynthNoteIdx_ = 0;
    for (auto& note : lesson_.notes) {
        note.judgeResult = JudgeResult::NONE;
    }
    judgeEngine_.reset(audioEngine_.getAnalysisResult().onsetCount);
}

void LessonScreen::startPlayback(bool triggeredByFirstNote) {
    useAudioClock_ = audioEngine_.isRunning();
    double offsetMs = (triggeredByFirstNote && !lesson_.notes.empty())
        ? std::max(0.0, lesson_.notes[0].timeMs - 15.0)
        : 0.0;

    lessonStartAudioClockMs_ = audioEngine_.getMasterClockMs() - offsetMs;
    fallbackClockMs_ = offsetMs;
    isPaused_ = false;
    nextSynthNoteIdx_ = triggeredByFirstNote ? 1 : 0;
    judgeEngine_.reset(audioEngine_.getAnalysisResult().onsetCount);
}

void LessonScreen::midiToWrittenStaffStep(int midiNote, int& outDiatonicStep, bool& outIsSharp) {
    int writtenMidi = midiNote + 12;
    int octave = (writtenMidi / 12) - 1;
    int semitone = writtenMidi % 12;

    static constexpr int kDiatonicMap[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    static constexpr bool kSharpMap[12] = {false, true, false, true, false, false, true, false, true, false, true, false};

    outDiatonicStep = (octave - 4) * 7 + kDiatonicMap[semitone];
    outIsSharp = kSharpMap[semitone];
}

LessonAction LessonScreen::updateAndRender(int screenWidth, int screenHeight,
                                           AppState currentState, const Font& uiFont,
                                           float deltaTime) {
    if (currentState == AppState::LESSON_ACTIVE && IsKeyPressed(KEY_ESCAPE)) {
        isPaused_ = !isPaused_;
    }

    // Run DSP analysis on latest audio snapshot when audio stream is running
    AudioAnalysisResult analysis{};
    if (audioEngine_.isRunning()) {
        audioEngine_.copyRecentWaveform(waveform_);
        audioEngine_.updateAnalysis(waveform_);
        analysis = audioEngine_.getAnalysisResult();
    }

    // First-note auto-start trigger in LESSON_WAIT
    bool autoStarted = false;
    if (currentState == AppState::LESSON_WAIT && audioEngine_.isRunning()) {
        if (judgeEngine_.checkAutoStartTrigger(lesson_, analysis)) {
            autoStarted = true;
        }
    }

    double currentClockMs = 0.0;
    if (currentState == AppState::LESSON_ACTIVE) {
        if (!isPaused_) {
            if (useAudioClock_ && audioEngine_.isRunning()) {
                currentClockMs = audioEngine_.getMasterClockMs() - lessonStartAudioClockMs_;
            } else {
                fallbackClockMs_ += static_cast<double>(deltaTime) * 1000.0;
                currentClockMs = fallbackClockMs_;
            }
        } else {
            currentClockMs = (useAudioClock_ && audioEngine_.isRunning())
                ? (audioEngine_.getMasterClockMs() - lessonStartAudioClockMs_)
                : fallbackClockMs_;
        }
    } else if (currentState == AppState::LESSON_RESULT) {
        currentClockMs = lesson_.totalDurationMs;
    }

    // Trigger synth note when each NoteEvent crosses the judgment line
    if (currentState == AppState::LESSON_ACTIVE && !isPaused_) {
        while (nextSynthNoteIdx_ < lesson_.notes.size() &&
               currentClockMs >= lesson_.notes[nextSynthNoteIdx_].timeMs) {
            const auto& n = lesson_.notes[nextSynthNoteIdx_];
            synthAudio_.triggerNote(n.targetFreq, static_cast<float>(n.durationMs / 1000.0));
            ++nextSynthNoteIdx_;
        }

        if (audioEngine_.isRunning()) {
            judgeEngine_.update(lesson_,
                                currentClockMs,
                                analysis,
                                settings_.syncOffsetMs,
                                settings_.judgmentWindowMs,
                                deltaTime);
        }
    }

    const float w = static_cast<float>(screenWidth);
    const float h = static_cast<float>(screenHeight);
    const float marginX = 24.0f;
    const float trackW = w - marginX * 2.0f;
    const float judgeX = w * 0.20f;
    const float pixelsPerMs = 0.22f;

    const float stageH = std::floor(h * 0.525f);
    const float scoreTotalH = std::floor(h * 0.40f);
    const float gapBetweenTracks = 4.0f;
    const float staffH = std::floor((scoreTotalH - gapBetweenTracks) / 3.0f);
    const float tabH = scoreTotalH - gapBetweenTracks - staffH;

    const float staffY = stageH + 6.0f;
    const float tabY = staffY + staffH + gapBetweenTracks;
    const float progY = tabY + tabH + 8.0f;
    const float progH = std::max(22.0f, h - progY - 8.0f);

    // 1. Game Stage Area
    renderStageArea({0.0f, 0.0f, w, stageH}, currentClockMs,
                    currentState == AppState::LESSON_ACTIVE && !isPaused_, uiFont);

    // 2. Score Area (40% total: 1/3 Staff + 2/3 TAB)
    renderStaffTrack({marginX, staffY, trackW, staffH}, currentClockMs, judgeX, pixelsPerMs, uiFont);
    renderTabTrack({marginX, tabY, trackW, tabH}, currentClockMs, judgeX, pixelsPerMs, uiFont);

    // Judgment Line
    DrawLineEx({judgeX, staffY - 2.0f}, {judgeX, tabY + tabH + 2.0f}, 3.0f, Color{245, 158, 11, 255});
    DrawTriangle({judgeX - 6.0f, staffY - 10.0f},
                 {judgeX + 6.0f, staffY - 10.0f},
                 {judgeX, staffY - 1.0f},
                 Color{245, 158, 11, 255});
    DrawTextEx(uiFont, "판정선", {judgeX - 20.0f, staffY - 27.0f}, 14.0f, 1.0f, Color{251, 191, 36, 255});

    // Real-time Judgment, FAST/SLOW Timing Error, and Live Pitch Debug
    if (currentState == AppState::LESSON_ACTIVE) {
        renderJudgmentAndCombo(judgeX, staffY, tabY, tabH, uiFont);
    }

    if (audioEngine_.isRunning()) {
        char pitchDbg[96];
        if (analysis.detectedFreq > 0.0f && analysis.confidence >= 0.50f) {
            std::snprintf(pitchDbg, sizeof(pitchDbg), "Input: %.1f Hz (Purity %.0f%%)",
                          analysis.detectedFreq, analysis.purity * 100.0f);
        } else {
            std::snprintf(pitchDbg, sizeof(pitchDbg), "Input: -- Hz");
        }
        DrawTextEx(uiFont, pitchDbg, {judgeX + 430.0f, staffY - 26.0f}, 15.0f, 1.0f, Color{148, 163, 184, 230});
    }

    // 3. Bottom Progress Bar
    renderProgressBar({marginX, progY, trackW, progH}, currentClockMs, uiFont);

    // 4. State Overlays & Transitions
    if (autoStarted) {
        startPlayback(true);
        return LessonAction::START_ACTIVE;
    }
    if (currentState == AppState::LESSON_WAIT) {
        return renderWaitOverlay(screenWidth, screenHeight, uiFont);
    }
    if (currentState == AppState::LESSON_ACTIVE && isPaused_) {
        return renderPauseOverlay(screenWidth, screenHeight, uiFont);
    }
    if (currentState == AppState::LESSON_RESULT) {
        ResultModalAction resAct = ResultModal::render(
            screenWidth, screenHeight,
            static_cast<int>(lesson_.notes.size()),
            judgeEngine_, settings_, uiFont);
        if (resAct == ResultModalAction::RETRY) return LessonAction::RESTART;
        if (resAct == ResultModalAction::RETURN_TO_MENU) return LessonAction::RETURN_TO_MENU;
        return LessonAction::NONE;
    }

    if (currentState == AppState::LESSON_ACTIVE && currentClockMs >= lesson_.totalDurationMs) {
        return LessonAction::FINISHED;
    }

    return LessonAction::NONE;
}

void LessonScreen::renderStageArea(Rectangle area, double currentClockMs, bool isActive, const Font& uiFont) {
    const double beatMs = 60000.0 / std::max(30.0, lesson_.bpm);
    const double alignedBeats = (currentClockMs - lesson_.leadInMs) / beatMs;
    const double floorBeats = std::floor(alignedBeats);
    const float beatFrac = static_cast<float>(alignedBeats - floorBeats);
    const float beatPulse = std::exp(-beatFrac * 4.5f);
    const int currentBeatInBar = ((static_cast<int>(floorBeats) % 4) + 4) % 4;
    const int animFrame = isActive ? (((static_cast<int>(std::floor(alignedBeats * 2.0)) + 1) % 4 + 4) % 4) : 0;
    const double scrollBeats = std::max(0.0, currentClockMs / beatMs);

    BeginScissorMode(static_cast<int>(area.x), static_cast<int>(area.y),
                     static_cast<int>(area.width), static_cast<int>(area.height));

    if (hasStageBg_) {
        float scale = area.height / static_cast<float>(stageBgTexture_.height);
        float tileW = static_cast<float>(stageBgTexture_.width) * scale;
        float scrollOffset = std::fmod(static_cast<float>(scrollBeats) * 56.0f, tileW);

        for (float drawX = -scrollOffset; drawX < area.width; drawX += tileW) {
            Rectangle src = {0, 0, static_cast<float>(stageBgTexture_.width), static_cast<float>(stageBgTexture_.height)};
            Rectangle dst = {drawX, area.y, tileW, area.height};
            DrawTexturePro(stageBgTexture_, src, dst, {0, 0}, 0.0f, WHITE);
        }
    } else {
        DrawRectangleGradientV(static_cast<int>(area.x), static_cast<int>(area.y),
                               static_cast<int>(area.width), static_cast<int>(area.height),
                               Color{10, 16, 28, 255}, Color{18, 28, 44, 255});

        const float wallTileW = 320.0f;
        const float wallScroll = std::fmod(static_cast<float>(scrollBeats) * 28.0f, wallTileW);
        const int floorY = static_cast<int>(area.y + area.height * 0.78f);

        for (float wx = -wallScroll; wx < area.width; wx += wallTileW) {
            DrawRectangle(static_cast<int>(wx + 24), static_cast<int>(area.y + 56), 110, 120, Color{16, 24, 38, 255});
            DrawRectangleLines(static_cast<int>(wx + 24), static_cast<int>(area.y + 56), 110, 120, Color{30, 44, 66, 255});
            DrawRectangle(static_cast<int>(wx + 175), floorY - 96, 84, 96, Color{20, 26, 36, 255});
            DrawRectangleLines(static_cast<int>(wx + 175), floorY - 96, 84, 96, Color{42, 54, 72, 255});
            DrawRectangle(static_cast<int>(wx + 183), floorY - 64, 68, 56, Color{14, 18, 24, 255});
            Color ledCol = (beatPulse > 0.4f) ? Color{251, 191, 36, 255} : Color{180, 100, 20, 220};
            DrawRectangle(static_cast<int>(wx + 244), floorY - 86, 6, 6, ledCol);
            DrawCircle(static_cast<int>(wx + 80), static_cast<int>(area.y + 48), 4.0f, Color{251, 191, 36, 180});
            DrawCircle(static_cast<int>(wx + 240), static_cast<int>(area.y + 52), 4.0f, Color{56, 189, 248, 160});
        }

        DrawRectangle(0, floorY, static_cast<int>(area.width), static_cast<int>(area.height) - floorY, Color{24, 20, 18, 255});
        DrawLine(0, floorY, static_cast<int>(area.width), floorY, Color{56, 189, 248, 100});
        float plankSpacing = 80.0f;
        float scrollOffset = std::fmod(static_cast<float>(scrollBeats) * 56.0f, plankSpacing);
        for (float px = -scrollOffset; px < area.width; px += plankSpacing) {
            DrawLine(static_cast<int>(px), floorY, static_cast<int>(px - 30.0f), static_cast<int>(area.height), Color{45, 36, 30, 210});
        }
    }

    unsigned char spotAlpha = static_cast<unsigned char>(18 + static_cast<int>(beatPulse * 28.0f));
    DrawTriangle({area.width * 0.22f, 0.0f},
                 {area.width * 0.06f, area.height},
                 {area.width * 0.36f, area.height},
                 Color{56, 189, 248, spotAlpha});
    DrawTriangle({area.width * 0.78f, 0.0f},
                 {area.width * 0.62f, area.height},
                 {area.width * 0.94f, area.height},
                 Color{251, 191, 36, static_cast<unsigned char>(spotAlpha * 0.75f)});

    DrawRectangleGradientV(0, static_cast<int>(area.height - 40.0f),
                           static_cast<int>(area.width), 40,
                           Color{12, 17, 24, 0}, Color{12, 17, 24, 220});

    float pixelScale = std::clamp(area.height / 76.0f, 3.0f, 5.5f);
    renderPixelGuitarist(area.width * 0.20f, area.y + area.height * 0.90f,
                         pixelScale, animFrame, isActive ? beatPulse : 0.0f);

    // Top HUD bar over stage
    DrawRectangle(0, 0, static_cast<int>(area.width), 46, Color{8, 13, 20, 175});
    DrawTextEx(uiFont, lesson_.title.c_str(), {20.0f, 11.0f}, 21.0f, 1.0f, Color{241, 245, 249, 255});

    // 4-Beat BPM indicator dots
    float beatStartX = 210.0f;
    for (int b = 0; b < 4; ++b) {
        bool activeBeat = isActive && (b == currentBeatInBar);
        Color dotCol = activeBeat
            ? (b == 0 ? Color{245, 158, 11, 255} : Color{56, 189, 248, 255})
            : Color{51, 65, 85, 200};
        float r = activeBeat ? (6.5f + beatPulse * 2.5f) : 5.5f;
        DrawCircle(static_cast<int>(beatStartX + b * 22.0f), 23, r, dotCol);
    }

    // Score & Combo readout in HUD
    char scoreBuf[64];
    std::snprintf(scoreBuf, sizeof(scoreBuf), "Score: %d  |  Combo: %d",
                  judgeEngine_.getTotalScore(), judgeEngine_.getCombo());
    DrawTextEx(uiFont, scoreBuf, {320.0f, 14.0f}, 17.0f, 1.0f, Color{226, 232, 240, 255});

    Vector2 mouse = GetMousePosition();

    // Rhythm-game Sync Offset Quick Controls: [-5] [Sync: +0ms] [+5] [Auto]
    float syncX = area.width - 635.0f;
    Rectangle syncMinusBtn = {syncX, 10.0f, 34.0f, 26.0f};
    Rectangle syncLabelBox = {syncX + 36.0f, 10.0f, 108.0f, 26.0f};
    Rectangle syncPlusBtn  = {syncX + 146.0f, 10.0f, 34.0f, 26.0f};
    Rectangle syncAutoBtn  = {syncX + 184.0f, 10.0f, 68.0f, 26.0f};

    auto drawSmallBtn = [&](Rectangle r, const char* txt, Color bg, Color border) {
        bool hov = CheckCollisionPointRec(mouse, r);
        DrawRectangleRounded(r, 0.3f, 6, hov ? Color{bg.r, bg.g, bg.b, 255} : bg);
        DrawRectangleRoundedLinesEx(r, 0.3f, 6, 1.0f, border);
        Vector2 sz = MeasureTextEx(uiFont, txt, 14.0f, 1.0f);
        DrawTextEx(uiFont, txt, {r.x + (r.width - sz.x) * 0.5f, r.y + 6.0f}, 14.0f, 1.0f, WHITE);
        return hov && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    };

    if (drawSmallBtn(syncMinusBtn, "-5", Color{30, 41, 59, 220}, Color{100, 116, 139, 220})) {
        settings_.syncOffsetMs = std::clamp(settings_.syncOffsetMs - 5.0f, -200.0f, 200.0f);
        ConfigManager::save(settings_);
    }
    char syncTxt[32];
    std::snprintf(syncTxt, sizeof(syncTxt), "Sync %+.0fms", settings_.syncOffsetMs);
    DrawRectangleRounded(syncLabelBox, 0.3f, 6, Color{15, 23, 34, 220});
    DrawRectangleRoundedLinesEx(syncLabelBox, 0.3f, 6, 1.0f, Color{56, 189, 248, 160});
    Vector2 slSz = MeasureTextEx(uiFont, syncTxt, 14.0f, 1.0f);
    DrawTextEx(uiFont, syncTxt, {syncLabelBox.x + (syncLabelBox.width - slSz.x) * 0.5f, syncLabelBox.y + 6.0f}, 14.0f, 1.0f, Color{186, 230, 253, 255});

    if (drawSmallBtn(syncPlusBtn, "+5", Color{30, 41, 59, 220}, Color{100, 116, 139, 220})) {
        settings_.syncOffsetMs = std::clamp(settings_.syncOffsetMs + 5.0f, -200.0f, 200.0f);
        ConfigManager::save(settings_);
    }
    if (judgeEngine_.hasTimingSamples()) {
        if (drawSmallBtn(syncAutoBtn, "AutoSync", Color{20, 83, 45, 220}, Color{74, 222, 128, 220})) {
            float avgErr = judgeEngine_.getAverageTimingErrorMs();
            settings_.syncOffsetMs = std::clamp(std::round(settings_.syncOffsetMs + avgErr), -200.0f, 200.0f);
            ConfigManager::save(settings_);
        }
    }

    // Monitor ON/OFF toggle button
    bool monOn = synthAudio_.isMonitorEnabled();
    Rectangle monBtn = {area.width - 372.0f, 10.0f, 108.0f, 26.0f};
    if (drawSmallBtn(monBtn, monOn ? "Guitar: ON" : "Guitar: OFF",
                     monOn ? Color{3, 105, 161, 220} : Color{51, 65, 85, 220},
                     monOn ? Color{56, 189, 248, 255} : Color{148, 163, 184, 200})) {
        synthAudio_.setMonitorEnabled(!monOn);
    }

    // Synth ON/OFF toggle button
    bool synthOn = synthAudio_.isEnabled();
    Rectangle synthBtn = {area.width - 256.0f, 10.0f, 100.0f, 26.0f};
    if (drawSmallBtn(synthBtn, synthOn ? "Synth: ON" : "Synth: OFF",
                     synthOn ? Color{21, 128, 61, 220} : Color{51, 65, 85, 220},
                     synthOn ? Color{74, 222, 128, 255} : Color{148, 163, 184, 200})) {
        synthAudio_.setEnabled(!synthOn);
    }

    char bpmBuf[32];
    std::snprintf(bpmBuf, sizeof(bpmBuf), "BPM %.0f | ESC", lesson_.bpm);
    DrawTextEx(uiFont, bpmBuf, {area.width - 146.0f, 14.0f}, 15.0f, 1.0f, Color{186, 230, 253, 255});

    EndScissorMode();
}

void LessonScreen::renderPixelGuitarist(float centerX, float groundY, float ps, int frameIdx, float beatPulse) const {
    auto px = [&](float gx, float gy, float gw, float gh, Color col) {
        DrawRectangle(static_cast<int>(std::round(centerX + gx * ps)),
                      static_cast<int>(std::round(groundY + gy * ps)),
                      static_cast<int>(std::ceil(gw * ps)),
                      static_cast<int>(std::ceil(gh * ps)),
                      col);
    };

    const float bodyBounceY = (frameIdx == 1 || frameIdx == 3) ? 1.0f : 0.0f;
    const float headBobY = (frameIdx == 1) ? 1.0f : (frameIdx == 2 ? 0.5f : 0.0f);
    const float strumHandY = (frameIdx == 0) ? -17.0f : (frameIdx == 1 ? -13.0f : (frameIdx == 2 ? -14.0f : -16.0f));
    const float guitarTiltY = (frameIdx == 1) ? 0.5f : 0.0f;

    DrawEllipse(static_cast<int>(centerX), static_cast<int>(groundY - 1.0f * ps),
                11.0f * ps * (1.0f + beatPulse * 0.05f), 2.0f * ps, Color{0, 0, 0, 120});

    px(-5, -10, 3, 9, Color{30, 41, 59, 255});
    px(1, -10, 3, 9, Color{30, 41, 59, 255});
    px(-6, -2, 4, 2, Color{20, 20, 24, 255});
    px(1, -2, 4, 2, Color{20, 20, 24, 255});

    px(-6, -21 + bodyBounceY, 11, 11, Color{38, 52, 74, 255});
    px(-4, -20 + bodyBounceY, 7, 9, Color{24, 32, 46, 255});

    px(-4, -30 + headBobY, 7, 8, Color{236, 188, 152, 255});
    px(-5, -32 + headBobY, 9, 3, Color{42, 28, 22, 255});
    px(-5, -30 + headBobY, 2, 5, Color{42, 28, 22, 255});
    px(0, -27 + headBobY, 1, 1, Color{20, 20, 24, 255});
    px(2, -27 + headBobY, 1, 1, Color{20, 20, 24, 255});

    px(-4, -21 + bodyBounceY, 2, 5, Color{92, 40, 28, 255});

    float gy = bodyBounceY + guitarTiltY;
    px(-9, -18 + gy, 11, 6, Color{232, 226, 208, 255});
    px(-10, -16 + gy, 3, 4, Color{232, 226, 208, 255});
    px(-6, -19 + gy, 5, 1, Color{232, 226, 208, 255});
    px(-5, -17 + gy, 6, 4, Color{122, 42, 28, 255});
    px(-3, -17 + gy, 2, 3, Color{248, 244, 228, 255});
    px(-6, -17 + gy, 2, 3, Color{248, 244, 228, 255});
    px(-9, -16 + gy, 2, 3, Color{148, 163, 184, 255});
    px(2, -16 + gy, 12, 2, Color{108, 72, 46, 255});
    px(14, -17 + gy, 4, 3, Color{212, 174, 124, 255});

    float fretHandX = (frameIdx % 2 == 0) ? 7.0f : 9.0f;
    px(fretHandX, -15 + gy, 3, 2, Color{236, 188, 152, 255});

    px(-6, -19 + bodyBounceY, 2, 4, Color{38, 52, 74, 255});
    px(-5, strumHandY + bodyBounceY, 3, 2, Color{236, 188, 152, 255});
}

void LessonScreen::renderStaffTrack(Rectangle area, double currentClockMs, float judgeX, float pixelsPerMs, const Font& uiFont) const {
    DrawRectangleRounded(area, 0.02f, 4, Color{244, 246, 248, 255});
    DrawRectangleLinesEx(area, 1.5f, Color{100, 116, 139, 255});

    const float lineSpacing = std::clamp(area.height / 11.5f, 6.0f, 13.0f);
    const float bottomLineY = area.y + area.height * 0.68f;

    for (int i = 0; i < 5; ++i) {
        float y = bottomLineY - static_cast<float>(i) * lineSpacing;
        DrawLineEx({area.x + 10.0f, y}, {area.x + area.width - 10.0f, y}, 1.0f, Color{51, 65, 85, 210});
    }

    const float clefAreaRight = judgeX - 24.0f;
    DrawRectangle(static_cast<int>(area.x + 2), static_cast<int>(area.y + 2),
                  static_cast<int>(std::max(55.0f, clefAreaRight - area.x)),
                  static_cast<int>(area.height - 4), Color{244, 246, 248, 245});

    float gLineY = bottomLineY - lineSpacing;
    DrawCircleLines(static_cast<int>(area.x + 34), static_cast<int>(gLineY), lineSpacing * 0.78f, Color{15, 23, 42, 255});
    DrawLineEx({area.x + 34, bottomLineY + lineSpacing * 1.2f},
               {area.x + 34, bottomLineY - lineSpacing * 4.5f}, 1.8f, Color{15, 23, 42, 255});
    DrawCircleLines(static_cast<int>(area.x + 37), static_cast<int>(bottomLineY - lineSpacing * 3.9f),
                    lineSpacing * 0.42f, Color{15, 23, 42, 255});

    float sigSize = std::max(14.0f, lineSpacing * 1.7f);
    DrawTextEx(uiFont, "4", {area.x + 60.0f, bottomLineY - lineSpacing * 4.0f}, sigSize, 1.0f, Color{15, 23, 42, 255});
    DrawTextEx(uiFont, "4", {area.x + 60.0f, bottomLineY - lineSpacing * 2.0f}, sigSize, 1.0f, Color{15, 23, 42, 255});

    int scissorX = static_cast<int>(std::max(area.x + 82.0f, clefAreaRight));
    BeginScissorMode(scissorX, static_cast<int>(area.y),
                     static_cast<int>(area.x + area.width - scissorX), static_cast<int>(area.height));

    for (const auto& note : lesson_.notes) {
        float x = judgeX + static_cast<float>(note.timeMs - currentClockMs) * pixelsPerMs;
        if (x < area.x + 75.0f || x > area.x + area.width + 25.0f) continue;

        int step = 0;
        bool isSharp = false;
        midiToWrittenStaffStep(note.midiNote, step, isSharp);

        float noteY = bottomLineY - static_cast<float>(step - 2) * (lineSpacing * 0.5f);

        for (int s = 0; s >= step; s -= 2) {
            float ly = bottomLineY - static_cast<float>(s - 2) * (lineSpacing * 0.5f);
            DrawLineEx({x - 9.0f, ly}, {x + 9.0f, ly}, 1.0f, Color{51, 65, 85, 220});
        }
        for (int s = 12; s <= step; s += 2) {
            float ly = bottomLineY - static_cast<float>(s - 2) * (lineSpacing * 0.5f);
            DrawLineEx({x - 9.0f, ly}, {x + 9.0f, ly}, 1.0f, Color{51, 65, 85, 220});
        }

        if (isSharp) {
            DrawTextEx(uiFont, "#", {x - 14.0f, noteY - 7.0f}, 14.0f, 1.0f, Color{15, 23, 42, 255});
        }

        Color noteColor = Color{15, 23, 42, 255};
        if (note.judgeResult == JudgeResult::PERFECT || note.judgeResult == JudgeResult::GOOD) {
            noteColor = Color{22, 163, 74, 255};
        } else if (note.judgeResult == JudgeResult::NOISY) {
            noteColor = Color{217, 119, 6, 255};
        } else if (note.judgeResult == JudgeResult::MISS) {
            noteColor = Color{220, 38, 38, 255};
        } else if (std::abs(x - judgeX) < 12.0f) {
            noteColor = Color{217, 119, 6, 255};
        }

        float rx = std::max(4.0f, lineSpacing * 0.52f);
        float ry = std::max(3.0f, lineSpacing * 0.40f);
        DrawEllipse(static_cast<int>(x), static_cast<int>(noteY), rx, ry, noteColor);

        if (step < 6) {
            DrawLineEx({x + rx * 0.85f, noteY}, {x + rx * 0.85f, noteY - lineSpacing * 2.2f}, 1.4f, noteColor);
        } else {
            DrawLineEx({x - rx * 0.85f, noteY}, {x - rx * 0.85f, noteY + lineSpacing * 2.2f}, 1.4f, noteColor);
        }
    }

    EndScissorMode();
}

void LessonScreen::renderTabTrack(Rectangle area, double currentClockMs, float judgeX, float pixelsPerMs, const Font& uiFont) const {
    DrawRectangleRounded(area, 0.02f, 4, Color{16, 21, 29, 255});
    DrawRectangleLinesEx(area, 1.5f, Color{55, 65, 81, 255});

    const float padY = 18.0f;
    const float usableH = area.height - padY * 2.0f;
    const float stringSpacing = usableH / 5.0f;

    for (int s = 0; s < 6; ++s) {
        float y = area.y + padY + static_cast<float>(5 - s) * stringSpacing;
        float thickness = 1.0f + static_cast<float>(5 - s) * 0.25f;
        DrawLineEx({area.x + 10.0f, y}, {area.x + area.width - 10.0f, y}, thickness, Color{71, 85, 105, 220});
    }

    const float headerRight = judgeX - 24.0f;
    DrawRectangle(static_cast<int>(area.x + 2), static_cast<int>(area.y + 2),
                  static_cast<int>(std::max(55.0f, headerRight - area.x)),
                  static_cast<int>(area.height - 4), Color{16, 21, 29, 245});

    DrawTextEx(uiFont, "T", {area.x + 22.0f, area.y + padY + stringSpacing * 0.3f}, 18.0f, 1.0f, Color{148, 163, 184, 255});
    DrawTextEx(uiFont, "A", {area.x + 22.0f, area.y + padY + stringSpacing * 2.0f}, 18.0f, 1.0f, Color{148, 163, 184, 255});
    DrawTextEx(uiFont, "B", {area.x + 22.0f, area.y + padY + stringSpacing * 3.7f}, 18.0f, 1.0f, Color{148, 163, 184, 255});

    DrawTextEx(uiFont, "4", {area.x + 56.0f, area.y + padY + stringSpacing * 1.1f}, 20.0f, 1.0f, Color{56, 189, 248, 220});
    DrawTextEx(uiFont, "4", {area.x + 56.0f, area.y + padY + stringSpacing * 2.9f}, 20.0f, 1.0f, Color{56, 189, 248, 220});

    int scissorX = static_cast<int>(std::max(area.x + 82.0f, headerRight));
    BeginScissorMode(scissorX, static_cast<int>(area.y),
                     static_cast<int>(area.x + area.width - scissorX), static_cast<int>(area.height));

    const float pillRadius = std::clamp(stringSpacing * 0.44f, 9.0f, 13.0f);
    for (const auto& note : lesson_.notes) {
        float x = judgeX + static_cast<float>(note.timeMs - currentClockMs) * pixelsPerMs;
        if (x < area.x + 75.0f || x > area.x + area.width + 25.0f) continue;

        float y = area.y + padY + static_cast<float>(5 - note.stringIdx) * stringSpacing;

        Color pillBg = Color{22, 32, 46, 255};
        Color pillBorder = Color{56, 189, 248, 200};
        if (note.judgeResult == JudgeResult::PERFECT || note.judgeResult == JudgeResult::GOOD) {
            pillBg = Color{21, 128, 61, 255};
            pillBorder = Color{74, 222, 128, 255};
        } else if (note.judgeResult == JudgeResult::NOISY) {
            pillBg = Color{180, 83, 9, 255};
            pillBorder = Color{251, 191, 36, 255};
        } else if (note.judgeResult == JudgeResult::MISS) {
            pillBg = Color{153, 27, 27, 255};
            pillBorder = Color{248, 113, 113, 255};
        } else if (std::abs(x - judgeX) < 14.0f) {
            pillBg = Color{217, 119, 6, 255};
            pillBorder = Color{251, 191, 36, 255};
        }

        DrawCircle(static_cast<int>(x), static_cast<int>(y), pillRadius, pillBg);
        DrawCircleLines(static_cast<int>(x), static_cast<int>(y), pillRadius, pillBorder);

        char fretBuf[8];
        std::snprintf(fretBuf, sizeof(fretBuf), "%d", note.fret);
        Vector2 fSz = MeasureTextEx(uiFont, fretBuf, 16.0f, 1.0f);
        DrawTextEx(uiFont, fretBuf, {x - fSz.x * 0.5f, y - fSz.y * 0.5f}, 16.0f, 1.0f, WHITE);
    }

    EndScissorMode();
}

void LessonScreen::renderJudgmentAndCombo(float judgeX, float staffY, float tabY, float tabH, const Font& uiFont) const {
    const auto& fb = judgeEngine_.getLastFeedback();
    if (fb.timerSec > 0.0f && fb.result != JudgeResult::NONE) {
        const char* label = "";
        Color col = WHITE;
        switch (fb.result) {
            case JudgeResult::PERFECT: label = "PERFECT!"; col = Color{74, 222, 128, 255}; break;
            case JudgeResult::GOOD:    label = "GOOD!";    col = Color{56, 189, 248, 255}; break;
            case JudgeResult::NOISY:   label = "NOISY!";   col = Color{251, 191, 36, 255}; break;
            case JudgeResult::MISS:    label = "MISS";     col = Color{248, 113, 113, 255}; break;
            default: break;
        }

        // Hit ring effect on the TAB string
        const float padY = 18.0f;
        const float stringSpacing = (tabH - padY * 2.0f) / 5.0f;
        float hitY = tabY + padY + static_cast<float>(5 - fb.stringIdx) * stringSpacing;
        float ringR = 16.0f + (0.85f - fb.timerSec) * 28.0f;
        DrawCircleLines(static_cast<int>(judgeX), static_cast<int>(hitY), ringR, col);

        // Judgment text
        float textY = staffY - 56.0f;
        DrawTextEx(uiFont, label, {judgeX + 16.0f, textY}, 28.0f, 1.0f, col);

        // FAST / SLOW rhythm-game timing indicator
        if (fb.result != JudgeResult::MISS) {
            char timingBuf[48];
            Color timingCol = Color{74, 222, 128, 255};
            if (fb.signedErrorMs < -5.0f) {
                std::snprintf(timingBuf, sizeof(timingBuf), "FAST (%.0f ms)", fb.signedErrorMs);
                timingCol = Color{56, 189, 248, 255};
            } else if (fb.signedErrorMs > 5.0f) {
                std::snprintf(timingBuf, sizeof(timingBuf), "SLOW (+%.0f ms)", fb.signedErrorMs);
                timingCol = Color{251, 191, 36, 255};
            } else {
                std::snprintf(timingBuf, sizeof(timingBuf), "EXACT (%+.0f ms)", fb.signedErrorMs);
            }
            DrawTextEx(uiFont, timingBuf, {judgeX + 16.0f, textY + 30.0f}, 16.0f, 1.0f, timingCol);
        }
    }

    // Average timing bias hint if samples exist
    if (judgeEngine_.hasTimingSamples()) {
        float avgErr = judgeEngine_.getAverageTimingErrorMs();
        char avgBuf[64];
        const char* dir = (avgErr < -5.0f) ? "FAST" : (avgErr > 5.0f ? "SLOW" : "SYNCED");
        std::snprintf(avgBuf, sizeof(avgBuf), "Avg Timing: %+.0f ms (%s)", avgErr, dir);
        DrawTextEx(uiFont, avgBuf, {judgeX + 200.0f, staffY - 26.0f}, 15.0f, 1.0f, Color{186, 230, 253, 230});
    }
}

void LessonScreen::renderProgressBar(Rectangle area, double currentClockMs, const Font& uiFont) const {
    float progress = (lesson_.totalDurationMs > 0.0)
        ? std::clamp(static_cast<float>(currentClockMs / lesson_.totalDurationMs), 0.0f, 1.0f)
        : 0.0f;

    DrawTextEx(uiFont, "진척도", {area.x, area.y + 3.0f}, 17.0f, 1.0f, Color{203, 213, 225, 255});

    Rectangle barBg = {area.x + 68.0f, area.y + 2.0f, area.width - 134.0f, std::max(18.0f, area.height - 4.0f)};
    DrawRectangleRounded(barBg, 0.35f, 6, Color{15, 23, 34, 255});
    DrawRectangleRoundedLinesEx(barBg, 0.35f, 6, 1.0f, Color{56, 189, 248, 160});

    if (progress > 0.005f) {
        Rectangle fill = {barBg.x + 2.0f, barBg.y + 2.0f, (barBg.width - 4.0f) * progress, barBg.height - 4.0f};
        DrawRectangleRounded(fill, 0.35f, 6, Color{56, 189, 248, 230});
    }

    char pctBuf[16];
    std::snprintf(pctBuf, sizeof(pctBuf), "%.0f%%", progress * 100.0f);
    DrawTextEx(uiFont, pctBuf, {barBg.x + barBg.width + 12.0f, area.y + 3.0f}, 17.0f, 1.0f, Color{186, 230, 253, 255});
}

LessonAction LessonScreen::renderWaitOverlay(int w, int h, const Font& uiFont) const {
    DrawRectangle(0, 0, w, h, Color{8, 12, 18, 130});

    Rectangle card = {static_cast<float>(w) * 0.5f - 280.0f, static_cast<float>(h) * 0.5f - 95.0f, 560.0f, 190.0f};
    DrawRectangleRounded(card, 0.1f, 8, Color{15, 23, 34, 245});
    DrawRectangleRoundedLinesEx(card, 0.1f, 8, 2.0f, Color{56, 189, 248, 230});

    UiHelpers::drawCenteredText(uiFont, "기타 소리를 내거나 '학습 시작'을 누르면 시작됩니다",
                                card.x + card.width * 0.5f, card.y + 38.0f, 20.0f, Color{241, 245, 249, 255});

    if (UiHelpers::drawButton({card.x + 70.0f, card.y + 105.0f, 200.0f, 48.0f},
                              uiFont, "학습 시작", 20.0f,
                              Color{22, 163, 74, 240}, Color{34, 197, 94, 255}, Color{74, 222, 128, 220})) {
        return LessonAction::START_ACTIVE;
    }
    if (UiHelpers::drawButton({card.x + 290.0f, card.y + 105.0f, 200.0f, 48.0f},
                              uiFont, "메인으로", 20.0f,
                              Color{30, 41, 59, 240}, Color{51, 65, 85, 255}, Color{100, 116, 139, 255})) {
        return LessonAction::RETURN_TO_MENU;
    }
    return LessonAction::NONE;
}

LessonAction LessonScreen::renderPauseOverlay(int w, int h, const Font& uiFont) {
    DrawRectangle(0, 0, w, h, Color{8, 12, 18, 175});
    Rectangle card = {static_cast<float>(w) * 0.5f - 180.0f, static_cast<float>(h) * 0.5f - 125.0f, 360.0f, 250.0f};
    DrawRectangleRounded(card, 0.1f, 8, Color{15, 23, 34, 245});
    DrawRectangleRoundedLinesEx(card, 0.1f, 8, 2.0f, Color{56, 189, 248, 230});

    UiHelpers::drawCenteredText(uiFont, "일시정지", card.x + card.width * 0.5f, card.y + 22.0f, 26.0f, WHITE);

    if (UiHelpers::drawButton({card.x + 50.0f, card.y + 70.0f, 260.0f, 44.0f},
                              uiFont, "계속하기", 20.0f,
                              Color{22, 32, 46, 245}, Color{30, 58, 138, 245}, Color{56, 189, 248, 200})) {
        isPaused_ = false;
    }
    if (UiHelpers::drawButton({card.x + 50.0f, card.y + 126.0f, 260.0f, 44.0f},
                              uiFont, "다시하기", 20.0f,
                              Color{22, 32, 46, 245}, Color{30, 58, 138, 245}, Color{56, 189, 248, 200})) {
        return LessonAction::RESTART;
    }
    if (UiHelpers::drawButton({card.x + 50.0f, card.y + 182.0f, 260.0f, 44.0f},
                              uiFont, "메인으로", 20.0f,
                              Color{22, 32, 46, 245}, Color{30, 58, 138, 245}, Color{71, 85, 105, 255})) {
        return LessonAction::RETURN_TO_MENU;
    }
    return LessonAction::NONE;
}
