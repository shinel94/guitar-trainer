#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

struct kiss_fftr_state;
typedef struct kiss_fftr_state* kiss_fftr_cfg;

struct AudioAnalysisResult {
    float detectedFreq = 0.0f;  // Hz (0.0f if no pitch detected)
    float confidence = 0.0f;    // 0.0 ~ 1.0 (YIN periodicity confidence)
    float purity = 0.0f;        // 0.0 ~ 1.0 (harmonic energy ratio)
    bool isOnset = false;       // true when a new pick attack is detected
    float rms = 0.0f;           // current frame RMS
    uint64_t onsetCount = 0;    // monotonic counter incremented on each onset
};

class AudioAnalyzer {
public:
    static constexpr size_t WINDOW_SIZE = 2048;
    static constexpr size_t HOP_SIZE = 256;
    static constexpr float MIN_GUITAR_FREQ = 70.0f;
    static constexpr float MAX_GUITAR_FREQ = 1200.0f;

    AudioAnalyzer();
    ~AudioAnalyzer();

    AudioAnalyzer(const AudioAnalyzer&) = delete;
    AudioAnalyzer& operator=(const AudioAnalyzer&) = delete;

    // Called from Real-time Audio Thread ONLY (O(1), no allocations, no locks, no I/O)
    void updateOnset(double currentClockMs, float frameRms);
    void reset();

    // Called from Main / Render Thread (analyzes a 2048-sample snapshot)
    void analyzeSnapshot(const float* samples, size_t count, unsigned int sampleRate);

    // Lock-free result getter
    AudioAnalysisResult getLatestResult() const;

private:
    float detectPitchMpm(unsigned int sampleRate, float& outConfidence);
    void computeSpectrumAndPurity(unsigned int sampleRate, float& ioFreq, float& outPurity);
    float bandEnergy(float centerFreq, float binWidthHz, int radiusBins) const;

    // Pre-allocated DSP buffers (Render Thread only)
    std::array<float, WINDOW_SIZE> analysisBuffer_{};
    std::array<float, WINDOW_SIZE> hannWindow_{};
    std::array<float, WINDOW_SIZE> nsdfBuffer_{};
    std::array<size_t, WINDOW_SIZE / 2> keyMaxima_{};

    kiss_fftr_cfg fftCfg_ = nullptr;
    std::array<float, WINDOW_SIZE> fftIn_{};
    // kiss_fft_cpx is { float r, i; }, size WINDOW_SIZE / 2 + 1
    std::vector<float> fftOutRaw_;
    std::array<float, WINDOW_SIZE / 2 + 1> powerSpectrum_{};

    // Onset detection state (Audio Thread only)
    float prevRms_ = 0.0f;
    double lastOnsetClockMs_ = -1000.0;
    double onsetHoldUntilMs_ = -1000.0;

    // Pitch smoothing state (Main / Render Thread only)
    float smoothedFreq_ = 0.0f;

    // Lock-free shared results (Audio Thread -> Render Thread)
    std::atomic<float> detectedFreq_{0.0f};
    std::atomic<float> confidence_{0.0f};
    std::atomic<float> purity_{0.0f};
    std::atomic<bool> isOnset_{false};
    std::atomic<float> rms_{0.0f};
    std::atomic<uint64_t> onsetCount_{0};
};
