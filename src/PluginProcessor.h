// Jay - capture sampler VSTi (Fanan)
//   Capture tab: 8 hosted VSTi slots. Every unmuted slot plays live and is
//                captured together, offline, into one instrument.
//   Play tab:    the SFZ Player engine playing that instrument (or any SFZ / .frb).
#pragma once

#include <JuceHeader.h>
#include "HostSlots.h"
#include "CaptureEngine.h"
#include "SamplerEngine.h"
#include "Instrument.h"
#include "Registration.h"
#include "MidiLink.h"
#include <map>

class JayProcessor final : public juce::AudioProcessor,
                           public juce::ChangeBroadcaster
{
public:
    JayProcessor();
    ~JayProcessor() override;

    // ---- AudioProcessor ------------------------------------------------------
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }

    const juce::String getName() const override         { return "Jay"; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 2.0; }

    // The DAW's preset list, hidden: one program, always there, that IS the project's state. Jay's
    // own patches and capture presets are its real presets; this one only gives the host a program
    // to hang the project's state on (some hosts save, recall or show nothing without one), and
    // choosing it changes nothing. Its state is the whole of Jay, the same as the project's.
    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return "Jay"; }
    void changeProgramName (int, const juce::String&) override {}
    void getCurrentProgramStateInformation (juce::MemoryBlock& d) override   { getStateInformation (d); }
    void setCurrentProgramStateInformation (const void* d, int n) override   { setStateInformation (d, n); }

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- MIDI LINK (MidiLink.h) ---------------------------------------------------
    jay::link::Map& links()                             { return linkMap; }
    jay::link::Learnable learnable (const juce::String& name) const;
    void* paramByName (const juce::String& name) const  { return learnable (name).ptr; }
    juce::String nameOfParam (const void* ptr) const;   // the name MIDI LINK knows a parameter by

    // ---- Jay -----------------------------------------------------------------
    static constexpr const char* blobAccessCode = "111222";   // same as the SFZ Player

    // The open tab decides what is heard: Capture = the synths live, Play = the sampler.
    enum Monitor { monitorSynths = 0, monitorSampler = 1 };
    std::atomic<int> monitor { monitorSynths };
    int editorTab = 0;                                        // 0 capture, 1 play
    void setTab (int t)  { editorTab = juce::jlimit (0, 1, t); monitor.store (editorTab == 0 ? monitorSynths : monitorSampler); }

    jay::SlotRack rack;
    jay::CaptureEngine capture { rack };
    jay::SamplerEngine sampler;
    jay::CaptureSettings captureSettings;
    juce::MidiKeyboardState keyboardState;              // the on-screen keyboard

    double getHostBpm() const                           { return hostBpm.load(); }

    // Message thread
    bool startCapture (juce::String& error);
    void loadSfzAsync (const juce::File&);
    void loadBlobAsync (const juce::File&, int preset);   // a patch also brings its Play tab settings
    void clearInstrument();
    bool exportSfz (const juce::File&, juce::String& error);
    bool exportBlob (const juce::File&, juce::String& error);   // the instrument + Play tab settings
    bool savePatch (const juce::File&, juce::String& error);    // exportBlob, and it becomes the patch file
    juce::ValueTree samplerSettingsTree() const;

    // The patch (.frb) the instrument is saved to: Save Patch overwrites it. Empty = not saved yet,
    // or a multi-preset blob from elsewhere (Save Patch then asks for a name).
    juce::File patchFile;

    bool isLoading() const                              { return loading.load(); }
    juce::String getStatus() const;
    void setStatus (const juce::String&);

    std::function<void()> onCaptureFinished;            // the editor shows the Play tab
    juce::File lastSavedBlob;                           // the last capture written to the samples folder

private:
    std::atomic<double> hostBpm { 120.0 };
    jay::link::Map linkMap;
    std::map<juce::String, jay::link::Learnable> learnables;
    juce::MidiBuffer linkScratch;

    // Audio thread: the engine that was heard last block. On a tab switch it plays one more block
    // with every note cut, faded to nothing, and is then silent (the synths run on unheard for a
    // second so their releases finish instead of waiting for the next visit).
    int heard = monitorSynths;
    int synthDrain = 0;
    juce::AudioBuffer<float> fadeBuf;
    juce::MidiBuffer noMidi;
    void switchHeard (int now, juce::AudioBuffer<float>&);
    std::atomic<bool> loading { false };
    juce::ThreadPool worker { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("Jay loader") };
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    juce::CriticalSection statusLock;
    juce::String status;

    // The current instrument as it is stored in the project (FLAC for captures),
    // encoded in the background once per instrument.
    juce::CriticalSection stateLock;
    juce::ValueTree instrumentState;
    const jay::Instrument* instrumentStateFor = nullptr;

    void install (std::shared_ptr<jay::Instrument>, bool freshParams, const juce::String& message);
    void encodeInstrumentState (jay::InstrumentPtr);
    void applyLoopSync (const jay::Instrument&);
    void runOnWorker (std::function<void()>);
    void onMessageThread (std::function<void()>);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JayProcessor)
};
