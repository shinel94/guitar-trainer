#include "AudioEngine.h"
#include "RtAudio.h"

#include <algorithm>
#include <cmath>
#include <iostream>

AudioEngine::AudioEngine()
    : ringBuffer_(WAVEFORM_BUFFER_SIZE, 0.0f) {
    auto apis = getAvailableApis();
    if (!apis.empty()) {
        // Windows의 경우 ASIO가 컴파일되어 있으면 우선 선택
        int preferredApi = apis.front().apiId;
        for (const auto& api : apis) {
            if (api.name.find("ASIO") != std::string::npos) {
                preferredApi = api.apiId;
                break;
            }
        }
        setApi(preferredApi);
    }
}

AudioEngine::~AudioEngine() {
    stopStream();
}

std::vector<AudioApiInfo> AudioEngine::getAvailableApis() const {
    std::vector<RtAudio::Api> compiledApis;
    RtAudio::getCompiledApi(compiledApis);

    std::vector<AudioApiInfo> result;
    for (auto api : compiledApis) {
        if (api == RtAudio::RTAUDIO_DUMMY) continue;
        result.push_back({
            static_cast<int>(api),
            RtAudio::getApiDisplayName(api)
        });
    }
    return result;
}

bool AudioEngine::setApi(int apiId) {
    stopStream();
    try {
        rtAudio_ = std::make_unique<RtAudio>(static_cast<RtAudio::Api>(apiId));
        currentApiId_ = apiId;
        return true;
    } catch (...) {
        std::cerr << "[AudioEngine] Failed to initialize RtAudio API: " << apiId << "\n";
        return false;
    }
}

std::vector<AudioDeviceInfo> AudioEngine::getInputDevices() const {
    std::vector<AudioDeviceInfo> devices;
    if (!rtAudio_) return devices;

    // RtAudio 6.0+ 방식: getDeviceIds()로 유효 ID 목록 조회
    std::vector<unsigned int> ids = rtAudio_->getDeviceIds();
    for (unsigned int id : ids) {
        RtAudio::DeviceInfo info = rtAudio_->getDeviceInfo(id);
        if (info.inputChannels > 0) {
            devices.push_back({
                id,
                info.name,
                info.inputChannels,
                info.outputChannels,
                info.preferredSampleRate,
                info.isDefaultInput
            });
        }
    }
    return devices;
}

bool AudioEngine::startStream(unsigned int deviceId,
                              unsigned int inputChannel,
                              unsigned int sampleRate,
                              unsigned int bufferFrames) {
    if (!rtAudio_) return false;
    stopStream();

    RtAudio::DeviceInfo info = rtAudio_->getDeviceInfo(deviceId);
    if (info.inputChannels == 0 || inputChannel >= info.inputChannels) {
        std::cerr << "[AudioEngine] Invalid device or input channel.\n";
        return false;
    }

    selectedChannel_ = inputChannel;
    totalDeviceChannels_ = info.inputChannels;
    sampleRate_ = sampleRate;
    actualBufferFrames_ = bufferFrames;

    RtAudio::StreamParameters inParams;
    inParams.deviceId = deviceId;
    inParams.nChannels = totalDeviceChannels_; // 전체 채널을 열고 콜백에서 원하는 채널만 추출
    inParams.firstChannel = 0;

    RtAudio::StreamOptions options;
    options.flags = RTAUDIO_MINIMIZE_LATENCY;

    totalProcessedSamples_.store(0);
    masterClockMs_.store(0.0);

    RtAudioErrorType err = rtAudio_->openStream(
        nullptr,
        &inParams,
        RTAUDIO_FLOAT32,
        sampleRate_,
        &actualBufferFrames_,
        &AudioEngine::audioCallback,
        this,
        &options
    );

    if (err != RTAUDIO_NO_ERROR) {
        std::cerr << "[AudioEngine] openStream error: " << rtAudio_->getErrorText() << "\n";
        return false;
    }

    err = rtAudio_->startStream();
    if (err != RTAUDIO_NO_ERROR) {
        std::cerr << "[AudioEngine] startStream error: " << rtAudio_->getErrorText() << "\n";
        rtAudio_->closeStream();
        return false;
    }

    isRunning_.store(true);
    return true;
}

void AudioEngine::stopStream() {
    if (!rtAudio_) return;

    if (rtAudio_->isStreamRunning()) {
        rtAudio_->stopStream();
    }
    if (rtAudio_->isStreamOpen()) {
        rtAudio_->closeStream();
    }
    isRunning_.store(false);
    currentRms_.store(0.0f);
    currentPeak_.store(0.0f);
}

int AudioEngine::audioCallback(void* /*outputBuffer*/,
                               void* inputBuffer,
                               unsigned int nBufferFrames,
                               double /*streamTime*/,
                               unsigned int status,
                               void* userData) {
    if (status & RTAUDIO_INPUT_OVERFLOW) {
        // 버퍼 오버플로우 발생 시 로그 처리 가능 (실시간 스레드이므로 표준 출력은 자제)
    }

    auto* engine = static_cast<AudioEngine*>(userData);
    if (engine && inputBuffer) {
        engine->processInput(static_cast<const float*>(inputBuffer), nBufferFrames);
    }
    return 0;
}

void AudioEngine::processInput(const float* input, unsigned int nBufferFrames) {
    const float gain = inputGain_.load(std::memory_order_relaxed);
    double sumSquares = 0.0;
    float peak = 0.0f;

    size_t wIdx = writeIndex_.load(std::memory_order_relaxed);

    // 인터리브(Interleaved) 버퍼에서 선택된 모노 채널 샘플만 추출
    for (unsigned int i = 0; i < nBufferFrames; ++i) {
        float sample = input[i * totalDeviceChannels_ + selectedChannel_] * gain;
        sample = std::clamp(sample, -1.0f, 1.0f);

        float absSample = std::abs(sample);
        if (absSample > peak) peak = absSample;
        sumSquares += static_cast<double>(sample) * static_cast<double>(sample);

        ringBuffer_[wIdx] = sample;
        wIdx = (wIdx + 1) % WAVEFORM_BUFFER_SIZE;
    }

    writeIndex_.store(wIdx, std::memory_order_release);

    float rms = static_cast<float>(std::sqrt(sumSquares / nBufferFrames));
    currentRms_.store(rms, std::memory_order_relaxed);
    currentPeak_.store(peak, std::memory_order_relaxed);

    // 누적 샘플 기반 마스터 오디오 클럭 갱신
    uint64_t totalSamples = totalProcessedSamples_.fetch_add(nBufferFrames, std::memory_order_relaxed) + nBufferFrames;
    double clockMs = (static_cast<double>(totalSamples) / static_cast<double>(sampleRate_)) * 1000.0;
    masterClockMs_.store(clockMs, std::memory_order_release);
}

void AudioEngine::copyRecentWaveform(std::vector<float>& outBuffer) const {
    outBuffer.resize(WAVEFORM_BUFFER_SIZE);
    size_t rIdx = writeIndex_.load(std::memory_order_acquire);

    for (size_t i = 0; i < WAVEFORM_BUFFER_SIZE; ++i) {
        outBuffer[i] = ringBuffer_[(rIdx + i) % WAVEFORM_BUFFER_SIZE];
    }
}

