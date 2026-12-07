#pragma once

#include "audio/AudioEngine.h"
#include "core/AppState.h"
#include "game/Tuner.h"

#include <string>
#include <vector>

class SettingsScreen {
public:
    SettingsScreen(AudioEngine& audioEngine, AppSettings& settings);

    // Initialize device list and apply loaded settings to AudioEngine
    void initialize(bool autoStartIfDeviceFound = true);

    // Render both Raylib canvas (Tuner + Waveform + Meter) and ImGui controls
    // Returns true if the user requested to return/save (for future state machine use)
    bool updateAndRender(int screenWidth, int screenHeight, float deltaTime);

private:
    void refreshDeviceList(bool autoSelectNewlyConnected);
    void syncSettingsFromSelection();
    void renderTunerPanel(float x, float y, float width, float height,
                          const AudioAnalysisResult& analysis,
                          const TunerResult& tuner,
                          float deltaTime);
    void renderWaveformAndMeter(float x, float y, float width, float height,
                                double masterClockMs, float rms, float peak);
    void renderAudioImGuiPanel(float x, float y, float width, float height);

    AudioEngine& audioEngine_;
    AppSettings& settings_;

    std::vector<AudioApiInfo> apis_;
    int selectedApiIdx_ = 0;

    std::vector<AudioDeviceInfo> devices_;
    int selectedDeviceIdx_ = 0;
    std::string selectedDeviceName_;
    int selectedChannel_ = 0;
    int selectedSampleRateIdx_ = 1; // 48000 Hz
    int selectedBufferIdx_ = 1;     // 128 samples

    std::vector<float> waveform_;
    float smoothedCents_ = 0.0f;
    float onsetFlashTimer_ = 0.0f;
    float saveFeedbackTimer_ = 0.0f;
    uint64_t lastSeenOnsetCount_ = 0;

    // Tuner indicator throttling & averaging for readability (~8 Hz readout update)
    float tunerUpdateTimer_ = 0.0f;
    float tunerFreqSum_ = 0.0f;
    float tunerConfSum_ = 0.0f;
    int tunerSampleCount_ = 0;
    TunerResult displayedTuner_{};
    float tunerHoldTimer_ = 0.0f;
    bool returnRequested_ = false;
};
