// Jay - the playable instrument ("blob"): zones + their audio.
// An Instrument is built once (by a capture, an SFZ load or a .frb load) and is
// never changed after it is handed to the sampler - it is swapped as a whole.
#pragma once

#include <JuceHeader.h>
#include <functional>
#include <memory>
#include <vector>

namespace jay
{
    juce::String noteName (int midiNote);          // 60 -> "C4"
    juce::String fileSafe (const juce::String& s); // for file and folder names

    struct Zone
    {
        int lokey = 0, hikey = 127, keycenter = 60;
        int lovel = 0, hivel = 127;
        int seqLength = 1, seqPosition = 1;        // round robin (1-based position)
        bool loop = false;
        juce::int64 loopStart = 0, loopEnd = 0;    // sample frames
        float volumeDb = 0.0f;
        int tuneCents = 0;
        int offset = 0;                            // start offset, frames
        int recordedVelocity = 127;                // the velocity it was played with (captures)
        int bpm = 0;                               // BPM layer it belongs to (0 = every tempo)

        juce::String sampleName;                   // used for export file names
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
    };

    struct Instrument
    {
        enum class Source { none, capture, sfz, blob };

        Source source = Source::none;
        juce::String name;
        juce::File file;                 // the SFZ or .frb it came from
        int blobPreset = 0;
        juce::StringArray blobPresets;

        // Tempo loops (captured in Tempo Loop mode): the Play tab's Loop Sync uses these
        bool tempoLoop = false;
        float loopBpm = 120.0f;
        float loopBars = 1.0f;

        juce::String captureInfo;        // "Serum 2 + Nexus · 3 vel · 2 rr"
        juce::ValueTree samplerSettings; // a Jay patch's Play tab settings (applied by Load Patch only)
        std::vector<Zone> zones;

        juce::int64 audioBytes() const;  // float audio in memory
        std::vector<int> bpmLayers() const;   // the tempos it was captured at (empty = one)
        juce::String describe() const;   // one line for the UI
    };

    using InstrumentPtr = std::shared_ptr<const Instrument>;

    // ---- Loading -----------------------------------------------------------
    // globalOpcode is called for every opcode in <global>/<group>/<region> that
    // the sampler engine treats as instrument-wide (envelopes, LFOs ...).
    std::shared_ptr<Instrument> loadSfz (const juce::File& sfz,
                                         std::function<void (const juce::String& key, const juce::String& value)> globalOpcode,
                                         juce::String& error);

    std::shared_ptr<Instrument> loadBlob (const juce::File& frb, int presetIndex,
                                          const juce::String& accessCode, juce::String& error);

    // ---- Saving ------------------------------------------------------------
    // Writes <name>.sfz next to a "<name> samples" folder of 24-bit WAVs.
    bool exportSfz (const Instrument&, const juce::File& sfzFile, const juce::String& globalSection, juce::String& error);

    // A Jay patch: an encrypted Fanan .frb blob (16-bit) that the SFZ Player loads as usual, with a
    // Jay block appended after the samples - the Play tab settings plus what the blob format cannot
    // hold (round robins, BPM layers, sample names, tempo loop). loadBlob() reads the block back and
    // then puts every tempo of the patch into one instrument.
    bool exportBlob (const Instrument&, const juce::File& frbFile, const juce::String& accessCode, juce::String& error,
                     const juce::ValueTree& samplerSettings = {}, const juce::String& name = {});   // name: default inst.name
    bool isJayPatch (const juce::File& frb);

    // ---- Keeping it inside the DAW project ---------------------------------
    // Captures are stored whole (FLAC); SFZ and blob instruments only by path.
    juce::ValueTree toValueTree (const Instrument&);
    std::shared_ptr<Instrument> fromValueTree (const juce::ValueTree&,
                                               std::function<void (const juce::String&, const juce::String&)> globalOpcode,
                                               const juce::String& blobCode);
}
