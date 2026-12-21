#include "BlobWriter.h"
#include "AccessCode.h"
#include <fstream>
#include <cstring>

void BlobWriter::setAccessCode(const std::string& code)
{
    accessCode = code;
}

void BlobWriter::addPresets(const std::vector<BlobFormat::Preset>& presetList,
                             const int16_t* sampleData, size_t sampleDataSizeBytes)
{
    // When combining multiple source files, each file's regions have sampleOffset
    // relative to their own pool (starting at 0). Adjust by the current pool size
    // so all offsets are correct in the combined pool.
    const size_t prevSize = rawSampleData.size();

    for (auto& p : presetList)
    {
        presets.push_back(p);
        if (prevSize > 0)
        {
            auto& added = presets.back();
            for (auto& region : added.regions)
                region.sampleOffset += static_cast<uint64_t>(prevSize);
        }
    }

    rawSampleData.resize(prevSize + sampleDataSizeBytes);
    std::memcpy(rawSampleData.data() + prevSize,
                reinterpret_cast<const uint8_t*>(sampleData),
                sampleDataSizeBytes);
}

bool BlobWriter::write(const std::string& filePath)
{
    errorMsg.clear();
    if (presets.empty()) { errorMsg = "No presets to write"; return false; }

    std::ofstream f(filePath, std::ios::binary);
    if (!f.is_open()) { errorMsg = "Cannot create output file"; return false; }

    //--------------------------------------------------------------------------
    // Build file layout:
    //   [FileHeader]
    //   [TOC entries  — one per preset, fixed size]
    //   [Region blocks — RegionPOD fields + Modulator records]
    //   [Sample data pool — ChaCha20 encrypted]
    //--------------------------------------------------------------------------

    BlobFormat::FileHeader header;
    header.magic       = BlobFormat::kMagic;
    header.version     = BlobFormat::kVersion;
    header.presetCount = static_cast<uint32_t>(presets.size());

    // SHA-256 hash of access code → stored in header (never the plaintext code)
    if (!accessCode.empty())
    {
        auto hash = AccessCode::sha256(accessCode);
        std::memcpy(header.accessHash, hash.data(), 32);
    }

    const uint64_t headerSize = sizeof(BlobFormat::FileHeader);

    // Write placeholder header; we'll rewrite it at the end with correct offsets
    f.write(reinterpret_cast<const char*>(&header),
            static_cast<std::streamsize>(headerSize));

    //--------------------------------------------------------------------------
    // Calculate region block offsets
    //--------------------------------------------------------------------------
    header.tocOffset = static_cast<uint64_t>(f.tellp());

    const uint64_t tocSize         = presets.size() * sizeof(BlobFormat::TocEntry);
    const uint64_t regionBlockStart = header.tocOffset + tocSize;
    uint64_t currentRegionOffset    = regionBlockStart;

    struct PresetLayout { uint64_t regionOffset; };
    std::vector<PresetLayout> layouts(presets.size());

    for (size_t pi = 0; pi < presets.size(); ++pi)
    {
        layouts[pi].regionOffset = currentRegionOffset;
        uint64_t blockSize = 0;

        for (auto& region : presets[pi].regions)
        {
            // Fixed RegionPOD fields (excluding the vector member)
            blockSize += sizeof(uint8_t)  * 4;             // key/vel range low/high
            blockSize += sizeof(uint8_t);                   // rootKey
            blockSize += sizeof(int8_t)   * 2;             // fineTune, coarseTune
            blockSize += sizeof(uint64_t) * 2;             // sampleOffset, sampleSize
            blockSize += sizeof(uint32_t);                  // sampleRate
            blockSize += sizeof(uint16_t) * 2;             // channels, bitDepth
            blockSize += sizeof(uint8_t);                   // loopEnabled
            blockSize += sizeof(uint32_t) * 2;             // loopStart, loopEnd
            blockSize += sizeof(float);                     // attenuation
            blockSize += sizeof(int16_t);                   // pan
            blockSize += sizeof(BlobFormat::Envelope) * 2; // volumeEnv, modulationEnv
            blockSize += sizeof(BlobFormat::Filter);
            blockSize += sizeof(BlobFormat::LFO)      * 2; // vibLFO, modLFO
            blockSize += sizeof(uint16_t);                  // exclusiveClass
            blockSize += sizeof(uint16_t);                  // sampleType
            blockSize += sizeof(uint16_t);                  // modulatorCount
            blockSize += region.modulators.size() * sizeof(BlobFormat::Modulator);
        }

        currentRegionOffset += blockSize;
    }

    //--------------------------------------------------------------------------
    // Write TOC entries
    //--------------------------------------------------------------------------
    for (size_t pi = 0; pi < presets.size(); ++pi)
    {
        if (onProgress)
            onProgress(static_cast<int>(pi), static_cast<int>(presets.size()));

        BlobFormat::TocEntry toc;
        std::strncpy(toc.name, presets[pi].name, 127);
        toc.name[127]     = '\0';
        toc.bank          = presets[pi].bank;
        toc.program       = presets[pi].program;
        toc.sourceFormat  = presets[pi].sourceFormat;
        toc.regionCount   = static_cast<uint32_t>(presets[pi].regions.size());
        toc.regionOffset  = layouts[pi].regionOffset;
        f.write(reinterpret_cast<const char*>(&toc), sizeof(toc));
    }

    //--------------------------------------------------------------------------
    // Write region blocks
    //--------------------------------------------------------------------------
    auto writeVal = [&](const auto& val) {
        f.write(reinterpret_cast<const char*>(&val), sizeof(val));
    };

    for (auto& preset : presets)
    {
        for (auto& r : preset.regions)
        {
            writeVal(r.keyRangeLow);
            writeVal(r.keyRangeHigh);
            writeVal(r.velRangeLow);
            writeVal(r.velRangeHigh);
            writeVal(r.rootKey);
            writeVal(r.fineTune);
            writeVal(r.coarseTune);
            writeVal(r.sampleOffset);
            writeVal(r.sampleSize);
            writeVal(r.sampleRate);
            writeVal(r.channels);
            writeVal(r.bitDepth);
            writeVal(r.loopEnabled);
            writeVal(r.loopStart);
            writeVal(r.loopEnd);
            writeVal(r.attenuation);
            writeVal(r.pan);
            writeVal(r.volumeEnv);
            writeVal(r.modulationEnv);
            writeVal(r.filter);
            writeVal(r.vibLFO);
            writeVal(r.modLFO);
            writeVal(r.exclusiveClass);
            writeVal(r.sampleType);
            writeVal(r.modulatorCount);
            for (auto& mod : r.modulators) writeVal(mod);
        }
    }

    //--------------------------------------------------------------------------
    // Encrypt sample pool (ChaCha20, in-place copy)
    // The access code is never stored — only its SHA-256 hash is in the header.
    // The cipher key is SHA-256(accessCode + domain_salt), nonce is fixed.
    //--------------------------------------------------------------------------
    header.dataOffset = static_cast<uint64_t>(f.tellp());
    header.dataSize   = static_cast<uint64_t>(rawSampleData.size());

    if (!rawSampleData.empty())
    {
        // Work on a copy so rawSampleData stays unencrypted (allows multiple write() calls)
        std::vector<uint8_t> encryptedPool = rawSampleData;

        if (!accessCode.empty())
            AccessCode::Crypto::cipherSamples(encryptedPool.data(),
                                               encryptedPool.size(),
                                               accessCode);

        f.write(reinterpret_cast<const char*>(encryptedPool.data()),
                static_cast<std::streamsize>(encryptedPool.size()));
    }

    //--------------------------------------------------------------------------
    // Rewrite header with finalised offsets
    //--------------------------------------------------------------------------
    f.seekp(0);
    f.write(reinterpret_cast<const char*>(&header),
            static_cast<std::streamsize>(headerSize));

    f.close();

    if (onProgress)
        onProgress(static_cast<int>(presets.size()), static_cast<int>(presets.size()));

    return true;
}
