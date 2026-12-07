#include "SettingsScreen.h"
#include "core/ConfigManager.h"

#include "raylib.h"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_set>

namespace {
constexpr unsigned int kSampleRates[] = {44100, 48000};
constexpr unsigned int kBufferSizes[] = {64, 128, 256, 512};
constexpr float kPi = 3.14159265358979323846f;
} // namespace

SettingsScreen::SettingsScreen(AudioEngine& audioEngine, AppSettings& settings)
    : audioEngine_(audioEngine)
    , settings_(settings) {
    waveform_.reserve(AudioEngine::WAVEFORM_BUFFER_SIZE);
}

void SettingsScreen::initialize(bool autoStartIfDeviceFound) {
    apis_ = audioEngine_.getAvailableApis();

    // Apply saved API if valid
    if (settings_.audioApiId != 0) {
        for (int i = 0; i < static_cast<int>(apis_.size()); ++i) {
            if (apis_[i].apiId == settings_.audioApiId) {
                selectedApiIdx_ = i;
                audioEngine_.setApi(apis_[i].apiId);
                break;
            }
        }
    } else {
        for (int i = 0; i < static_cast<int>(apis_.size()); ++i) {
            if (apis_[i].apiId == audioEngine_.getCurrentApi()) {
                selectedApiIdx_ = i;
                break;
            }
        }
    }

    // Map saved sampleRate and bufferSize to combo indices
    selectedSampleRateIdx_ = (settings_.sampleRate == 44100) ? 0 : 1;
    selectedBufferIdx_ = 1;
    for (int i = 0; i < 4; ++i) {
        if (kBufferSizes[i] == settings_.bufferSize) {
            selectedBufferIdx_ = i;
            break;
        }
    }

    selectedDeviceName_ = settings_.inputDeviceName;
    selectedChannel_ = static_cast<int>(settings_.inputChannel);
    audioEngine_.setInputGain(settings_.inputGain);

    devices_ = audioEngine_.getInputDevices();
    bool foundSavedDevice = false;

    if (!devices_.empty()) {
        if (!selectedDeviceName_.empty()) {
            auto it = std::find_if(devices_.begin(), devices_.end(), [&](const AudioDeviceInfo& d) {
                return d.name == selectedDeviceName_;
            });
            if (it != devices_.end()) {
                selectedDeviceIdx_ = static_cast<int>(std::distance(devices_.begin(), it));
                int maxCh = static_cast<int>(devices_[selectedDeviceIdx_].inputChannels);
                selectedChannel_ = std::clamp(selectedChannel_, 0, std::max(0, maxCh - 1));
                foundSavedDevice = true;
            }
        }

        if (!foundSavedDevice) {
            selectedDeviceIdx_ = 0;
            selectedDeviceName_ = devices_[0].name;
            selectedChannel_ = 0;
            if (devices_[0].defaultSampleRate == 44100 || devices_[0].defaultSampleRate == 48000) {
                selectedSampleRateIdx_ = (devices_[0].defaultSampleRate == 44100) ? 0 : 1;
            }
        }

        if (autoStartIfDeviceFound && foundSavedDevice) {
            audioEngine_.startStream(
                devices_[selectedDeviceIdx_].id,
                static_cast<unsigned int>(selectedChannel_),
                kSampleRates[selectedSampleRateIdx_],
                kBufferSizes[selectedBufferIdx_]
            );
        }
    }
}

void SettingsScreen::refreshDeviceList(bool autoSelectNewlyConnected) {
    std::unordered_set<std::string> previousNames;
    for (const auto& dev : devices_) {
        previousNames.insert(dev.name);
    }

    std::vector<AudioDeviceInfo> updatedDevices = audioEngine_.getInputDevices();
    devices_ = std::move(updatedDevices);

    if (devices_.empty()) {
        selectedDeviceIdx_ = 0;
        selectedDeviceName_.clear();
        selectedChannel_ = 0;
        return;
    }

    // 1. 새로(마지막으로) 연결된 장치가 감지되면 해당 장치로 자동 선택
    if (autoSelectNewlyConnected && !previousNames.empty()) {
        for (int i = 0; i < static_cast<int>(devices_.size()); ++i) {
            if (previousNames.find(devices_[i].name) == previousNames.end()) {
                selectedDeviceIdx_ = i;
                selectedDeviceName_ = devices_[i].name;
                selectedChannel_ = 0;
                return;
            }
        }
    }

    // 2. 새 장치가 없다면 기존에 선택되어 있던 장치 이름을 찾아 인덱스 복원
    auto it = std::find_if(devices_.begin(), devices_.end(), [&](const AudioDeviceInfo& d) {
        return d.name == selectedDeviceName_;
    });

    if (it != devices_.end()) {
        selectedDeviceIdx_ = static_cast<int>(std::distance(devices_.begin(), it));
        int maxCh = static_cast<int>(devices_[selectedDeviceIdx_].inputChannels);
        if (selectedChannel_ >= maxCh) {
            selectedChannel_ = std::max(0, maxCh - 1);
        }
    } else {
        // 기존 장치가 연결 해제된 경우 목록의 마지막(가장 최근 등록) 또는 첫 번째 장치 선택
        selectedDeviceIdx_ = static_cast<int>(devices_.size()) - 1;
        selectedDeviceName_ = devices_[selectedDeviceIdx_].name;
        selectedChannel_ = 0;
    }
}

