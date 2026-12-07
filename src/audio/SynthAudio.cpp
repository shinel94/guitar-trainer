#include "SynthAudio.h"
#include "RtAudio.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
constexpr double kTwoPi = 6.28318530717958647692;
} // namespace

SynthAudio::SynthAudio() = default;

SynthAudio::~SynthAudio() {
    stop();
}

bool SynthAudio::start() {
    if (isRunning_.load()) return true;

    try {
        rtAudio_ = std::make_unique<RtAudio>();
    } catch (...) {
        std::cerr << "[SynthAudio] Failed to initialize RtAudio output.\n";
        return false;
    }

    unsigned int devId = rtAudio_->getDefaultOutputDevice();
    if (devId == 0) {
        auto ids = rtAudio_->getDeviceIds();
        for (unsigned int id : ids) {
            if (rtAudio_->getDeviceInfo(id).outputChannels > 0) {
                devId = id;
                break;
            }
        }
    }
    if (devId == 0) {
        std::cerr << "[SynthAudio] No audio output device found.\n";
        return false;
    }

    RtAudio::DeviceInfo info = rtAudio_->getDeviceInfo(devId);
    sampleRate_ = (info.preferredSampleRate > 0) ? info.preferredSampleRate : 48000;
    outChannels_ = std::min(2u, std::max(1u, info.outputChannels));

    RtAudio::StreamParameters outParams;
    outParams.deviceId = devId;
    outParams.nChannels = outChannels_;
    outParams.firstChannel = 0;

    unsigned int bufferFrames = 256;
    RtAudioErrorType err = rtAudio_->openStream(
        &outParams,
        nullptr,
        RTAUDIO_FLOAT32,
        sampleRate_,
        &bufferFrames,
        &SynthAudio::audioCallback,
        this
    );

    if (err != RTAUDIO_NO_ERROR) {
        std::cerr << "[SynthAudio] openStream error: " << rtAudio_->getErrorText() << "\n";
        return false;
    }

    unsigned int actualRate = rtAudio_->getStreamSampleRate();
    if (actualRate > 0) {
        sampleRate_ = actualRate;
    }

    err = rtAudio_->startStream();
    if (err != RTAUDIO_NO_ERROR) {
        std::cerr << "[SynthAudio] startStream error: " << rtAudio_->getErrorText() << "\n";
        rtAudio_->closeStream();
        return false;
    }

    isRunning_.store(true);
    return true;
}

void SynthAudio::stop() {
    if (!rtAudio_) return;
    if (rtAudio_->isStreamRunning()) {
        rtAudio_->stopStream();
    }
    if (rtAudio_->isStreamOpen()) {
        rtAudio_->closeStream();
    }
    isRunning_.store(false);
}

void SynthAudio::triggerNote(float freqHz, float durationSec) {
    if (!isRunning_.load(std::memory_order_relaxed) ||
        !enabled_.load(std::memory_order_relaxed) ||
        freqHz <= 20.0f) {
        return;
    }

    size_t w = cmdWrite_.load(std::memory_order_relaxed);
    size_t nextW = (w + 1) % QUEUE_SIZE;
    if (nextW == cmdRead_.load(std::memory_order_acquire)) {
        return; // Queue full
    }
    cmdQueue_[w] = {freqHz, durationSec};
    cmdWrite_.store(nextW, std::memory_order_release);
}

void SynthAudio::pushMonitorSample(float sample) {
    if (!isRunning_.load(std::memory_order_relaxed) ||
        !monitorEnabled_.load(std::memory_order_relaxed)) {
        return;
    }
    size_t w = monWrite_.load(std::memory_order_relaxed);
    size_t nextW = (w + 1) % MONITOR_BUFFER_SIZE;
    if (nextW == monRead_.load(std::memory_order_acquire)) {
        // Advance read pointer slightly if output is slower to keep latency minimal
        monRead_.store((monRead_.load(std::memory_order_relaxed) + 1) % MONITOR_BUFFER_SIZE,
                       std::memory_order_release);
    }
    monitorRing_[w] = sample;
    monWrite_.store(nextW, std::memory_order_release);
}

int SynthAudio::audioCallback(void* outputBuffer,
                              void* /*inputBuffer*/,
                              unsigned int nBufferFrames,
                              double /*streamTime*/,
                              unsigned int /*status*/,
                              void* userData) {
    auto* synth = static_cast<SynthAudio*>(userData);
    if (synth && outputBuffer) {
        synth->renderAudio(static_cast<float*>(outputBuffer), nBufferFrames);
    }
    return 0;
}

