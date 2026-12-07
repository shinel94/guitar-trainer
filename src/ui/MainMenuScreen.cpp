#include "MainMenuScreen.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>

MainMenuScreen::MainMenuScreen() = default;

MainMenuScreen::~MainMenuScreen() {
    shutdown();
}

void MainMenuScreen::initialize() {
    if (hasBgTexture_) return;

    const char* candidates[] = {
        "assets/images/menu_bg.png",
        "assets/images/menu_bg.jpg"
    };
    for (const char* path : candidates) {
        if (std::filesystem::exists(path)) {
            bgTexture_ = LoadTexture(path);
            if (bgTexture_.id != 0) {
                hasBgTexture_ = true;
                SetTextureFilter(bgTexture_, TEXTURE_FILTER_POINT);
                break;
            }
        }
    }
}

void MainMenuScreen::shutdown() {
    if (hasBgTexture_) {
        UnloadTexture(bgTexture_);
        bgTexture_ = Texture2D{};
        hasBgTexture_ = false;
    }
}

void MainMenuScreen::drawFallbackBackground(int w, int h) const {
    DrawRectangleGradientV(0, 0, w, h, Color{12, 20, 28, 255}, Color{20, 34, 44, 255});
    // Subtle studio floor
    int floorY = static_cast<int>(h * 0.72f);
    DrawRectangle(0, floorY, w, h - floorY, Color{28, 22, 18, 255});
    DrawLine(0, floorY, w, floorY, Color{56, 189, 248, 80});

    // Stylized horizontal Jazzmaster silhouette fallback
    float cx = w * 0.5f;
    float cy = h * 0.74f;
    DrawEllipse(static_cast<int>(cx - 70), static_cast<int>(cy), 150.0f, 62.0f, Color{154, 72, 34, 220});
    DrawEllipse(static_cast<int>(cx - 55), static_cast<int>(cy + 6), 85.0f, 36.0f, Color{92, 34, 24, 230});
    DrawRectangle(static_cast<int>(cx + 60), static_cast<int>(cy - 12), 250, 24, Color{180, 145, 105, 220});
    DrawRectangle(static_cast<int>(cx + 305), static_cast<int>(cy - 18), 65, 36, Color{165, 130, 92, 220});
}

bool MainMenuScreen::drawMenuButton(Rectangle rect, const char* title, const char* subtitle, const Font& uiFont) const {
    Vector2 mouse = GetMousePosition();
    bool hovered = CheckCollisionPointRec(mouse, rect);
    bool clicked = hovered && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);

    Color bg = hovered ? Color{22, 48, 68, 235} : Color{15, 25, 36, 215};
    Color border = hovered ? Color{56, 189, 248, 255} : Color{51, 85, 110, 220};

    if (hovered) {
        Rectangle glowRect = {rect.x - 3, rect.y - 3, rect.width + 6, rect.height + 6};
        DrawRectangleRounded(glowRect, 0.16f, 8, Color{56, 189, 248, 45});
    }

    DrawRectangleRounded(rect, 0.15f, 8, bg);
    DrawRectangleRoundedLinesEx(rect, 0.15f, 8, hovered ? 2.5f : 1.5f, border);

    float titleSize = 26.0f;
    Vector2 tSize = MeasureTextEx(uiFont, title, titleSize, 1.0f);
    DrawTextEx(uiFont, title,
               {rect.x + (rect.width - tSize.x) * 0.5f, rect.y + 12.0f},
               titleSize, 1.0f, hovered ? WHITE : Color{226, 232, 240, 255});

    float subSize = 15.0f;
    Vector2 sSize = MeasureTextEx(uiFont, subtitle, subSize, 1.0f);
    DrawTextEx(uiFont, subtitle,
               {rect.x + (rect.width - sSize.x) * 0.5f, rect.y + 42.0f},
               subSize, 1.0f, hovered ? Color{125, 211, 252, 255} : Color{148, 163, 184, 255});

    return clicked;
}

