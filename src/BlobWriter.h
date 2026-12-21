#pragma once
#include "BlobFormat.h"
#include <string>
#include <vector>
#include <functional>

class BlobWriter
{
public:
    BlobWriter() = default;

    // Set the access code (gets SHA-256 hashed into the blob)
    void setAccessCode(const std::string& code);

    // Add presets and their sample data
    void addPresets(const std::vector<BlobFormat::Preset>& presetList,
                    const int16_t* sampleData, size_t sampleDataSizeBytes);

    // Write the blob file
    bool write(const std::string& filePath);

    const std::string& getError() const { return errorMsg; }

    std::function<void(int, int)> onProgress;

private:
    std::string accessCode;
    std::vector<BlobFormat::Preset> presets;
    std::vector<uint8_t> rawSampleData; // Raw PCM pool
    std::string errorMsg;
};
