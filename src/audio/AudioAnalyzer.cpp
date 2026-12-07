#include "AudioAnalyzer.h"
#include "kiss_fftr.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kMpmClarityThreshold = 0.70f;
constexpr float kMpmMinGlobalMax = 0.45f;
constexpr float kMinSignalRms = 0.0015f;
constexpr float kOnsetMinRms = 0.006f;
constexpr float kOnsetRatioThreshold = 1.55f;
constexpr float kOnsetDeltaThreshold = 0.005f;
constexpr double kOnsetRefractoryMs = 60.0;
constexpr double kOnsetHoldMs = 65.0;
} // namespace

AudioAnalyzer::AudioAnalyzer()
    : fftOutRaw_((WINDOW_SIZE / 2 + 1) * 2, 0.0f) {
    for (size_t i = 0; i < WINDOW_SIZE; ++i) {
        hannWindow_[i] = 0.5f * (1.0f - std::cos(2.0f * kPi * static_cast<float>(i) /
                                                  static_cast<float>(WINDOW_SIZE - 1)));
    }
    fftCfg_ = kiss_fftr_alloc(static_cast<int>(WINDOW_SIZE), 0, nullptr, nullptr);
}

AudioAnalyzer::~AudioAnalyzer() {
    if (fftCfg_) {
        kiss_fftr_free(fftCfg_);
        fftCfg_ = nullptr;
    }
}

void AudioAnalyzer::reset() {
    prevRms_ = 0.0f;
    lastOnsetClockMs_ = -1000.0;
    onsetHoldUntilMs_ = -1000.0;
    smoothedFreq_ = 0.0f;

    detectedFreq_.store(0.0f, std::memory_order_relaxed);
    confidence_.store(0.0f, std::memory_order_relaxed);
    purity_.store(0.0f, std::memory_order_relaxed);
    isOnset_.store(false, std::memory_order_relaxed);
    rms_.store(0.0f, std::memory_order_relaxed);
}

void AudioAnalyzer::updateOnset(double currentClockMs, float frameRms) {
    rms_.store(frameRms, std::memory_order_relaxed);

    bool triggered = false;
    if (frameRms > kOnsetMinRms &&
        (currentClockMs - lastOnsetClockMs_) >= kOnsetRefractoryMs) {
        bool ratioHit = (prevRms_ > 1e-5f) ? (frameRms > prevRms_ * kOnsetRatioThreshold) : true;
        bool deltaHit = (frameRms - prevRms_) > kOnsetDeltaThreshold;
        if (ratioHit && deltaHit) {
            triggered = true;
            lastOnsetClockMs_ = currentClockMs;
            onsetHoldUntilMs_ = currentClockMs + kOnsetHoldMs;
            onsetCount_.fetch_add(1, std::memory_order_relaxed);
        }
    }
    prevRms_ = prevRms_ * 0.65f + frameRms * 0.35f;

    bool onsetActive = triggered || (currentClockMs <= onsetHoldUntilMs_);
    isOnset_.store(onsetActive, std::memory_order_release);
}

void AudioAnalyzer::analyzeSnapshot(const float* samples, size_t count, unsigned int sampleRate) {
    if (!samples || count < WINDOW_SIZE || sampleRate == 0) {
        return;
    }

    double mean = 0.0;
    for (size_t i = 0; i < WINDOW_SIZE; ++i) {
        float s = samples[i];
        analysisBuffer_[i] = s;
        mean += static_cast<double>(s);
    }
    mean /= static_cast<double>(WINDOW_SIZE);

    double sumSq = 0.0;
    for (size_t i = 0; i < WINDOW_SIZE; ++i) {
        float s = analysisBuffer_[i] - static_cast<float>(mean);
        analysisBuffer_[i] = s;
        sumSq += static_cast<double>(s) * static_cast<double>(s);
    }
    float windowRms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(WINDOW_SIZE)));

    if (windowRms < kMinSignalRms) {
        smoothedFreq_ = 0.0f;
        detectedFreq_.store(0.0f, std::memory_order_relaxed);
        confidence_.store(0.0f, std::memory_order_relaxed);
        purity_.store(0.0f, std::memory_order_relaxed);
        return;
    }

    float conf = 0.0f;
    float freq = detectPitchMpm(sampleRate, conf);

    float purity = 0.0f;
    if (freq >= MIN_GUITAR_FREQ && freq <= MAX_GUITAR_FREQ) {
        computeSpectrumAndPurity(sampleRate, freq, purity);
        // Light smoothing within +-35 cents so sharp pluck attack settles quickly to sustain pitch
        if (smoothedFreq_ > 0.0f &&
            std::abs(1200.0f * std::log2(freq / smoothedFreq_)) < 35.0f) {
            smoothedFreq_ = smoothedFreq_ * 0.45f + freq * 0.55f;
            freq = smoothedFreq_;
        } else {
            smoothedFreq_ = freq;
        }
    } else {
        smoothedFreq_ = 0.0f;
    }

    detectedFreq_.store(freq, std::memory_order_relaxed);
    confidence_.store(conf, std::memory_order_relaxed);
    purity_.store(purity, std::memory_order_release);
}