void SettingsScreen::syncSettingsFromSelection() {
    settings_.audioApiId = apis_.empty() ? 0 : apis_[selectedApiIdx_].apiId;
    settings_.inputDeviceName = selectedDeviceName_;
    settings_.inputChannel = static_cast<unsigned int>(std::max(0, selectedChannel_));
    settings_.sampleRate = kSampleRates[selectedSampleRateIdx_];
    settings_.bufferSize = kBufferSizes[selectedBufferIdx_];
}

bool SettingsScreen::updateAndRender(int screenWidth, int screenHeight, float deltaTime) {
    returnRequested_ = false;
    if (saveFeedbackTimer_ > 0.0f) {
        saveFeedbackTimer_ = std::max(0.0f, saveFeedbackTimer_ - deltaTime);
    }

    audioEngine_.copyRecentWaveform(waveform_);
    audioEngine_.updateAnalysis(waveform_);
    float rms = audioEngine_.getCurrentRms();
    float peak = audioEngine_.getCurrentPeak();
    double masterClockMs = audioEngine_.getMasterClockMs();
    AudioAnalysisResult analysis = audioEngine_.getAnalysisResult();

    if (analysis.onsetCount != lastSeenOnsetCount_) {
        lastSeenOnsetCount_ = analysis.onsetCount;
        onsetFlashTimer_ = 0.18f;
    } else if (onsetFlashTimer_ > 0.0f) {
        onsetFlashTimer_ = std::max(0.0f, onsetFlashTimer_ - deltaTime);
    }

    TunerResult instantTuner = Tuner::analyze(analysis.detectedFreq, analysis.confidence);
    if (instantTuner.isValid) {
        tunerFreqSum_ += analysis.detectedFreq;
        tunerConfSum_ += analysis.confidence;
        ++tunerSampleCount_;
        tunerHoldTimer_ = 0.25f;
    } else if (tunerHoldTimer_ > 0.0f) {
        tunerHoldTimer_ = std::max(0.0f, tunerHoldTimer_ - deltaTime);
    }

    tunerUpdateTimer_ += deltaTime;
    constexpr float kTunerUpdateIntervalSec = 0.12f; // ~8.3 Hz indicator refresh
    if (tunerUpdateTimer_ >= kTunerUpdateIntervalSec) {
        tunerUpdateTimer_ = 0.0f;
        if (tunerSampleCount_ > 0) {
            float avgFreq = tunerFreqSum_ / static_cast<float>(tunerSampleCount_);
            float avgConf = tunerConfSum_ / static_cast<float>(tunerSampleCount_);
            displayedTuner_ = Tuner::analyze(avgFreq, avgConf);
            tunerFreqSum_ = 0.0f;
            tunerConfSum_ = 0.0f;
            tunerSampleCount_ = 0;
        } else if (tunerHoldTimer_ <= 0.0f) {
            displayedTuner_ = TunerResult{};
        }
    }

    const float padding = 20.0f;
    const float leftWidth = std::clamp(static_cast<float>(screenWidth) * 0.40f, 380.0f, 520.0f);
    const float rightX = padding + leftWidth + padding;
    const float rightWidth = static_cast<float>(screenWidth) - rightX - padding;

    // Left Panel: EADGBE Tuner
    renderTunerPanel(padding, padding, leftWidth, static_cast<float>(screenHeight) - padding * 2.0f,
                     analysis, displayedTuner_, deltaTime);

    // Right Top: ImGui Audio & Sync Settings
    const float rightTopHeight = std::max(360.0f, static_cast<float>(screenHeight) * 0.56f);
    renderAudioImGuiPanel(rightX, padding, rightWidth, rightTopHeight);

    // Right Bottom: Live Waveform & RMS/Peak Meter
    const float rightBottomY = padding + rightTopHeight + 14.0f;
    const float rightBottomHeight = static_cast<float>(screenHeight) - rightBottomY - padding;
    renderWaveformAndMeter(rightX, rightBottomY, rightWidth, rightBottomHeight,
                           masterClockMs, rms, peak);

    return returnRequested_ || IsKeyPressed(KEY_ESCAPE);
}

