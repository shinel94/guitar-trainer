#include "audio/AudioEngine.h"
#include "audio/SynthAudio.h"
#include "core/AppState.h"
#include "core/ConfigManager.h"
#include "game/TabLesson.h"
#include "ui/LessonScreen.h"
#include "ui/MainMenuScreen.h"
#include "ui/SettingsScreen.h"

#include "raylib.h"
#include "rlImGui.h"

#include <filesystem>
#include <string>
#include <vector>

namespace {

Font loadUiFont() {
    std::string fontPath;
    if (std::filesystem::exists("assets/fonts")) {
        for (const auto& entry : std::filesystem::directory_iterator("assets/fonts")) {
            auto ext = entry.path().extension().string();
            if (ext == ".ttf" || ext == ".otf") {
                fontPath = entry.path().string();
                break;
            }
        }
    }

    if (fontPath.empty() && std::filesystem::exists("/System/Library/Fonts/Supplemental/AppleGothic.ttf")) {
        fontPath = "/System/Library/Fonts/Supplemental/AppleGothic.ttf";
    }

    if (fontPath.empty()) {
        return GetFontDefault();
    }

    // Build codepoint list: ASCII printable + all Korean characters used across UI screens
    const char* koreanUiChars =
        "기타트레이너학습하기설정종료레슨크로매틱연습스케일"
        "판정선진척도소리를내거나시작누르면됩니다메인으로"
        "일시정지계속다시악보완주에서실시간및결과통계가연동자동보정"
        "평균타이밍오차빠름느림정확파일없음";

    int koreanCount = 0;
    int* koreanCps = LoadCodepoints(koreanUiChars, &koreanCount);

    std::vector<int> codepoints;
    codepoints.reserve(95 + static_cast<size_t>(koreanCount));
    for (int cp = 0x0020; cp <= 0x007E; ++cp) {
        codepoints.push_back(cp);
    }
    if (koreanCps) {
        for (int i = 0; i < koreanCount; ++i) {
            codepoints.push_back(koreanCps[i]);
        }
        UnloadCodepoints(koreanCps);
    }

    Font loaded = LoadFontEx(fontPath.c_str(), 48, codepoints.data(), static_cast<int>(codepoints.size()));
    if (loaded.texture.id == 0) {
        return GetFontDefault();
    }
    SetTextureFilter(loaded.texture, TEXTURE_FILTER_BILINEAR);
    return loaded;
}

} // namespace

int main() {
    const int screenWidth = 1280;
    const int screenHeight = 720;

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(screenWidth, screenHeight, "Guitar Trainer POC");
    SetExitKey(KEY_NULL); // Handle ESC manually per screen
    SetTargetFPS(60);

    rlImGuiSetup(true);

    Font uiFont = loadUiFont();
    bool customFontLoaded = (uiFont.texture.id != GetFontDefault().texture.id);

    AppSettings settings;
    ConfigManager::load(settings);

    AudioEngine audioEngine;
    SynthAudio synthAudio;
    synthAudio.start();
    audioEngine.setMonitorSink(&synthAudio);

    MainMenuScreen mainMenuScreen;
    mainMenuScreen.initialize();

    SettingsScreen settingsScreen(audioEngine, settings);
    settingsScreen.initialize(true);

    LessonScreen lessonScreen(audioEngine, synthAudio, settings);
    lessonScreen.initialize();

    AppState appState = AppState::MAIN_MENU;
    std::vector<LessonEntry> lessons = TabLesson::scanLessons("assets/lessons");
    int selectedLessonIdx = 0;
    bool shouldExit = false;

    while (!WindowShouldClose() && !shouldExit) {
        int w = GetScreenWidth();
        int h = GetScreenHeight();
        float dt = GetFrameTime();

        BeginDrawing();
        ClearBackground(Color{18, 22, 28, 255});

        switch (appState) {
            case AppState::MAIN_MENU: {
                MainMenuAction action = mainMenuScreen.updateAndRender(w, h, uiFont, lessons, selectedLessonIdx);
                if (action == MainMenuAction::START_LESSON && !lessons.empty()) {
                    lessonScreen.loadLessonEntry(lessons[selectedLessonIdx]);
                    appState = AppState::LESSON_WAIT;
                } else if (action == MainMenuAction::OPEN_SETTINGS) {
                    appState = AppState::SETTINGS_TUNING;
                } else if (action == MainMenuAction::EXIT_APP) {
                    shouldExit = true;
                }
                break;
            }

            case AppState::SETTINGS_TUNING: {
                rlImGuiBegin();
                bool backToMenu = settingsScreen.updateAndRender(w, h, dt);
                rlImGuiEnd();
                if (backToMenu) {
                    appState = AppState::MAIN_MENU;
                }
                break;
            }

            case AppState::LESSON_WAIT:
            case AppState::LESSON_ACTIVE:
            case AppState::LESSON_RESULT: {
                LessonAction action = lessonScreen.updateAndRender(w, h, appState, uiFont, dt);
                if (action == LessonAction::START_ACTIVE) {
                    lessonScreen.startPlayback();
                    appState = AppState::LESSON_ACTIVE;
                } else if (action == LessonAction::RESTART) {
                    lessonScreen.resetToWait();
                    lessonScreen.startPlayback();
                    appState = AppState::LESSON_ACTIVE;
                } else if (action == LessonAction::FINISHED) {
                    appState = AppState::LESSON_RESULT;
                } else if (action == LessonAction::RETURN_TO_MENU) {
                    appState = AppState::MAIN_MENU;
                }
                break;
            }
        }

        DrawFPS(w - 90, 8);
        EndDrawing();
    }

    ConfigManager::save(settings);
    lessonScreen.shutdown();
    mainMenuScreen.shutdown();
    if (customFontLoaded) {
        UnloadFont(uiFont);
    }
    audioEngine.setMonitorSink(nullptr);
    audioEngine.stopStream();
    synthAudio.stop();
    rlImGuiShutdown();
    CloseWindow();

    return 0;
}