float AudioAnalyzer::detectPitchMpm(unsigned int sampleRate, float& outConfidence) {
    const size_t minTau = std::max<size_t>(2, static_cast<size_t>(sampleRate / MAX_GUITAR_FREQ));
    const size_t maxTau = std::min<size_t>(WINDOW_SIZE - 2, static_cast<size_t>(sampleRate / MIN_GUITAR_FREQ));

    if (minTau >= maxTau) {
        outConfidence = 0.0f;
        return 0.0f;
    }

    // 1. Normalized Square Difference Function (NSDF) - unbiased for decaying guitar envelopes
    for (size_t tau = minTau; tau <= maxTau; ++tau) {
        double acf = 0.0;
        double m = 0.0;
        const size_t len = WINDOW_SIZE - tau;
        for (size_t j = 0; j < len; ++j) {
            float a = analysisBuffer_[j];
            float b = analysisBuffer_[j + tau];
            acf += static_cast<double>(a) * static_cast<double>(b);
            m += static_cast<double>(a) * static_cast<double>(a) +
                 static_cast<double>(b) * static_cast<double>(b);
        }
        nsdfBuffer_[tau] = (m > 1e-12) ? static_cast<float>(2.0 * acf / m) : 0.0f;
    }

    // 2. Collect key maxima (highest peak in each positive lobe)
    size_t numMaxima = 0;
    float globalMax = 0.0f;
    bool inPositive = false;
    size_t curMaxTau = minTau;
    float curMaxVal = -1.0f;

    for (size_t tau = minTau; tau <= maxTau; ++tau) {
        float v = nsdfBuffer_[tau];
        if (v > 0.0f) {
            if (!inPositive) {
                inPositive = true;
                curMaxTau = tau;
                curMaxVal = v;
            } else if (v > curMaxVal) {
                curMaxVal = v;
                curMaxTau = tau;
            }
        } else if (inPositive) {
            inPositive = false;
            keyMaxima_[numMaxima++] = curMaxTau;
            if (curMaxVal > globalMax) globalMax = curMaxVal;
        }
    }
    if (inPositive && numMaxima < keyMaxima_.size()) {
        keyMaxima_[numMaxima++] = curMaxTau;
        if (curMaxVal > globalMax) globalMax = curMaxVal;
    }

    if (numMaxima == 0 || globalMax < kMpmMinGlobalMax) {
        outConfidence = 0.0f;
        return 0.0f;
    }

    // 3. Pick first key maximum >= kMpmClarityThreshold * globalMax
    const float threshold = kMpmClarityThreshold * globalMax;
    size_t bestTau = keyMaxima_[0];
    for (size_t i = 0; i < numMaxima; ++i) {
        size_t tau = keyMaxima_[i];
        if (nsdfBuffer_[tau] >= threshold) {
            bestTau = tau;
            break;
        }
    }

    outConfidence = std::clamp(nsdfBuffer_[bestTau], 0.0f, 1.0f);

    // 4. Sub-sample NSDF refinement (0.1-sample grid around bestTau + parabolic fit)
    float betterTau = static_cast<float>(bestTau);
    if (bestTau > minTau && bestTau < maxTau) {
        constexpr int kSteps = 21; // -1.0 to +1.0 in 0.1-sample steps
        constexpr float kStepSize = 0.1f;
        std::array<float, kSteps> fineNsdf{};
        int fineBestIdx = kSteps / 2;
        float fineMaxVal = -2.0f;

        for (int s = 0; s < kSteps; ++s) {
            float tauF = static_cast<float>(bestTau) + (static_cast<float>(s) - 10.0f) * kStepSize;
            size_t tauInt = static_cast<size_t>(std::floor(tauF));
            float frac = tauF - static_cast<float>(tauInt);
            const size_t len = WINDOW_SIZE - tauInt - 1;

            double acf = 0.0;
            double m = 0.0;
            for (size_t j = 0; j < len; ++j) {
                float a = analysisBuffer_[j];
                float b = analysisBuffer_[j + tauInt] * (1.0f - frac) +
                          analysisBuffer_[j + tauInt + 1] * frac;
                acf += static_cast<double>(a) * static_cast<double>(b);
                m += static_cast<double>(a) * static_cast<double>(a) +
                     static_cast<double>(b) * static_cast<double>(b);
            }
            float val = (m > 1e-12) ? static_cast<float>(2.0 * acf / m) : 0.0f;
            fineNsdf[static_cast<size_t>(s)] = val;
            if (val > fineMaxVal) {
                fineMaxVal = val;
                fineBestIdx = s;
            }
        }

        betterTau = static_cast<float>(bestTau) + (static_cast<float>(fineBestIdx) - 10.0f) * kStepSize;
        if (fineBestIdx > 0 && fineBestIdx < kSteps - 1) {
            float s0 = fineNsdf[static_cast<size_t>(fineBestIdx - 1)];
            float s1 = fineNsdf[static_cast<size_t>(fineBestIdx)];
            float s2 = fineNsdf[static_cast<size_t>(fineBestIdx + 1)];
            float denom = 2.0f * (2.0f * s1 - s2 - s0);
            if (std::abs(denom) > 1e-9f) {
                betterTau += ((s2 - s0) / denom) * kStepSize;
            }
        }
    }

    if (betterTau <= 0.0f) {
        outConfidence = 0.0f;
        return 0.0f;
    }

    return static_cast<float>(sampleRate) / betterTau;
}