void SettingsScreen::renderTunerPanel(float x, float y, float width, float height,
                                      const AudioAnalysisResult& analysis,
                                      const TunerResult& tuner,
                                      float deltaTime) {
    Rectangle panelRect = {x, y, width, height};
    DrawRectangleRec(panelRect, Color{14, 18, 25, 255});
    DrawRectangleLinesEx(panelRect, 1.5f, Color{55, 65, 81, 255});

    DrawText("EADGBE GUITAR TUNER", static_cast<int>(x + 20), static_cast<int>(y + 18), 20, Color{226, 232, 240, 255});

    // Gauge center & needle
    float gaugeCenterX = x + width * 0.5f;
    float gaugeCenterY = y + 185.0f;
    float gaugeRadius = std::min(width * 0.36f, 135.0f);

    // Smooth needle movement (glides smoothly toward the ~8 Hz averaged target)
    float targetCents = tuner.isValid ? std::clamp(tuner.cents, -50.0f, 50.0f) : 0.0f;
    float lerpRate = std::clamp(deltaTime * 7.0f, 0.0f, 1.0f);
    smoothedCents_ += (targetCents - smoothedCents_) * lerpRate;

    // Draw arc background (-50 to +50 cents mapped to -60 deg to +60 deg from top)
    DrawCircleSectorLines({gaugeCenterX, gaugeCenterY}, gaugeRadius, 210.0f, 330.0f, 32, Color{71, 85, 105, 255});
    // Green +-5 cents zone (270 +/- 6 deg -> 264 to 276)
    DrawCircleSectorLines({gaugeCenterX, gaugeCenterY}, gaugeRadius, 264.0f, 276.0f, 8, Color{34, 197, 94, 255});

    // Tick marks (-50, -25, 0, +25, +50)
    const int ticks[] = {-50, -25, 0, 25, 50};
    for (int t : ticks) {
        float angleDeg = -90.0f + (static_cast<float>(t) / 50.0f) * 60.0f;
        float rad = angleDeg * (kPi / 180.0f);
        float innerR = (t == 0) ? gaugeRadius - 18.0f : gaugeRadius - 10.0f;
        float outerR = gaugeRadius + 4.0f;
        Vector2 p1 = {gaugeCenterX + std::cos(rad) * innerR, gaugeCenterY + std::sin(rad) * innerR};
        Vector2 p2 = {gaugeCenterX + std::cos(rad) * outerR, gaugeCenterY + std::sin(rad) * outerR};
        Color tickColor = (t == 0) ? Color{34, 197, 94, 255} : Color{148, 163, 184, 255};
        DrawLineEx(p1, p2, (t == 0) ? 2.5f : 1.5f, tickColor);

        char tickLabel[16];
        std::snprintf(tickLabel, sizeof(tickLabel), "%+d", t);
        if (t == 0) std::snprintf(tickLabel, sizeof(tickLabel), "0");
        Vector2 lp = {gaugeCenterX + std::cos(rad) * (outerR + 16.0f) - 10.0f,
                      gaugeCenterY + std::sin(rad) * (outerR + 16.0f) - 7.0f};
        DrawText(tickLabel, static_cast<int>(lp.x), static_cast<int>(lp.y), 14, tickColor);
    }

    // Needle
    float needleAngleDeg = -90.0f + (smoothedCents_ / 50.0f) * 60.0f;
    float needleRad = needleAngleDeg * (kPi / 180.0f);
    Color needleColor = Color{100, 116, 139, 255};
    if (tuner.isValid) {
        needleColor = tuner.inTune ? Color{34, 197, 94, 255} : Color{251, 191, 36, 255};
    }
    Vector2 needleTip = {gaugeCenterX + std::cos(needleRad) * (gaugeRadius - 12.0f),
                         gaugeCenterY + std::sin(needleRad) * (gaugeRadius - 12.0f)};
    DrawLineEx({gaugeCenterX, gaugeCenterY}, needleTip, 3.5f, needleColor);
    DrawCircle(static_cast<int>(gaugeCenterX), static_cast<int>(gaugeCenterY), 7.0f, needleColor);

    // Note & Frequency readout
    Color noteColor = tuner.isValid
        ? (tuner.inTune ? Color{34, 197, 94, 255} : Color{248, 250, 252, 255})
        : Color{100, 116, 139, 255};

    const char* noteText = tuner.isValid ? tuner.stringName : "--";
    int noteFontSize = 44;
    int noteTextW = MeasureText(noteText, noteFontSize);
    DrawText(noteText, static_cast<int>(gaugeCenterX - noteTextW * 0.5f), static_cast<int>(y + 205), noteFontSize, noteColor);

    char freqBuf[64];
    if (tuner.isValid) {
        std::snprintf(freqBuf, sizeof(freqBuf), "%.2f Hz  (%+.1f cents)", tuner.detectedFreq, tuner.cents);
    } else {
        std::snprintf(freqBuf, sizeof(freqBuf), "-- Hz  (-- cents)");
    }
    int freqW = MeasureText(freqBuf, 18);
    DrawText(freqBuf, static_cast<int>(gaugeCenterX - freqW * 0.5f), static_cast<int>(y + 258), 18, noteColor);

    // 6-String visualization lines (6th E2 -> 1st E4)
    const auto& strings = Tuner::getStandardStrings();
    float listStartY = y + 305.0f;
    float rowHeight = std::min(46.0f, (height - 370.0f) / 6.0f);

    for (int i = 0; i < Tuner::STRING_COUNT; ++i) {
        float rowY = listStartY + static_cast<float>(i) * rowHeight;
        bool isActive = (tuner.isValid && tuner.stringIndex == i);

        Color rowBg = isActive
            ? (tuner.inTune ? Color{20, 83, 45, 190} : Color{30, 58, 138, 170})
            : Color{20, 26, 36, 220};
        Color borderColor = isActive
            ? (tuner.inTune ? Color{34, 197, 94, 255} : Color{56, 189, 248, 255})
            : Color{40, 48, 60, 255};

        Rectangle rowRect = {x + 20.0f, rowY, width - 40.0f, rowHeight - 6.0f};
        DrawRectangleRec(rowRect, rowBg);
        DrawRectangleLinesEx(rowRect, isActive ? 2.0f : 1.0f, borderColor);

        // String line visualization (thicker for 6th string, thinner for 1st)
        float thickness = 4.0f - static_cast<float>(i) * 0.5f;
        float lineY = rowRect.y + rowRect.height * 0.5f;
        DrawLineEx({rowRect.x + 85.0f, lineY}, {rowRect.x + rowRect.width - 95.0f, lineY},
                   thickness, isActive ? borderColor : Color{100, 116, 139, 255});

        char leftLabel[32];
        std::snprintf(leftLabel, sizeof(leftLabel), "%d: %s", strings[i].stringNumber, strings[i].name);
        DrawText(leftLabel, static_cast<int>(rowRect.x + 12), static_cast<int>(rowRect.y + 8), 18,
                 isActive ? WHITE : Color{203, 213, 225, 255});

        char rightLabel[32];
        std::snprintf(rightLabel, sizeof(rightLabel), "%.2f Hz", strings[i].frequencyHz);
        DrawText(rightLabel, static_cast<int>(rowRect.x + rowRect.width - 84), static_cast<int>(rowRect.y + 10), 15,
                 isActive ? WHITE : Color{148, 163, 184, 255});
    }

    // DSP Status footer inside Tuner panel
    float footerY = y + height - 48.0f;
    Color onsetColor = (onsetFlashTimer_ > 0.0f) ? Color{250, 204, 21, 255} : Color{71, 85, 105, 255};
    DrawCircle(static_cast<int>(x + 30), static_cast<int>(footerY + 12), 7.0f, onsetColor);

    char dspBuf[128];
    std::snprintf(dspBuf, sizeof(dspBuf), "ONSET   Conf: %.2f   Purity: %.0f%%",
                  analysis.confidence, analysis.purity * 100.0f);
    DrawText(dspBuf, static_cast<int>(x + 46), static_cast<int>(footerY + 3), 16, Color{148, 163, 184, 255});
}