void SynthAudio::renderAudio(float* output, unsigned int nBufferFrames) {
    // 1. Drain pending note triggers from lock-free SPSC queue
    size_t r = cmdRead_.load(std::memory_order_relaxed);
    size_t w = cmdWrite_.load(std::memory_order_acquire);
    while (r != w) {
        const NoteCmd& cmd = cmdQueue_[r];
        // Find inactive voice or oldest voice
        size_t chosen = 0;
        uint32_t oldestAge = 0xFFFFFFFFu;
        for (size_t i = 0; i < MAX_VOICES; ++i) {
            if (!voices_[i].active) {
                chosen = i;
                break;
            }
            if (voices_[i].age < oldestAge) {
                oldestAge = voices_[i].age;
                chosen = i;
            }
        }
        Voice& v = voices_[chosen];
        v.active = true;
        v.phase = 0.0;
        v.phaseInc = (kTwoPi * static_cast<double>(cmd.freqHz)) / static_cast<double>(sampleRate_);
        v.env = 1.0f;
        float totalSamples = std::max(100.0f, cmd.durationSec * static_cast<float>(sampleRate_));
        v.decayRate = std::exp(-4.5f / totalSamples);
        v.age = ++voiceCounter_;

        r = (r + 1) % QUEUE_SIZE;
    }
    cmdRead_.store(r, std::memory_order_release);

    const bool enabled = enabled_.load(std::memory_order_relaxed);
    const bool monEnabled = monitorEnabled_.load(std::memory_order_relaxed);
    const float vol = volume_.load(std::memory_order_relaxed);
    const float monGain = monitorGain_.load(std::memory_order_relaxed);
    const unsigned int inRate = monitorInputRate_.load(std::memory_order_relaxed);

    // Adaptive resampling ratio to match input clock (e.g. 44.1kHz Scarlett) to output clock (e.g. 48kHz Earphones)
    size_t mRead = monRead_.load(std::memory_order_relaxed);
    const size_t mWrite = monWrite_.load(std::memory_order_acquire);
    size_t mAvail = (mWrite + MONITOR_BUFFER_SIZE - mRead) % MONITOR_BUFFER_SIZE;

    constexpr size_t kTargetFill = 768; // ~16ms jitter buffer for 512-frame input bursts
    if (mAvail > 3072) {
        mRead = (mWrite + MONITOR_BUFFER_SIZE - kTargetFill) % MONITOR_BUFFER_SIZE;
        mAvail = kTargetFill;
        monFrac_ = 0.0;
    }

    const double baseRatio = static_cast<double>(inRate) / static_cast<double>(sampleRate_);
    const double fillError = static_cast<double>(static_cast<int>(mAvail) - static_cast<int>(kTargetFill));
    const double rateAdjust = std::clamp(fillError * 0.000015, -0.015, 0.015);
    const double stepRatio = baseRatio * (1.0 + rateAdjust);

    // 1-pole cabinet low-pass (~4.5 kHz) coefficient for warm amp-like monitor tone
    const float cabAlpha = 1.0f - std::exp(-static_cast<float>(kTwoPi) * 4500.0f / static_cast<float>(sampleRate_));

    // 2. Synthesize warm plucked guitar/synth tone + resampled guitar monitor (stereo)
    for (unsigned int i = 0; i < nBufferFrames; ++i) {
        float mix = 0.0f;
        if (enabled) {
            for (size_t vIdx = 0; vIdx < MAX_VOICES; ++vIdx) {
                Voice& v = voices_[vIdx];
                if (!v.active) continue;

                double p = v.phase;
                float bright = v.env * v.env;
                float s = static_cast<float>(
                    0.68 * std::sin(p) +
                    (0.24 * bright + 0.06) * std::sin(2.0 * p) +
                    (0.12 * bright) * std::sin(3.0 * p)
                );

                mix += s * v.env;

                v.phase += v.phaseInc;
                if (v.phase >= kTwoPi) v.phase -= kTwoPi;
                v.env *= v.decayRate;
                if (v.env < 0.0015f) {
                    v.active = false;
                }
            }
        }

        float monSample = 0.0f;
        if (monEnabled) {
            if (mAvail >= 2) {
                size_t idx0 = mRead;
                size_t idx1 = (mRead + 1) % MONITOR_BUFFER_SIZE;
                float frac = static_cast<float>(monFrac_);
                float raw = monitorRing_[idx0] * (1.0f - frac) + monitorRing_[idx1] * frac;
                lastMonSample_ = raw;

                monFrac_ += stepRatio;
                while (monFrac_ >= 1.0 && mAvail >= 2) {
                    monFrac_ -= 1.0;
                    mRead = (mRead + 1) % MONITOR_BUFFER_SIZE;
                    --mAvail;
                }
            } else {
                // Smooth fade-out on underrun to prevent audible thumps
                lastMonSample_ *= 0.985f;
            }

            // Warm clean-amp shaping: gentle soft-clip + 4.5 kHz cabinet filter
            float driven = std::tanh(lastMonSample_ * monGain * 1.4f) * 0.75f;
            cabFilterState_ += cabAlpha * (driven - cabFilterState_);
            monSample = cabFilterState_;
        }

        float outSample = std::clamp(mix * vol + monSample, -0.95f, 0.95f);
        for (unsigned int ch = 0; ch < outChannels_; ++ch) {
            output[i * outChannels_ + ch] = outSample;
        }
    }
    monRead_.store(mRead, std::memory_order_release);
}
