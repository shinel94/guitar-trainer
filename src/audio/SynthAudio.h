#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

class RtAudio;

class SynthAudio {
public:
    SynthAudio();
    ~SynthAudio();

    SynthAudio(const SynthAudio&) = delete;
    SynthAudio& operator=(const SynthAudio&) = delete;

    bool start();
    void stop();
    bool isRunning() const { return isRunning_.load(std::memory_order_relaxed); }

    void setEnabled(bool enabled) { enabled_.store(enabled, std::memory_order_relaxed); }
    bool isEnabled() const { return enabled_.load(std::memory_order_relaxed); }

    void setMonitorEnabled(bool enabled) { monitorEnabled_.store(enabled, std::memory_order_relaxed); }
    bool isMonitorEnabled() const { return monitorEnabled_.load(std::memory_order_relaxed); }

    void setVolume(float vol) { volume_.store(vol, std::memory_order_relaxed); }
    float getVolume() const { return volume_.load(std::memory_order_relaxed); }

    void setMonitorGain(float gain) { monitorGain_.store(gain, std::memory_order_relaxed); }
    float getMonitorGain() const { return monitorGain_.load(std::memory_order_relaxed); }

    void setMonitorInputSampleRate(unsigned int sr) {
        if (sr > 0) monitorInputRate_.store(sr, std::memory_order_relaxed);
    }

    // Lock-free trigger from Render Thread -> Audio Output Thread
    void triggerNote(float freqHz, float durationSec = 0.55f);

    // Lock-free guitar monitor push from Audio Input Thread -> Audio Output Thread
    void pushMonitorSample(float sample);

private:
    static int audioCallback(void* outputBuffer,
                             void* inputBuffer,
                             unsigned int nBufferFrames,
                             double streamTime,
                             unsigned int status,
                             void* userData);

    void renderAudio(float* output, unsigned int nBufferFrames);

    struct Voice {
        bool active = false;
        double phase = 0.0;
        double phaseInc = 0.0;
        float env = 0.0f;
        float decayRate = 0.9995f;
        uint32_t age = 0;
    };

    static constexpr size_t MAX_VOICES = 8;
    static constexpr size_t QUEUE_SIZE = 32;
    static constexpr size_t MONITOR_BUFFER_SIZE = 8192;

    struct NoteCmd {
        float freqHz = 0.0f;
        float durationSec = 0.5f;
    };

    std::unique_ptr<RtAudio> rtAudio_;
    std::atomic<bool> isRunning_{false};
    std::atomic<bool> enabled_{true};
    std::atomic<bool> monitorEnabled_{true};
    std::atomic<float> volume_{0.35f};
    std::atomic<float> monitorGain_{0.85f};
    std::atomic<unsigned int> monitorInputRate_{44100};
    unsigned int sampleRate_ = 48000;
    unsigned int outChannels_ = 2;

    // Lock-free SPSC command queue (Render Thread -> Audio Output Thread)
    std::array<NoteCmd, QUEUE_SIZE> cmdQueue_{};
    std::atomic<size_t> cmdWrite_{0};
    unsigned int cmdReadPlaceholder_ = 0; // unused
    std::atomic<size_t> cmdRead_{0};

    // Lock-free SPSC ring buffer for guitar input monitoring (Input Thread -> Output Thread)
    std::array<float, MONITOR_BUFFER_SIZE> monitorRing_{};
    std::atomic<size_t> monWrite_{0};
    std::atomic<size_t> monRead_{0};
    double monFrac_ = 0.0;
    float lastMonSample_ = 0.0f;
    float cabFilterState_ = 0.0f;

    // Audio Output Thread only
    std::array<Voice, MAX_VOICES> voices_{};
    uint32_t voiceCounter_ = 0;
};