void SettingsScreen::renderAudioImGuiPanel(float x, float y, float width, float height) {
    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    ImGui::Begin("Audio, Sync & Judgment Settings", nullptr,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);

    // API 선택 (ASIO / WASAPI / CoreAudio)
    if (!apis_.empty()) {
        if (ImGui::BeginCombo("Audio Driver API", apis_[selectedApiIdx_].name.c_str())) {
            for (int i = 0; i < static_cast<int>(apis_.size()); ++i) {
                bool isSelected = (selectedApiIdx_ == i);
                if (ImGui::Selectable(apis_[i].name.c_str(), isSelected)) {
                    selectedApiIdx_ = i;
                    audioEngine_.setApi(apis_[i].apiId);
                    devices_.clear();
                    refreshDeviceList(false);
                    syncSettingsFromSelection();
                }
            }
            ImGui::EndCombo();
        }
    }

    // 장치 선택 드롭다운 (클릭 시 현재 연결된 장치 목록 즉시 재조회)
    const char* currentPreview = devices_.empty() ? "No Input Device" : devices_[selectedDeviceIdx_].name.c_str();
    ImGui::SetNextItemWidth(std::max(180.0f, width - 270.0f));
    bool isComboOpen = ImGui::BeginCombo("##InputDeviceCombo", currentPreview);
    if (ImGui::IsItemClicked()) {
        refreshDeviceList(true);
        syncSettingsFromSelection();
    }
    if (isComboOpen) {
        for (int i = 0; i < static_cast<int>(devices_.size()); ++i) {
            bool isSelected = (selectedDeviceIdx_ == i);
            if (ImGui::Selectable(devices_[i].name.c_str(), isSelected)) {
                selectedDeviceIdx_ = i;
                selectedDeviceName_ = devices_[i].name;
                selectedChannel_ = 0;
                if (devices_[i].defaultSampleRate == 44100 || devices_[i].defaultSampleRate == 48000) {
                    selectedSampleRateIdx_ = (devices_[i].defaultSampleRate == 44100) ? 0 : 1;
                }
                syncSettingsFromSelection();
            }
            if (isSelected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine();
    if (ImGui::Button("Refresh")) {
        refreshDeviceList(true);
        syncSettingsFromSelection();
    }
    ImGui::SameLine();
    ImGui::Text("Input Device");

    // 입력 채널 선택
    if (!devices_.empty()) {
        int maxChannels = static_cast<int>(devices_[selectedDeviceIdx_].inputChannels);
        if (ImGui::SliderInt("Input Channel", &selectedChannel_, 0, std::max(0, maxChannels - 1), "Channel %d (0-based)")) {
            syncSettingsFromSelection();
        }
    } else {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "No input devices found.");
    }

    ImGui::Separator();

    // 샘플레이트 & 버퍼 크기
    const char* srLabels[] = {"44100 Hz", "48000 Hz"};
    if (ImGui::Combo("Sample Rate", &selectedSampleRateIdx_, srLabels, 2)) {
        syncSettingsFromSelection();
    }

    const char* bufLabels[] = {"64 samples", "128 samples", "256 samples", "512 samples"};
    if (ImGui::Combo("Buffer Size", &selectedBufferIdx_, bufLabels, 4)) {
        syncSettingsFromSelection();
    }

    float bufferLatencyMs = (static_cast<float>(kBufferSizes[selectedBufferIdx_]) /
                             static_cast<float>(kSampleRates[selectedSampleRateIdx_])) * 1000.0f;
    ImGui::Text("Theoretical Buffer Latency: %.2f ms", bufferLatencyMs);

    // 소프트웨어 입력 게인
    if (ImGui::SliderFloat("Input Gain", &settings_.inputGain, 0.1f, 5.0f, "%.2fx")) {
        audioEngine_.setInputGain(settings_.inputGain);
    }

    ImGui::Separator();

    // 오디오 싱크 오프셋 & 판정 허용 범위
    ImGui::SliderFloat("Audio Sync Offset", &settings_.syncOffsetMs, -200.0f, 200.0f, "%.1f ms");
    ImGui::SliderFloat("Judgment Window", &settings_.judgmentWindowMs, 30.0f, 100.0f, "%.1f ms");

    ImGui::Spacing();

    // 스트림 시작/정지 + 설정 저장 + 돌아가기 버튼
    float thirdW = (ImGui::GetContentRegionAvail().x - 16.0f) / 3.0f;
    if (!audioEngine_.isRunning()) {
        if (ImGui::Button("Start Audio", ImVec2(thirdW, 36)) && !devices_.empty()) {
            syncSettingsFromSelection();
            audioEngine_.startStream(
                devices_[selectedDeviceIdx_].id,
                static_cast<unsigned int>(selectedChannel_),
                kSampleRates[selectedSampleRateIdx_],
                kBufferSizes[selectedBufferIdx_]
            );
        }
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
        if (ImGui::Button("Stop Audio", ImVec2(thirdW, 36))) {
            audioEngine_.stopStream();
        }
        ImGui::PopStyleColor();
    }

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.52f, 0.35f, 1.0f));
    if (ImGui::Button("Save Settings", ImVec2(thirdW, 36))) {
        syncSettingsFromSelection();
        if (ConfigManager::save(settings_)) {
            saveFeedbackTimer_ = 2.0f;
        }
    }
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.38f, 0.58f, 1.0f));
    if (ImGui::Button("Save & Back", ImVec2(thirdW, 36))) {
        syncSettingsFromSelection();
        ConfigManager::save(settings_);
        returnRequested_ = true;
    }
    ImGui::PopStyleColor();

    if (audioEngine_.isRunning()) {
        ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.4f, 1.0f),
                           "Active: %u Hz / %u frames",
                           audioEngine_.getSampleRate(),
                           audioEngine_.getActualBufferFrames());
    }
    if (saveFeedbackTimer_ > 0.0f) {
        if (audioEngine_.isRunning()) ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f), "  [Saved to config.json]");
    }

    ImGui::End();
}