float AudioAnalyzer::bandEnergy(float centerFreq, float binWidthHz, int radiusBins) const {
    int centerBin = static_cast<int>(std::round(centerFreq / binWidthHz));
    int maxBin = static_cast<int>(WINDOW_SIZE / 2);
    int startBin = std::max(1, centerBin - radiusBins);
    int endBin = std::min(maxBin, centerBin + radiusBins);

    float energy = 0.0f;
    for (int b = startBin; b <= endBin; ++b) {
        energy += powerSpectrum_[static_cast<size_t>(b)];
    }
    return energy;
}

void AudioAnalyzer::computeSpectrumAndPurity(unsigned int sampleRate, float& ioFreq, float& outPurity) {
    if (!fftCfg_ || sampleRate == 0) {
        outPurity = 0.0f;
        return;
    }

    for (size_t i = 0; i < WINDOW_SIZE; ++i) {
        fftIn_[i] = analysisBuffer_[i] * hannWindow_[i];
    }

    kiss_fftr(fftCfg_,
              fftIn_.data(),
              reinterpret_cast<kiss_fft_cpx*>(fftOutRaw_.data()));

    const size_t numBins = WINDOW_SIZE / 2 + 1;
    for (size_t k = 0; k < numBins; ++k) {
        float re = fftOutRaw_[2 * k];
        float im = fftOutRaw_[2 * k + 1];
        powerSpectrum_[k] = re * re + im * im;
    }

    const float binWidthHz = static_cast<float>(sampleRate) / static_cast<float>(WINDOW_SIZE);

    // Octave error correction: only halve if f0/2 is >= 75 Hz and clearly stronger than f0
    if (ioFreq > 150.0f) {
        float halfFreq = ioFreq * 0.5f;
        float eFund = bandEnergy(ioFreq, binWidthHz, 1);
        float eSub = bandEnergy(halfFreq, binWidthHz, 1);
        if (eSub > eFund * 0.85f && eSub > 0.0f) {
            ioFreq = halfFreq;
        }
    }

    // Harmonic Purity: sum_{k=1..6} E(k * f0) / E_total (in 50 Hz ~ 5000 Hz)
    float harmonicEnergy = 0.0f;
    for (int k = 1; k <= 6; ++k) {
        float hk = ioFreq * static_cast<float>(k);
        if (hk < static_cast<float>(sampleRate) * 0.48f) {
            harmonicEnergy += bandEnergy(hk, binWidthHz, 2);
        }
    }

    int minTotalBin = std::max(1, static_cast<int>(std::floor(50.0f / binWidthHz)));
    int maxTotalBin = std::min(static_cast<int>(numBins - 1),
                               static_cast<int>(std::ceil(5000.0f / binWidthHz)));
    float totalEnergy = 0.0f;
    for (int b = minTotalBin; b <= maxTotalBin; ++b) {
        totalEnergy += powerSpectrum_[static_cast<size_t>(b)];
    }

    if (totalEnergy > 1e-12f) {
        outPurity = std::clamp(harmonicEnergy / totalEnergy, 0.0f, 1.0f);
    } else {
        outPurity = 0.0f;
    }
}

AudioAnalysisResult AudioAnalyzer::getLatestResult() const {
    AudioAnalysisResult res;
    res.detectedFreq = detectedFreq_.load(std::memory_order_relaxed);
    res.confidence = confidence_.load(std::memory_order_relaxed);
    res.purity = purity_.load(std::memory_order_acquire);
    res.isOnset = isOnset_.load(std::memory_order_acquire);
    res.rms = rms_.load(std::memory_order_relaxed);
    res.onsetCount = onsetCount_.load(std::memory_order_relaxed);
    return res;
}
