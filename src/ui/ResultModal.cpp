#include "ResultModal.h"
#include "UiHelpers.h"
#include "core/ConfigManager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

ResultModalAction ResultModal::render(int screenWidth,
                                    int screenHeight,
                                    int totalNotes,
                                    const JudgeEngine& judgeEngine,
                                    AppSettings& settings,
                                    const Font& uiFont) {
    DrawRectangle(0, 0, screenWidth, screenHeight, Color{8, 12, 18, 180});

    Rectangle card = {
        static_cast<float>(screenWidth) * 0.5f - 245.0f,
        static_cast<float>(screenHeight) * 0.5f - 165.0f,
        490.0f,
        330.0f
    };
    DrawRectangleRounded(card, 0.1f, 8, Color{15, 23, 34, 245});
    DrawRectangleRoundedLinesEx(card, 0.1f, 8, 2.0f, Color{34, 197, 94, 230});

    const float centerX = card.x + card.width * 0.5f;
    UiHelpers::drawCenteredText(uiFont, "악보 완주!", centerX, card.y + 22.0f, 30.0f, Color{74, 222, 128, 255});

    int hitNotes = judgeEngine.getPerfectCount() + judgeEngine.getGoodCount();
    float accuracy = (totalNotes > 0)
        ? (100.0f * static_cast<float>(hitNotes) / static_cast<float>(totalNotes))
        : 0.0f;

    char summaryBuf[128];
    std::snprintf(summaryBuf, sizeof(summaryBuf), "Score: %d   |   Accuracy: %.1f%%   |   Max Combo: %d",
                  judgeEngine.getTotalScore(), accuracy, judgeEngine.getMaxCombo());
    UiHelpers::drawCenteredText(uiFont, summaryBuf, centerX, card.y + 68.0f, 17.0f, WHITE);

    char countsBuf[128];
    std::snprintf(countsBuf, sizeof(countsBuf), "PERFECT: %d    GOOD: %d    NOISY: %d    MISS: %d",
                  judgeEngine.getPerfectCount(), judgeEngine.getGoodCount(),
                  judgeEngine.getNoisyCount(), judgeEngine.getMissCount());
    UiHelpers::drawCenteredText(uiFont, countsBuf, centerX, card.y + 104.0f, 16.0f, Color{203, 213, 225, 255});

    float avgErr = judgeEngine.getAverageTimingErrorMs();
    const char* errDir = (avgErr < -5.0f) ? "FAST (빠름)" : (avgErr > 5.0f ? "SLOW (느림)" : "EXACT (정확)");
    char errBuf[96];
    if (judgeEngine.hasTimingSamples()) {
        std::snprintf(errBuf, sizeof(errBuf), "평균 타이밍 오차: %+.1f ms  [%s]", avgErr, errDir);
    } else {
        std::snprintf(errBuf, sizeof(errBuf), "평균 타이밍 오차: -- ms");
    }
    UiHelpers::drawCenteredText(uiFont, errBuf, centerX, card.y + 142.0f, 17.0f, Color{186, 230, 253, 255});

    if (judgeEngine.hasTimingSamples() && std::abs(avgErr) > 3.0f) {
        char btnTxt[64];
        std::snprintf(btnTxt, sizeof(btnTxt), "Sync Offset 자동 보정 (%+.0f ms)", avgErr);
        if (UiHelpers::drawButton({card.x + 95.0f, card.y + 184.0f, 300.0f, 38.0f},
                                  uiFont, btnTxt, 16.0f,
                                  Color{7, 89, 133, 240}, Color{3, 105, 161, 255}, Color{56, 189, 248, 220})) {
            settings.syncOffsetMs = std::clamp(std::round(settings.syncOffsetMs + avgErr), -200.0f, 200.0f);
            ConfigManager::save(settings);
        }
    }

    if (UiHelpers::drawButton({card.x + 55.0f, card.y + 248.0f, 180.0f, 48.0f},
                              uiFont, "다시 학습", 20.0f,
                              Color{22, 163, 74, 240}, Color{34, 197, 94, 255}, Color{74, 222, 128, 220})) {
        return ResultModalAction::RETRY;
    }
    if (UiHelpers::drawButton({card.x + 255.0f, card.y + 248.0f, 180.0f, 48.0f},
                              uiFont, "메인으로", 20.0f,
                              Color{30, 41, 59, 240}, Color{51, 65, 85, 255}, Color{100, 116, 139, 255})) {
        return ResultModalAction::RETURN_TO_MENU;
    }
    return ResultModalAction::NONE;
}
