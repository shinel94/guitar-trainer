#pragma once

#include "core/AppState.h"
#include "game/JudgeEngine.h"
#include "raylib.h"

enum class ResultModalAction {
    NONE,
    RETRY,
    RETURN_TO_MENU
};

class ResultModal {
public:
    static ResultModalAction render(int screenWidth,
                                    int screenHeight,
                                    int totalNotes,
                                    const JudgeEngine& judgeEngine,
                                    AppSettings& settings,
                                    const Font& uiFont);
};
