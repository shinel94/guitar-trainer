#pragma once

#include "AudioAnalyzer.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class RtAudio; // Raylib과 Win32 헤더 충돌 방지를 위한 전방 선언
class SynthAudio;

struct AudioDeviceInfo {
    unsigned int id = 0;
    std::string name;
    unsigned int inputChannels = 0;
    unsigned int outputChannels = 0;
    unsigned int defaultSampleRate = 48000;
    bool isDefaultInput = false;
};

struct AudioApiInfo {
    int apiId = 0;
    std::string name;
};

class AudioEngine {
public:
    static constexpr size_t WAVEFORM_BUFFER_SIZE = 2048;

    AudioEngine();
    ~AudioEngine();

    // 가용 오디오 API (ASIO, WASAPI, CoreAudio 등) 목록 조회
    std::vector<AudioApiInfo> getAvailableApis() const;
    bool setApi(int apiId);
    int getCurrentApi() const { return currentApiId_; }

    // 현재 선택된 API 기준 입력 장치 목록 조회
    std::vector<AudioDeviceInfo> getInputDevices() const;

    // 오디오 스트림 시작 및 중지
    bool startStream(unsigned int deviceId,
                     unsigned int inputChannel,
                     unsigned int sampleRate = 48000,
                     unsigned int bufferFrames = 128);
    void stopStream();
    bool isRunning() const { return isRunning_.load(); }

    // 실시간 상태 조회 (렌더링 스레드에서 Lock-free 호출)
    void setMonitorSink(SynthAudio* sink);
    void setInputGain(float gain) { inputGain_.store(gain); }
    float getInputGain() const { return inputGain_.load(); }

    float getCurrentRms() const { return currentRms_.load(); }
    float getCurrentPeak() const { return currentPeak_.load(); }
    double getMasterClockMs() const { return masterClockMs_.load(); }
    AudioAnalysisResult getAnalysisResult() const { return analyzer_.getLatestResult(); }
    unsigned int getActualBufferFrames() const { return actualBufferFrames_; }
    unsigned int getSampleRate() const { return sampleRate_; }

    // 오실로스코프 시각화용 최신 파형 데이터 복사 및 DSP 분석 갱신 (렌더링 스레드 호출)
    void copyRecentWaveform(std::vector<float>& outBuffer) const;
    void updateAnalysis(const std::vector<float>& waveform);

private:
    static int audioCallback(void* outputBuffer,
                             void* inputBuffer,
                             unsigned int nBufferFrames,
                             double streamTime,
                             unsigned int status,
                             void* userData);

    void processInput(const float* input, unsigned int nBufferFrames);

    std::unique_ptr<RtAudio> rtAudio_;
    int currentApiId_ = 0;
    std::atomic<bool> isRunning_{false};

    unsigned int selectedChannel_ = 0;
    unsigned int totalDeviceChannels_ = 1;
    unsigned int sampleRate_ = 48000;
    unsigned int actualBufferFrames_ = 128;

    std::atomic<float> inputGain_{1.0f};
    std::atomic<float> currentRms_{0.0f};
    std::atomic<float> currentPeak_{0.0f};
    std::atomic<uint64_t> totalProcessedSamples_{0};
    std::atomic<double> masterClockMs_{0.0};

    // 단일 생산자(Audio Thread) - 단일 소비자(Render Thread) 링 버퍼
    std::vector<float> ringBuffer_;
    std::atomic<size_t> writeIndex_{0};

    AudioAnalyzer analyzer_;
    std::atomic<SynthAudio*> monitorSink_{nullptr};
};