MainMenuAction MainMenuScreen::updateAndRender(int screenWidth,
                                               int screenHeight,
                                               const Font& uiFont,
                                               const std::vector<LessonEntry>& lessons,
                                               int& selectedLessonIdx) {
    if (hasBgTexture_) {
        float texRatio = static_cast<float>(bgTexture_.width) / static_cast<float>(bgTexture_.height);
        float winRatio = static_cast<float>(screenWidth) / static_cast<float>(screenHeight);
        Rectangle src = {0, 0, static_cast<float>(bgTexture_.width), static_cast<float>(bgTexture_.height)};
        if (winRatio > texRatio) {
            float newH = bgTexture_.width / winRatio;
            src.y = (bgTexture_.height - newH) * 0.5f;
            src.height = newH;
        } else {
            float newW = bgTexture_.height * winRatio;
            src.x = (bgTexture_.width - newW) * 0.5f;
            src.width = newW;
        }
        DrawTexturePro(bgTexture_, src, {0, 0, static_cast<float>(screenWidth), static_cast<float>(screenHeight)}, {0, 0}, 0.0f, WHITE);
    } else {
        drawFallbackBackground(screenWidth, screenHeight);
    }

    // Subtle dark overlay for legibility
    DrawRectangle(0, 0, screenWidth, screenHeight, Color{8, 13, 20, 125});

    // Title
    const char* titleText = "기타 트레이너 POC";
    float titleFontSize = 52.0f;
    Vector2 titleSz = MeasureTextEx(uiFont, titleText, titleFontSize, 1.5f);
    float titleX = (static_cast<float>(screenWidth) - titleSz.x) * 0.5f;
    float titleY = static_cast<float>(screenHeight) * 0.14f;
    DrawTextEx(uiFont, titleText, {titleX + 3.0f, titleY + 3.0f}, titleFontSize, 1.5f, Color{0, 0, 0, 180});
    DrawTextEx(uiFont, titleText, {titleX, titleY}, titleFontSize, 1.5f, Color{240, 249, 255, 255});

    const char* subTitleText = "GUITAR TRAINER POC";
    Vector2 subSz = MeasureTextEx(uiFont, subTitleText, 18.0f, 2.0f);
    DrawTextEx(uiFont, subTitleText,
               {(static_cast<float>(screenWidth) - subSz.x) * 0.5f, titleY + titleSz.y + 6.0f},
               18.0f, 2.0f, Color{56, 189, 248, 220});

    // Lesson selector pill
    const float btnW = 340.0f;
    const float btnH = 70.0f;
    const float centerX = (static_cast<float>(screenWidth) - btnW) * 0.5f;
    float startY = static_cast<float>(screenHeight) * 0.36f;

    Rectangle lessonBar = {centerX, startY - 48.0f, btnW, 36.0f};
    DrawRectangleRounded(lessonBar, 0.3f, 6, Color{15, 23, 34, 210});
    DrawRectangleRoundedLinesEx(lessonBar, 0.3f, 6, 1.0f, Color{51, 65, 85, 220});

    char lessonLabel[128];
    if (!lessons.empty()) {
        selectedLessonIdx = std::clamp(selectedLessonIdx, 0, static_cast<int>(lessons.size()) - 1);
        std::snprintf(lessonLabel, sizeof(lessonLabel), "<  %d/%zu: %s  >",
                      selectedLessonIdx + 1, lessons.size(), lessons[selectedLessonIdx].title.c_str());
    } else {
        std::snprintf(lessonLabel, sizeof(lessonLabel), "레슨 파일 없음");
    }
    Vector2 lSz = MeasureTextEx(uiFont, lessonLabel, 16.0f, 1.0f);
    DrawTextEx(uiFont, lessonLabel,
               {lessonBar.x + (lessonBar.width - lSz.x) * 0.5f, lessonBar.y + 9.0f},
               16.0f, 1.0f, Color{186, 230, 253, 255});

    if (!lessons.empty() && CheckCollisionPointRec(GetMousePosition(), lessonBar) && IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        selectedLessonIdx = (selectedLessonIdx + 1) % static_cast<int>(lessons.size());
    }

    // 3 Main Buttons
    if (drawMenuButton({centerX, startY, btnW, btnH}, "학습하기", "(Start Learning)", uiFont)) {
        return MainMenuAction::START_LESSON;
    }
    if (drawMenuButton({centerX, startY + btnH + 18.0f, btnW, btnH}, "설정하기", "(Settings & Tuner)", uiFont)) {
        return MainMenuAction::OPEN_SETTINGS;
    }
    if (drawMenuButton({centerX, startY + (btnH + 18.0f) * 2.0f, btnW, btnH}, "종료하기", "(Exit)", uiFont)) {
        return MainMenuAction::EXIT_APP;
    }

    return MainMenuAction::NONE;
}
