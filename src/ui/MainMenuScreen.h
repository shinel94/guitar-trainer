#pragma once

#include "game/TabLesson.h"
#include "raylib.h"

#include <vector>

enum class MainMenuAction {
    NONE,
    START_LESSON,
    OPEN_SETTINGS,
    EXIT_APP
};

class MainMenuScreen {
public:
    MainMenuScreen();
    ~MainMenuScreen();

    void initialize();
    void shutdown();

    MainMenuAction updateAndRender(int screenWidth,
                                   int screenHeight,
                                   const Font& uiFont,
                                   const std::vector<LessonEntry>& lessons,
                                   int& selectedLessonIdx);

private:
    void drawFallbackBackground(int w, int h) const;
    bool drawMenuButton(Rectangle rect, const char* title, const char* subtitle, const Font& uiFont) const;

    Texture2D bgTexture_{};
    bool hasBgTexture_ = false;
};
