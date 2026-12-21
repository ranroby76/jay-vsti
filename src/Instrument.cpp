// Jay - instrument loading, export and project storage.
#include "Instrument.h"
#include "BlobReader.h"
#include "BlobWriter.h"
#include <map>
#include <cstring>

namespace jay
{
    // =========================================================================
    // Helpers
    // =========================================================================
    juce::String noteName (int n)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        n = juce::jlimit (0, 127, n);
        return juce::String (names[n % 12]) + juce::String (n / 12 - 1);
    }

    juce::String fileSafe (const juce::String& s)
    {
        auto t = s.trim().replaceCharacters (":/\\*?\"<>|#", "__________");
        return t.isEmpty() ? juce::String ("Jay Instrument") : t;
    }

    std::vector<int> Instrument::bpmLayers() const
    {
        std::vector<int> v;
        for (auto& z : zones)
            if (z.bpm > 0 && std::find (v.begin(), v.end(), z.bpm) == v.end()) v.push_back (z.bpm);
        std::sort (v.begin(), v.end());
        return v;
    }

    juce::int64 Instrument::audioBytes() const
    {
        juce::int64 b = 0;
        for (auto& z : zones)
            b += (juce::int64) z.audio.getNumChannels() * z.audio.getNumSamples() * (juce::int64) sizeof (float);
        return b;
    }

    juce::String Instrument::describe() const
    {
        if (zones.empty()) return "Empty";
        juce::String s;
        s << (int) zones.size() << " zones  |  " << juce::String ((double) audioBytes() / (1024.0 * 1024.0), 1) << " MB";
        if (! zones.empty()) s << "  |  " << juce::String (zones.front().sampleRate / 1000.0, 1) << " kHz";
        if (tempoLoop) s << "  |  loop " << juce::String (loopBars, 2) << " bars @ " << juce::String (loopBpm, 1) << " bpm";
        if (captureInfo.isNotEmpty()) s << "  |  " << captureInfo;
        return s;
    }

    namespace
    {
        juce::AudioFormatManager& audioFormats()
        {
            struct M { M() { m.registerBasicFormats(); } juce::AudioFormatManager m; };
            static M m;
            return m.m;
        }

        bool readAudio (const juce::File& f, Zone& z)
        {
            std::unique_ptr<juce::AudioFormatReader> r (audioFormats().createReaderFor (f));
            if (r == nullptr || r->lengthInSamples <= 0) return false;
            const int ch = juce::jlimit (1, 2, (int) r->numChannels);
            const int len = (int) juce::jmin<juce::int64> (r->lengthInSamples, std::numeric_limits<int>::max() / 2);
            z.audio.setSize (ch, len);
            r->read (&z.audio, 0, len, 0, true, ch > 1);
            z.sampleRate = r->sampleRate;
            return true;
        }

        bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& audio, double sr, int bits)
        {
            f.deleteFile();
            std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (f);
            if (static_cast<juce::FileOutputStream*> (os.get())->failedToOpen()) return false;
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}
                                                 .withSampleRate (sr)
                                                 .withNumChannels (audio.getNumChannels())
                                                 .withBitsPerSample (bits));
            return w != nullptr && w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        }

        juce::MemoryBlock toFlac (const juce::AudioBuffer<float>& audio, double sr)
        {
            juce::MemoryBlock mb;
            {
                std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::MemoryOutputStream> (mb, false);
                juce::FlacAudioFormat flac;
                auto w = flac.createWriterFor (os, juce::AudioFormatWriterOptions{}
                                                      .withSampleRate (sr)
                                                      .withNumChannels (audio.getNumChannels())
                                                      .withBitsPerSample (24));
                if (w != nullptr) w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            }
            return mb;
        }

        bool fromFlac (const juce::MemoryBlock& mb, Zone& z)
        {
            juce::FlacAudioFormat flac;
            std::unique_ptr<juce::AudioFormatReader> r (flac.createReaderFor (new juce::MemoryInputStream (mb, false), true));
            if (r == nullptr || r->lengthInSamples <= 0) return false;
            const int ch = juce::jlimit (1, 2, (int) r->numChannels);
            z.audio.setSize (ch, (int) r->lengthInSamples);
            r->read (&z.audio, 0, (int) r->lengthInSamples, 0, true, ch > 1);
            z.sampleRate = r->sampleRate;
            return true;
        }
    }

    // =========================================================================
    // SFZ
    // =========================================================================
    std::shared_ptr<Instrument> loadSfz (const juce::File& sfzFile,
                                         std::function<void (const juce::String&, const juce::String&)> globalOpcode,
                                         juce::String& error)
    {
        auto content = sfzFile.loadFileAsString();
        if (content.isEmpty()) { error = "Could not read " + sfzFile.getFileName(); return nullptr; }

        auto inst = std::make_shared<Instrument>();
        inst->source = Instrument::Source::sfz;
        inst->file = sfzFile;
        inst->name = sfzFile.getFileNameWithoutExtension();

        const auto base = sfzFile.getParentDirectory();
        juce::String defaultPath;

        struct Pending { Zone z; juce::File file; };
        std::vector<Pending> pending;

        bool inGlobal = false, inGroup = false, inRegion = false;
        Zone cur;  juce::File curFile;
        Zone group;                            // <group>-level defaults

        auto applyRegionOpcode = [&] (Zone& z, juce::File* f, const juce::String& key, const juce::String& val)
        {
            if (key == "sample" && f != nullptr)
            {
                auto native = (defaultPath + val).replace ("/", juce::File::getSeparatorString())
                                                 .replace ("\\", juce::File::getSeparatorString());
                *f = base.getChildFile (native);
                z.sampleName = f->getFileNameWithoutExtension();
            }
            else if (key == "key")            { z.lokey = z.hikey = z.keycenter = val.getIntValue(); }
            else if (key == "lokey")            z.lokey = val.getIntValue();
            else if (key == "hikey")            z.hikey = val.getIntValue();
            else if (key == "pitch_keycenter")  z.keycenter = val.getIntValue();
            else if (key == "lovel")            z.lovel = val.getIntValue();
            else if (key == "hivel")            z.hivel = val.getIntValue();
            else if (key == "loop_mode")        z.loop = (val == "loop_continuous" || val == "loop_sustain");
            else if (key == "loop_start")       z.loopStart = val.getLargeIntValue();
            else if (key == "loop_end")         z.loopEnd = val.getLargeIntValue();
            else if (key == "volume")           z.volumeDb = val.getFloatValue();
            else if (key == "tune")             z.tuneCents = val.getIntValue();
            else if (key == "transpose")        z.tuneCents += val.getIntValue() * 100;
            else if (key == "offset")           z.offset = val.getIntValue();
            else if (key == "seq_length")       z.seqLength = juce::jmax (1, val.getIntValue());
            else if (key == "seq_position")     z.seqPosition = juce::jmax (1, val.getIntValue());
        };

        auto applyOpcode = [&] (const juce::String& rawOp)
        {
            auto o = rawOp.trim();
            if (o.isEmpty()) return;
            auto key = o.upToFirstOccurrenceOf ("=", false, false).trim();
            auto val = o.fromFirstOccurrenceOf ("=", false, false).trim();
            if (key.isEmpty()) return;

            if (key == "default_path") { defaultPath = val; return; }
            if (globalOpcode) globalOpcode (key, val);

            if (inRegion)                applyRegionOpcode (cur, &curFile, key, val);
            else if (inGroup || inGlobal) applyRegionOpcode (group, nullptr, key, val);
        };

        auto parseOpcodes = [&] (juce::String rem)
        {
            rem = rem.trim();
            if (rem.isEmpty()) return;
            // sample= runs to the end of the line and may contain spaces
            const int sp = rem.indexOf ("sample=");
            if (sp >= 0)
            {
                for (auto& op : juce::StringArray::fromTokens (rem.substring (0, sp).trim(), " \t", ""))
                    applyOpcode (op);
                applyOpcode (rem.substring (sp).trim());
            }
            else
            {
                for (auto& op : juce::StringArray::fromTokens (rem, " \t", ""))
                    applyOpcode (op);
            }
        };

        auto flush = [&]
        {
            if (inRegion && curFile != juce::File())
                pending.push_back ({ cur, curFile });
        };

        for (auto& line : juce::StringArray::fromLines (content))
        {
            auto t = line.upToFirstOccurrenceOf ("//", false, false).trim();
            bool consumed = true;
            while (consumed && t.isNotEmpty())
            {
                consumed = false;
                if (t.startsWith ("<global>"))
                {
                    flush(); inGlobal = true; inGroup = false; inRegion = false; group = Zone();
                    t = t.fromFirstOccurrenceOf (">", false, false).trim(); consumed = true;
                }
                else if (t.startsWith ("<control>") || t.startsWith ("<curve>") || t.startsWith ("<effect>")
                         || t.startsWith ("<master>"))
                {
                    flush(); inGlobal = false; inGroup = false; inRegion = false;
                    if (t.startsWith ("<master>")) inGlobal = true;
                    t = t.fromFirstOccurrenceOf (">", false, false).trim(); consumed = true;
                }
                else if (t.startsWith ("<group>"))
                {
                    flush(); inGlobal = false; inGroup = true; inRegion = false; group = Zone();
                    t = t.fromFirstOccurrenceOf (">", false, false).trim(); consumed = true;
                }
                else if (t.startsWith ("<region>"))
                {
                    flush(); cur = group; curFile = juce::File(); inRegion = true;
                    t = t.fromFirstOccurrenceOf (">", false, false).trim(); consumed = true;
                }
            }
            if (t.isNotEmpty()) parseOpcodes (t);
        }
        flush();

        int missing = 0;
        for (auto& p : pending)
        {
            if (! readAudio (p.file, p.z)) { ++missing; continue; }
            inst->zones.push_back (std::move (p.z));
        }

        if (inst->zones.empty())
        {
            error = pending.empty() ? "No regions in " + sfzFile.getFileName()
                                    : "None of the samples in " + sfzFile.getFileName() + " could be read";
            return nullptr;
        }
        if (missing > 0) error = juce::String (missing) + " sample(s) could not be read";
        return inst;
    }

    // =========================================================================
    // .frb blob
    // =========================================================================
    // ---- The Jay block at the end of a patch: <xml> <uint64 size> "JAYPATCH" ----------------
    namespace
    {
        constexpr char patchMagic[8] = { 'J', 'A', 'Y', 'P', 'A', 'T', 'C', 'H' };

        juce::ValueTree readPatchBlock (const juce::File& frb)
        {
            juce::FileInputStream in (frb);
            const auto total = in.openedOk() ? in.getTotalLength() : 0;
            if (total < 16) return {};
            in.setPosition (total - 16);
            const auto size = in.readInt64();
            char magic[8] = {};
            in.read (magic, 8);
            if (std::memcmp (magic, patchMagic, 8) != 0 || size <= 0 || size > total - 16) return {};
            in.setPosition (total - 16 - size);
            juce::MemoryBlock mb;
            in.readIntoMemoryBlock (mb, (juce::pointer_sized_int) size);
            const auto xml = juce::parseXML (mb.toString());
            const auto vt = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
            return vt.hasType ("JayPatch") ? vt : juce::ValueTree();
        }
    }

    bool isJayPatch (const juce::File& frb)
    {
        return readPatchBlock (frb).isValid();
    }

    std::shared_ptr<Instrument> loadBlob (const juce::File& frb, int presetIndex,
                                          const juce::String& accessCode, juce::String& error)
    {
        BlobReader reader;
        if (! reader.open (frb.getFullPathName().toStdString(), accessCode.toStdString()))
        {
            error = juce::String (reader.getError());
            return nullptr;
        }

        const auto& presets = reader.getPresets();
        if (presets.empty()) { error = "The blob holds no presets"; return nullptr; }
        presetIndex = juce::jlimit (0, (int) presets.size() - 1, presetIndex);

        auto inst = std::make_shared<Instrument>();
        inst->source = Instrument::Source::blob;
        inst->file = frb;

        // A Jay patch is one instrument: every tempo (preset) comes back together, with the
        // zone details and the Play tab settings. Any other blob: the chosen preset.
        const auto block = readPatchBlock (frb);
        const bool patch = block.isValid();
        std::map<std::pair<int, int>, juce::ValueTree> extras;
        if (patch)
        {
            for (auto zt : block.getChildWithName ("Zones"))
                extras[{ (int) zt.getProperty ("p"), (int) zt.getProperty ("r") }] = zt;
            inst->name = block.getProperty ("name", juce::String (presets.front().name)).toString();
            inst->captureInfo = block.getProperty ("captureInfo").toString();
            inst->tempoLoop = block.getProperty ("tempoLoop", false);
            inst->loopBpm = (float) (double) block.getProperty ("loopBpm", 120.0);
            inst->loopBars = (float) (double) block.getProperty ("loopBars", 1.0);
            inst->samplerSettings = block.getChildWithName ("SamplerParams").createCopy();
            inst->blobPresets.add (inst->name);
            inst->blobPreset = 0;
        }
        else
        {
            for (auto& p : presets) inst->blobPresets.add (juce::String (p.name));
            inst->blobPreset = presetIndex;
            inst->name = juce::String (presets[(size_t) presetIndex].name);
        }

        int i = 0;
        for (int p = 0; p < (int) presets.size(); ++p)
        {
            if (! patch && p != presetIndex) continue;
            const auto& preset = presets[(size_t) p];
            for (int ri = 0; ri < (int) preset.regions.size(); ++ri)
            {
                const auto& r = preset.regions[(size_t) ri];
                auto fs = reader.getSampleDataFloat (r);
                if (fs.numFrames <= 0) continue;

                Zone z;
                z.lokey = r.keyRangeLow;   z.hikey = r.keyRangeHigh;
                z.lovel = r.velRangeLow;   z.hivel = r.velRangeHigh;
                z.keycenter = r.rootKey;
                z.loop = r.loopEnabled > 0;
                z.loopStart = r.loopStart; z.loopEnd = r.loopEnd;
                z.volumeDb = -r.attenuation;
                z.tuneCents = (int) r.fineTune + (int) r.coarseTune * 100;
                z.sampleName = inst->name + "_" + juce::String (i++);
                z.sampleRate = fs.sampleRate;

                if (auto it = extras.find ({ p, ri }); it != extras.end())
                {
                    const auto& zt = it->second;
                    z.seqLength = juce::jmax (1, (int) zt.getProperty ("seqLength", 1));
                    z.seqPosition = juce::jlimit (1, z.seqLength, (int) zt.getProperty ("seqPosition", 1));
                    z.bpm = zt.getProperty ("bpm", 0);
                    z.recordedVelocity = zt.getProperty ("recVel", z.hivel);
                    z.offset = zt.getProperty ("offset", 0);
                    if (zt.hasProperty ("name")) z.sampleName = zt.getProperty ("name").toString();
                }

                const int ch = juce::jlimit (1, 2, (int) fs.channels);
                z.audio.setSize (ch, fs.numFrames);
                for (int c = 0; c < ch; ++c)
                {
                    auto* dst = z.audio.getWritePointer (c);
                    for (int s = 0; s < fs.numFrames; ++s)
                        dst[s] = fs.data[(size_t) (s * fs.channels + c)];
                }
                inst->zones.push_back (std::move (z));
            }
        }

        if (inst->zones.empty()) { error = "The preset has no playable samples"; return nullptr; }
        return inst;
    }

    // =========================================================================
    // Export
    // =========================================================================
    namespace
    {
        juce::String zoneFileName (const Instrument& inst, const Zone& z, int index)
        {
            juce::String n = z.sampleName.isNotEmpty() ? z.sampleName
                                                       : inst.name + "_" + juce::String (index);
            return fileSafe (n) + ".wav";
        }
    }

    bool exportSfz (const Instrument& inst, const juce::File& sfzIn, const juce::String& globalSection, juce::String& error)
    {
        const auto sfzFile = sfzIn.withFileExtension ("sfz");
        const auto folderName = fileSafe (sfzFile.getFileNameWithoutExtension()) + " samples";
        const auto folder = sfzFile.getParentDirectory().getChildFile (folderName);
        if (! folder.createDirectory()) { error = "Cannot create " + folder.getFullPathName(); return false; }

        // One set of WAVs; with BPM layers one .sfz per tempo ("Name 120bpm.sfz")
        std::vector<juce::String> files (inst.zones.size());
        juce::StringArray used;
        for (int i = 0; i < (int) inst.zones.size(); ++i)
        {
            const auto& z = inst.zones[(size_t) i];
            auto fname = zoneFileName (inst, z, i);
            if (used.contains (fname)) fname = fname.dropLastCharacters (4) + "_" + juce::String (i) + ".wav";
            used.add (fname);
            files[(size_t) i] = fname;
            if (! writeWav (folder.getChildFile (fname), z.audio, z.sampleRate, 24))
            {
                error = "Cannot write " + fname;
                return false;
            }
        }

        auto layers = inst.bpmLayers();
        const bool layered = ! layers.empty();
        if (! layered) layers.push_back (0);

        for (int bpm : layers)
        {
            juce::String sfz;
            sfz << "// " << inst.name << (layered ? " - " + juce::String (bpm) + " bpm" : juce::String()) << " - made with Jay (Fanan)\n";
            if (inst.captureInfo.isNotEmpty()) sfz << "// " << inst.captureInfo << "\n";
            sfz << "\n<global>\n" << globalSection << "\n";

            for (int i = 0; i < (int) inst.zones.size(); ++i)
            {
                const auto& z = inst.zones[(size_t) i];
                if (layered && z.bpm != bpm) continue;
                sfz << "<region> sample=" << folderName << "/" << files[(size_t) i] << "\n";
                sfz << "lokey=" << z.lokey << " hikey=" << z.hikey << " pitch_keycenter=" << z.keycenter << "\n";
                sfz << "lovel=" << z.lovel << " hivel=" << z.hivel << "\n";
                if (z.seqLength > 1) sfz << "seq_length=" << z.seqLength << " seq_position=" << z.seqPosition << "\n";
                if (z.tuneCents != 0) sfz << "tune=" << z.tuneCents << "\n";
                if (std::abs (z.volumeDb) > 0.01f) sfz << "volume=" << juce::String (z.volumeDb, 2) << "\n";
                if (z.offset > 0) sfz << "offset=" << z.offset << "\n";
                if (z.loop && z.loopEnd > z.loopStart)
                    sfz << "loop_mode=loop_continuous loop_start=" << juce::String (z.loopStart)
                        << " loop_end=" << juce::String (z.loopEnd) << "\n";
                sfz << "\n";
            }

            const auto out = layered ? sfzFile.getSiblingFile (sfzFile.getFileNameWithoutExtension() + " " + juce::String (bpm) + "bpm.sfz")
                                     : sfzFile;
            if (! out.replaceWithText (sfz)) { error = "Cannot write " + out.getFullPathName(); return false; }
        }
        return true;
    }

    bool exportBlob (const Instrument& inst, const juce::File& frbIn, const juce::String& accessCode, juce::String& error,
                     const juce::ValueTree& samplerSettings, const juce::String& nameIn)
    {
        const auto frb = frbIn.withFileExtension ("frb");
        const auto name = nameIn.isNotEmpty() ? nameIn : inst.name;

        // With BPM layers: one preset per tempo ("Name 120 bpm"), so the SFZ Player can pick one
        auto layers = inst.bpmLayers();
        const bool layered = ! layers.empty();
        if (! layered) layers.push_back (0);

        juce::ValueTree zonesTree ("Zones");   // what the blob format cannot hold, per region
        std::vector<BlobFormat::Preset> presets;
        std::vector<int16_t> pool;
        for (int bpm : layers)
        {
            BlobFormat::Preset preset;
            const auto pname = layered ? name + " " + juce::String (bpm) + " bpm" : name;
            std::strncpy (preset.name, pname.substring (0, 127).toRawUTF8(), 127);
            preset.sourceFormat = 1;

            for (auto& z : inst.zones)
            {
                if (layered && z.bpm != bpm) continue;
                BlobFormat::Region r;
                r.keyRangeLow  = (uint8_t) juce::jlimit (0, 127, z.lokey);
                r.keyRangeHigh = (uint8_t) juce::jlimit (0, 127, z.hikey);
                r.velRangeLow  = (uint8_t) juce::jlimit (0, 127, z.lovel);
                r.velRangeHigh = (uint8_t) juce::jlimit (0, 127, z.hivel);
                r.rootKey      = (uint8_t) juce::jlimit (0, 127, z.keycenter);
                r.coarseTune   = (int8_t) juce::jlimit (-120, 120, z.tuneCents / 100);
                r.fineTune     = (int8_t) (z.tuneCents % 100);
                r.sampleRate   = (uint32_t) juce::roundToInt (z.sampleRate);
                r.channels     = (uint16_t) z.audio.getNumChannels();
                r.bitDepth     = 16;
                r.loopEnabled  = (z.loop && z.loopEnd > z.loopStart) ? 1 : 0;
                r.loopStart    = (uint32_t) z.loopStart;
                r.loopEnd      = (uint32_t) z.loopEnd;
                r.attenuation  = -z.volumeDb;
                r.sampleOffset = (uint64_t) pool.size() * sizeof (int16_t);

                // x 32768, the reader's / 32768: saving a loaded patch again keeps every sample exact
                const int ch = z.audio.getNumChannels(), n = z.audio.getNumSamples();
                pool.reserve (pool.size() + (size_t) (ch * n));
                for (int s = 0; s < n; ++s)
                    for (int c = 0; c < ch; ++c)
                        pool.push_back ((int16_t) juce::jlimit (-32768, 32767,
                                            juce::roundToInt (z.audio.getSample (c, s) * 32768.0f)));

                r.sampleSize = (uint64_t) ch * (uint64_t) n * sizeof (int16_t);

                juce::ValueTree zt ("Z");
                zt.setProperty ("p", (int) presets.size(), nullptr);
                zt.setProperty ("r", (int) preset.regions.size(), nullptr);
                zt.setProperty ("seqLength", z.seqLength, nullptr);
                zt.setProperty ("seqPosition", z.seqPosition, nullptr);
                zt.setProperty ("bpm", z.bpm, nullptr);
                zt.setProperty ("recVel", z.recordedVelocity, nullptr);
                if (z.offset > 0) zt.setProperty ("offset", z.offset, nullptr);
                zt.setProperty ("name", z.sampleName, nullptr);
                zonesTree.appendChild (zt, nullptr);

                preset.regions.push_back (r);
            }
            if (! preset.regions.empty()) presets.push_back (std::move (preset));
        }

        if (presets.empty()) { error = "Nothing to export"; return false; }

        // Written next to the target first, so a failed or cut-off save never damages a patch
        juce::TemporaryFile temp (frb);
        BlobWriter writer;
        writer.setAccessCode (accessCode.toStdString());
        writer.addPresets (presets, pool.data(), pool.size() * sizeof (int16_t));
        if (! writer.write (temp.getFile().getFullPathName().toStdString()))
        {
            error = juce::String (writer.getError());
            return false;
        }

        juce::ValueTree block ("JayPatch");
        block.setProperty ("version", 1, nullptr);
        block.setProperty ("name", name, nullptr);
        block.setProperty ("captureInfo", inst.captureInfo, nullptr);
        block.setProperty ("tempoLoop", inst.tempoLoop, nullptr);
        block.setProperty ("loopBpm", inst.loopBpm, nullptr);
        block.setProperty ("loopBars", inst.loopBars, nullptr);
        if (samplerSettings.isValid())
        {
            auto s = samplerSettings.createCopy();
            if (! s.hasType ("SamplerParams"))
            {
                juce::ValueTree named ("SamplerParams");
                named.copyPropertiesAndChildrenFrom (s, nullptr);
                s = named;
            }
            block.appendChild (s, nullptr);
        }
        block.appendChild (zonesTree, nullptr);

        {
            const auto text = block.toXmlString();
            juce::FileOutputStream out (temp.getFile());   // positioned at the end: appends
            if (! out.openedOk()) { error = "Cannot write " + frb.getFileName(); return false; }
            out.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
            out.writeInt64 ((juce::int64) text.getNumBytesAsUTF8());
            out.write (patchMagic, 8);
            out.flush();
            if (out.getStatus().failed()) { error = out.getStatus().getErrorMessage(); return false; }
        }

        if (! temp.overwriteTargetFileWithTemporary())
        {
            error = "Cannot replace " + frb.getFullPathName() + " (is it open somewhere else?)";
            return false;
        }
        return true;
    }


    // =========================================================================
    // DAW project storage
    // =========================================================================
    juce::ValueTree toValueTree (const Instrument& inst)
    {
        juce::ValueTree vt ("Instrument");
        vt.setProperty ("source", (int) inst.source, nullptr);
        vt.setProperty ("name", inst.name, nullptr);
        vt.setProperty ("file", inst.file.getFullPathName(), nullptr);
        vt.setProperty ("blobPreset", inst.blobPreset, nullptr);
        vt.setProperty ("tempoLoop", inst.tempoLoop, nullptr);
        vt.setProperty ("loopBpm", (double) inst.loopBpm, nullptr);
        vt.setProperty ("loopBars", (double) inst.loopBars, nullptr);
        vt.setProperty ("captureInfo", inst.captureInfo, nullptr);

        if (inst.source != Instrument::Source::capture)
            return vt;  // SFZ and blobs reload from their files

        for (auto& z : inst.zones)
        {
            juce::ValueTree zt ("Zone");
            zt.setProperty ("lokey", z.lokey, nullptr);
            zt.setProperty ("hikey", z.hikey, nullptr);
            zt.setProperty ("key", z.keycenter, nullptr);
            zt.setProperty ("lovel", z.lovel, nullptr);
            zt.setProperty ("hivel", z.hivel, nullptr);
            zt.setProperty ("seqLen", z.seqLength, nullptr);
            zt.setProperty ("seqPos", z.seqPosition, nullptr);
            zt.setProperty ("loop", z.loop, nullptr);
            zt.setProperty ("loopStart", (juce::int64) z.loopStart, nullptr);
            zt.setProperty ("loopEnd", (juce::int64) z.loopEnd, nullptr);
            zt.setProperty ("vol", (double) z.volumeDb, nullptr);
            zt.setProperty ("tune", z.tuneCents, nullptr);
            zt.setProperty ("offset", z.offset, nullptr);
            zt.setProperty ("recVel", z.recordedVelocity, nullptr);
            if (z.bpm > 0) zt.setProperty ("bpm", z.bpm, nullptr);
            zt.setProperty ("name", z.sampleName, nullptr);
            zt.setProperty ("flac", juce::var (toFlac (z.audio, z.sampleRate)), nullptr);
            vt.appendChild (zt, nullptr);
        }
        return vt;
    }

    std::shared_ptr<Instrument> fromValueTree (const juce::ValueTree& vt,
                                               std::function<void (const juce::String&, const juce::String&)> globalOpcode,
                                               const juce::String& blobCode)
    {
        if (! vt.hasType ("Instrument")) return nullptr;
        const auto source = (Instrument::Source) (int) vt.getProperty ("source", 0);
        const juce::File file (vt.getProperty ("file").toString());
        juce::String error;

        std::shared_ptr<Instrument> inst;
        if (source == Instrument::Source::sfz)
        {
            if (file.existsAsFile()) inst = loadSfz (file, globalOpcode, error);
        }
        else if (source == Instrument::Source::blob)
        {
            if (file.existsAsFile()) inst = loadBlob (file, (int) vt.getProperty ("blobPreset", 0), blobCode, error);
        }
        else if (source == Instrument::Source::capture)
        {
            inst = std::make_shared<Instrument>();
            inst->source = source;
            inst->name = vt.getProperty ("name").toString();
            for (auto zt : vt)
            {
                if (! zt.hasType ("Zone")) continue;
                Zone z;
                z.lokey = zt.getProperty ("lokey", 0);
                z.hikey = zt.getProperty ("hikey", 127);
                z.keycenter = zt.getProperty ("key", 60);
                z.lovel = zt.getProperty ("lovel", 0);
                z.hivel = zt.getProperty ("hivel", 127);
                z.seqLength = zt.getProperty ("seqLen", 1);
                z.seqPosition = zt.getProperty ("seqPos", 1);
                z.loop = zt.getProperty ("loop", false);
                z.loopStart = (juce::int64) zt.getProperty ("loopStart", 0);
                z.loopEnd = (juce::int64) zt.getProperty ("loopEnd", 0);
                z.volumeDb = (float) (double) zt.getProperty ("vol", 0.0);
                z.tuneCents = zt.getProperty ("tune", 0);
                z.offset = zt.getProperty ("offset", 0);
                z.recordedVelocity = zt.getProperty ("recVel", 127);
                z.bpm = zt.getProperty ("bpm", 0);
                z.sampleName = zt.getProperty ("name").toString();
                if (auto* mb = zt.getProperty ("flac").getBinaryData())
                    if (fromFlac (*mb, z))
                        inst->zones.push_back (std::move (z));
            }
            if (inst->zones.empty()) inst = nullptr;
        }

        if (inst != nullptr)
        {
            inst->tempoLoop = vt.getProperty ("tempoLoop", false);
            inst->loopBpm = (float) (double) vt.getProperty ("loopBpm", 120.0);
            inst->loopBars = (float) (double) vt.getProperty ("loopBars", 1.0);
            inst->captureInfo = vt.getProperty ("captureInfo").toString();
            if (inst->name.isEmpty()) inst->name = vt.getProperty ("name").toString();
        }
        return inst;
    }
}
