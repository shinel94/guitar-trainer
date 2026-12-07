#pragma once

#include "raylib.h"

namespace UiHelpers {

inline void drawCenteredText(const Font& font, const char* text, float centerX, float y, float fontSize, Color color) {
    Vector2 sz = MeasureTextEx(font, text, fontSize, 1.0f);
    DrawTextEx(font, text, {centerX - sz.x * 0.5f, y}, fontSize, 1.0f, color);
}

inline bool drawButton(Rectangle rect,
                       const Font& font,
                       const char* label,
                       float fontSize,
                       Color bg,
                       Color hoverBg,
                       Color border,
                       float roundness = 0.2f) {
    bool hovered = CheckCollisionPointRec(GetMousePosition(), rect);
    DrawRectangleRounded(rect, roundness, 6, hovered ? hoverBg : bg);
    DrawRectangleRoundedLinesEx(rect, roundness, 6, 1.5f, border);

    Vector2 sz = MeasureTextEx(font, label, fontSize, 1.0f);
    DrawTextEx(font,
               label,
               {rect.x + (rect.width - sz.x) * 0.5f, rect.y + (rect.height - sz.y) * 0.5f},
               fontSize,
               1.0f,
               WHITE);

    return hovered && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
}

} // namespace UiHelpers
