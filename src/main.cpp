#include "audio/AudioEngine.h"

#include "raylib.h"
#include "imgui.h"
#include "rlImGui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_set>
#include <vector>

int main() {
    const int screenWidth = 1280;
    const int screenHeight = 720;

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(screenWidth, screenHeight, "Guitar Trainer POC - Milestone 1 (Audio Passthrough)");
    SetTargetFPS(60);

    rlImGuiSetup(true);

    AudioEngine audioEngine;
    auto apis = audioEngine.getAvailableApis();
    int selectedApiIdx = 0;
    for (int i = 0; i < static_cast<int>(apis.size()); ++i) {
        if (apis[i].apiId == audioEngine.getCurrentApi()) {
            selectedApiIdx = i;
            break;
        }
    }

    std::vector<AudioDeviceInfo> devices = audioEngine.getInputDevices();
    int selectedDeviceIdx = 0;
    std::string selectedDeviceName = devices.empty() ? "" : devices[0].name;
    int selectedChannel = 0;
    int selectedSampleRateIdx = 1; // 48000Hz
    int selectedBufferIdx = 1;     // 128 samples
    float inputGain = 1.0f;

    // 장치 목록을 재조회하고, 새로 연결된 장치가 있으면 우선 선택하거나 기존 장치 이름을 유지하는 함수
    auto refreshDeviceList = [&](bool autoSelectNewlyConnected) {
        std::unordered_set<std::string> previousNames;
        for (const auto& dev : devices) {
            previousNames.insert(dev.name);
        }

        std::vector<AudioDeviceInfo> updatedDevices = audioEngine.getInputDevices();
        devices = std::move(updatedDevices);

        if (devices.empty()) {
            selectedDeviceIdx = 0;
            selectedDeviceName.clear();
            selectedChannel = 0;
            return;
        }

        // 1. 새로(마지막으로) 연결된 장치가 감지되면 해당 장치로 자동 선택
        if (autoSelectNewlyConnected && !previousNames.empty()) {
            for (int i = 0; i < static_cast<int>(devices.size()); ++i) {
                if (previousNames.find(devices[i].name) == previousNames.end()) {
                    selectedDeviceIdx = i;
                    selectedDeviceName = devices[i].name;
                    selectedChannel = 0;
                    return;
                }
            }
        }

        // 2. 새 장치가 없다면 기존에 선택되어 있던 장치 이름을 찾아 인덱스 복원
        auto it = std::find_if(devices.begin(), devices.end(), [&](const AudioDeviceInfo& d) {
            return d.name == selectedDeviceName;
        });

        if (it != devices.end()) {
            selectedDeviceIdx = static_cast<int>(std::distance(devices.begin(), it));
            int maxCh = static_cast<int>(devices[selectedDeviceIdx].inputChannels);
            if (selectedChannel >= maxCh) {
                selectedChannel = std::max(0, maxCh - 1);
            }
        } else {
            // 기존 장치가 연결 해제된 경우 목록의 마지막(가장 최근 등록) 또는 첫 번째 장치 선택
            selectedDeviceIdx = static_cast<int>(devices.size()) - 1;
            selectedDeviceName = devices[selectedDeviceIdx].name;
            selectedChannel = 0;
        }
    };

    const unsigned int sampleRates[] = {44100, 48000};
    const unsigned int bufferSizes[] = {64, 128, 256, 512};

    std::vector<float> waveform;
    waveform.reserve(AudioEngine::WAVEFORM_BUFFER_SIZE);

    while (!WindowShouldClose()) {
        // 1. 오디오 데이터 조회
        audioEngine.copyRecentWaveform(waveform);
        float rms = audioEngine.getCurrentRms();
        float peak = audioEngine.getCurrentPeak();
        double masterClockMs = audioEngine.getMasterClockMs();

        // 2. Raylib 캔버스 렌더링
        BeginDrawing();
        ClearBackground(Color{18, 22, 28, 255});

        int w = GetScreenWidth();
        int h = GetScreenHeight();

        // 오실로스코프 영역 (우측 패널)
        Rectangle scopeRect = {440.0f, 40.0f, static_cast<float>(w - 480), static_cast<float>(h - 140)};
        DrawRectangleRec(scopeRect, Color{12, 15, 20, 255});
        DrawRectangleLinesEx(scopeRect, 1.5f, Color{55, 65, 81, 255});

        // 중앙 기준선 (0.0 진폭)
        float centerY = scopeRect.y + scopeRect.height * 0.5f;
        DrawLine(static_cast<int>(scopeRect.x), static_cast<int>(centerY),
                 static_cast<int>(scopeRect.x + scopeRect.width), static_cast<int>(centerY),
                 Color{40, 48, 60, 255});

        // 실시간 파형 그리기
        if (audioEngine.isRunning() && waveform.size() > 1) {
            float stepX = scopeRect.width / static_cast<float>(waveform.size() - 1);
            float amplitudeScale = scopeRect.height * 0.45f;

            for (size_t i = 0; i < waveform.size() - 1; ++i) {
                float x1 = scopeRect.x + i * stepX;
                float y1 = centerY - (waveform[i] * amplitudeScale);
                float x2 = scopeRect.x + (i + 1) * stepX;
                float y2 = centerY - (waveform[i + 1] * amplitudeScale);
                DrawLineEx({x1, y1}, {x2, y2}, 2.0f, Color{56, 189, 248, 255});
            }
        } else {
            DrawText("Audio Stream Stopped. Select interface and click 'Start Audio'.",
                     static_cast<int>(scopeRect.x + 24), static_cast<int>(centerY - 10),
                     18, Color{148, 163, 184, 255});
        }

        // 하단 입력 레벨 미터 (RMS & Peak)
        Rectangle meterBg = {440.0f, static_cast<float>(h - 80), static_cast<float>(w - 480), 32.0f};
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

        // 3. Dear ImGui 설정 패널 (좌측)
        rlImGuiBegin();

        ImGui::SetNextWindowPos(ImVec2(20, 40), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(400, static_cast<float>(h - 80)), ImGuiCond_Once);
        ImGui::Begin("Audio Interface Setup (Milestone 1)", nullptr, ImGuiWindowFlags_NoCollapse);

        // API 선택 (ASIO / WASAPI / CoreAudio)
        if (!apis.empty()) {
            if (ImGui::BeginCombo("Audio Driver API", apis[selectedApiIdx].name.c_str())) {
                for (int i = 0; i < static_cast<int>(apis.size()); ++i) {
                    bool isSelected = (selectedApiIdx == i);
                    if (ImGui::Selectable(apis[i].name.c_str(), isSelected)) {
                        selectedApiIdx = i;
                        audioEngine.setApi(apis[i].apiId);
                        devices.clear();
                        refreshDeviceList(false);
                    }
                }
                ImGui::EndCombo();
            }
        }

        // 장치 선택 드롭다운 (클릭 시 현재 연결된 장치 목록 즉시 재조회)
        const char* currentPreview = devices.empty() ? "No Input Device" : devices[selectedDeviceIdx].name.c_str();
        ImGui::SetNextItemWidth(210.0f);
        bool isComboOpen = ImGui::BeginCombo("##InputDeviceCombo", currentPreview);
        if (ImGui::IsItemClicked()) {
            refreshDeviceList(true);
        }
        if (isComboOpen) {
            for (int i = 0; i < static_cast<int>(devices.size()); ++i) {
                bool isSelected = (selectedDeviceIdx == i);
                if (ImGui::Selectable(devices[i].name.c_str(), isSelected)) {
                    selectedDeviceIdx = i;
                    selectedDeviceName = devices[i].name;
                    selectedChannel = 0;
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
        }
        ImGui::SameLine();
        ImGui::Text("Input Device");

        // 입력 채널 선택
        if (!devices.empty()) {
            int maxChannels = static_cast<int>(devices[selectedDeviceIdx].inputChannels);
            ImGui::SliderInt("Input Channel", &selectedChannel, 0, std::max(0, maxChannels - 1), "Channel %d (0-based)");
        } else {
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "No input devices found.");
        }

        ImGui::Separator();

        // 샘플레이트 & 버퍼 크기
        const char* srLabels[] = {"44100 Hz", "48000 Hz"};
        ImGui::Combo("Sample Rate", &selectedSampleRateIdx, srLabels, 2);

        const char* bufLabels[] = {"64 samples", "128 samples", "256 samples", "512 samples"};
        ImGui::Combo("Buffer Size", &selectedBufferIdx, bufLabels, 4);

        float bufferLatencyMs = (static_cast<float>(bufferSizes[selectedBufferIdx]) /
                                 static_cast<float>(sampleRates[selectedSampleRateIdx])) * 1000.0f;
        ImGui::Text("Theoretical Buffer Latency: %.2f ms", bufferLatencyMs);

        ImGui::Separator();

        // 소프트웨어 입력 게인
        if (ImGui::SliderFloat("Input Gain", &inputGain, 0.1f, 5.0f, "%.2fx")) {
            audioEngine.setInputGain(inputGain);
        }

        ImGui::Spacing();

        // 스트림 시작/정지 버튼
        if (!audioEngine.isRunning()) {
            if (ImGui::Button("Start Audio", ImVec2(-1, 40)) && !devices.empty()) {
                audioEngine.startStream(
                    devices[selectedDeviceIdx].id,
                    static_cast<unsigned int>(selectedChannel),
                    sampleRates[selectedSampleRateIdx],
                    bufferSizes[selectedBufferIdx]
                );
            }
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
            if (ImGui::Button("Stop Audio", ImVec2(-1, 40))) {
                audioEngine.stopStream();
            }
            ImGui::PopStyleColor();

            ImGui::TextColored(ImVec4(0.3f, 0.9f, 0.4f, 1.0f),
                               "Active: %u Hz / %u frames",
                               audioEngine.getSampleRate(),
                               audioEngine.getActualBufferFrames());
        }

        ImGui::End();
        rlImGuiEnd();

        DrawFPS(w - 90, 12);
        EndDrawing();
    }

    audioEngine.stopStream();
    rlImGuiShutdown();
    CloseWindow();

    return 0;
}

