// Jay - the 8 hosted instrument slots of the Capture tab.
// Plugins are loaded straight from their file (VST3, VST 2 when the SDK is
// built in) - there is no scanning; loading the right file is up to the user.
// Every unmuted slot plays live from the DAW's MIDI and is captured together
// into one instrument.
#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>

namespace jay
{
    juce::AudioPluginFormatManager& pluginFormats();
    juce::String pluginFilePatterns();
    juce::File   defaultPluginFolder();

    struct HostSlot
    {
        std::unique_ptr<juce::AudioPluginInstance> plugin;   // swapped only under 'lock'
        juce::PluginDescription description;
        juce::File file;
        juce::String name;

        std::atomic<bool>  muted { false };
        std::atomic<float> gain { 1.0f };                    // linear
        std::atomic<bool>  loading { false };
        std::atomic<bool>  sendNotesOff { false };           // after unmuting / capture

        juce::CriticalSection lock;                          // audio thread: try-lock only
        juce::AudioBuffer<float> scratch;
        juce::MidiBuffer midiScratch;
        juce::AudioPlayHead* lastHead = nullptr;

        bool isLoaded() const { return plugin != nullptr; }
        int  latency() const  { return plugin != nullptr ? plugin->getLatencySamples() : 0; }
    };

    class SlotRack
    {
    public:
        static constexpr int numSlots = 8;

        SlotRack();
        ~SlotRack();

        HostSlot& slot (int i)             { return *slots[(size_t) i]; }
        const HostSlot& slot (int i) const { return *slots[(size_t) i]; }
        int  numLoaded() const;
        int  numAudible() const;           // loaded and not muted
        juce::String audibleNames() const; // "Serum 2 + Nexus"

        // ---- Audio --------------------------------------------------------
        void prepare (double sampleRate, int maxBlock);
        void release();
        void process (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi, juce::AudioPlayHead* hostHead);
        // Audio thread: the next process() ends every note in every slot (the notes still held,
        // sustain off, all notes off, all sound off on all 16 channels)
        void killNotes() { killRequested.store (true); }

        // ---- Message thread -----------------------------------------------
        void loadAsync (int index, const juce::File& file, std::function<void (const juce::String& error)> done);
        void unload (int index);
        void unloadAll();
        void setMuted (int index, bool m);

        void showEditor (int index, juce::Component* near);
        void closeEditor (int index);
        juce::Component* editorWindow (int index) const;   // the open window of a slot, or nullptr
        void closeAllEditors();

        juce::ValueTree save() const;
        void restore (const juce::ValueTree&);   // creates plugins synchronously (message thread)

        // Capture uses these to take the slots away from the live audio
        void setCaptureActive (bool b) { captureActive.store (b); }
        bool isCaptureActive() const   { return captureActive.load(); }
        double getSampleRate() const   { return sampleRate; }
        int    getMaxBlock() const     { return maxBlock; }
        void   prepareSlotBuffers (HostSlot&) const;

        std::function<void()> onChange;   // message thread: a slot was loaded / unloaded

    private:
        class EditorWindow;

        std::array<std::unique_ptr<HostSlot>, numSlots> slots;
        std::map<int, std::unique_ptr<EditorWindow>> windows;
        std::atomic<bool> captureActive { false };
        std::atomic<bool> killRequested { false };
        std::array<std::array<bool, 128>, 16> held {};      // notes sent to the slots and not yet released
        void addKill (juce::MidiBuffer&) const;
        double sampleRate = 44100.0;
        int maxBlock = 512;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);

        void install (int index, std::unique_ptr<juce::AudioPluginInstance>, const juce::PluginDescription&, const juce::File&);
        void preparePlugin (juce::AudioPluginInstance&) const;
        void changed() { if (onChange) onChange(); }
    };
}
