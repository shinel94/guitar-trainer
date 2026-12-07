#include "ConfigManager.h"
#include "JsonLite.h"

#include <algorithm>
#include <fstream>
#include <sstream>

bool ConfigManager::load(AppSettings& settings, const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        return false;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::string content = buffer.str();

    double num = 0.0;
    if (JsonLite::extractNumber(content, "audioApiId", num)) {
        settings.audioApiId = static_cast<int>(num);
    }
    std::string devName = JsonLite::extractString(content, "inputDeviceName");
    if (!devName.empty()) {
        settings.inputDeviceName = devName;
    }
    if (JsonLite::extractNumber(content, "inputChannel", num)) {
        settings.inputChannel = static_cast<unsigned int>(std::max(0, static_cast<int>(num)));
    }
    if (JsonLite::extractNumber(content, "sampleRate", num)) {
        unsigned int sr = static_cast<unsigned int>(num);
        if (sr == 44100 || sr == 48000) {
            settings.sampleRate = sr;
        }
    }
    if (JsonLite::extractNumber(content, "bufferSize", num)) {
        unsigned int bs = static_cast<unsigned int>(num);
        if (bs == 64 || bs == 128 || bs == 256 || bs == 512) {
            settings.bufferSize = bs;
        }
    }
    if (JsonLite::extractNumber(content, "inputGain", num)) {
        settings.inputGain = std::clamp(static_cast<float>(num), 0.1f, 5.0f);
    }
    if (JsonLite::extractNumber(content, "syncOffsetMs", num)) {
        settings.syncOffsetMs = std::clamp(static_cast<float>(num), -200.0f, 200.0f);
    }
    if (JsonLite::extractNumber(content, "judgmentWindowMs", num)) {
        settings.judgmentWindowMs = std::clamp(static_cast<float>(num), 30.0f, 100.0f);
    }

    return true;
}

bool ConfigManager::save(const AppSettings& settings, const std::string& path) {
    std::ofstream file(path);
    if (!file.is_open()) {
        return false;
    }

    file << "{\n"
         << "  \"audioApiId\": " << settings.audioApiId << ",\n"
         << "  \"inputDeviceName\": \"" << JsonLite::escapeString(settings.inputDeviceName) << "\",\n"
         << "  \"inputChannel\": " << settings.inputChannel << ",\n"
         << "  \"sampleRate\": " << settings.sampleRate << ",\n"
         << "  \"bufferSize\": " << settings.bufferSize << ",\n"
         << "  \"inputGain\": " << settings.inputGain << ",\n"
         << "  \"syncOffsetMs\": " << settings.syncOffsetMs << ",\n"
         << "  \"judgmentWindowMs\": " << settings.judgmentWindowMs << "\n"
         << "}\n";

    return file.good();
}