void SettingsScreen::renderWaveformAndMeter(float x, float y, float width, float height,
                                            double masterClockMs, float rms, float peak) {
    const float meterHeight = 32.0f;
    const float scopeHeight = std::max(80.0f, height - meterHeight - 10.0f);

    Rectangle scopeRect = {x, y, width, scopeHeight};
    DrawRectangleRec(scopeRect, Color{12, 15, 20, 255});
    DrawRectangleLinesEx(scopeRect, 1.5f, Color{55, 65, 81, 255});

    float centerY = scopeRect.y + scopeRect.height * 0.5f;
    DrawLine(static_cast<int>(scopeRect.x), static_cast<int>(centerY),
             static_cast<int>(scopeRect.x + scopeRect.width), static_cast<int>(centerY),
             Color{40, 48, 60, 255});

    if (audioEngine_.isRunning() && waveform_.size() > 1) {
        float stepX = scopeRect.width / static_cast<float>(waveform_.size() - 1);
        float amplitudeScale = scopeRect.height * 0.45f;

        for (size_t i = 0; i < waveform_.size() - 1; ++i) {
            float x1 = scopeRect.x + static_cast<float>(i) * stepX;
            float y1 = centerY - (waveform_[i] * amplitudeScale);
            float x2 = scopeRect.x + static_cast<float>(i + 1) * stepX;
            float y2 = centerY - (waveform_[i + 1] * amplitudeScale);
            DrawLineEx({x1, y1}, {x2, y2}, 2.0f, Color{56, 189, 248, 255});
        }
    } else {
        DrawText("Audio Stream Stopped. Select interface and click 'Start Audio'.",
                 static_cast<int>(scopeRect.x + 18), static_cast<int>(centerY - 9),
                 17, Color{148, 163, 184, 255});
    }

    // RMS & Peak Meter
    Rectangle meterBg = {x, y + scopeHeight + 10.0f, width, meterHeight};
    DrawRectangleRec(meterBg, Color{12, 15, 20, 255});
    DrawRectangleLinesEx(meterBg, 1.5f, Color{55, 65, 81, 255});

    float rmsDb = (rms > 1e-5f) ? 20.0f * std::log10(rms) : -60.0f;
    float normalizedLevel = std::clamp((rmsDb + 60.0f) / 60.0f, 0.0f, 1.0f);

    Color meterColor = (peak >= 0.98f) ? RED : (normalizedLevel > 0.75f ? ORANGE : Color{34, 197, 94, 255});
    DrawRectangle(static_cast<int>(meterBg.x + 2),
                  static_cast<int>(meterBg.y + 2),
                  static_cast<int>((meterBg.width - 4) * normalizedLevel),
                  static_cast<int>(meterBg.height - 4),
                  meterColor);

    char levelText[128];
    std::snprintf(levelText, sizeof(levelText), "RMS: %.1f dB | Peak: %.2f | Clock: %.1f ms",
                  rmsDb, peak, masterClockMs);
    DrawText(levelText, static_cast<int>(meterBg.x + 12), static_cast<int>(meterBg.y + 7), 18, WHITE);
}
