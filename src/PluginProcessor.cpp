// Jay - processor
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Version.h"

JayProcessor::JayProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    jay::Registration::get();   // reads the license file here, never on the audio thread

    // MIDI LINK: every parameter it can move, and the rig's map (a project's own replaces it)
    sampler.params.forEachLearnable ([this] (const juce::String& n, void* p, int t) { learnables[n] = { n, p, t }; });
    linkMap.resolve = [this] (const juce::String& n) { return learnable (n); };
    linkMap.load (jay::link::mapFile());
    linkMap.onChanged = [this] { linkMap.save (jay::link::mapFile()); };
    linkScratch.ensureSize (8192);
    if (jay::isDemo())          // the demo starts with as many keys as it can capture, spread out
        captureSettings.setKeys ({ 36, 45, 53, 60, 67, 74, 81, 89 });

    capture.onFinished = [this] (std::shared_ptr<jay::Instrument> inst, const juce::String& message)
    {
        if (inst == nullptr) { setStatus (message); return; }

        install (inst, true, message);
        setTab (1);
        if (captureSettings.unloadAfter) rack.unloadAll();
        if (onCaptureFinished) onCaptureFinished();

        // Keep a copy in the samples folder, as a patch with the Play tab settings
        if (captureSettings.saveToFolder)
        {
            const auto file = jay::uniqueFileIn (jay::samplesFolder(), inst->name, ".frb");
            const auto settings = samplerSettingsTree();
            runOnWorker ([this, inst, file, message, settings]
            {
                juce::String error;
                const bool ok = jay::exportBlob (*inst, file, blobAccessCode, error, settings, file.getFileNameWithoutExtension());

                onMessageThread ([this, ok, file, error, message, inst]
                {
                    lastSavedBlob = ok ? file : juce::File();
                    if (ok && sampler.getInstrument().get() == inst.get()) patchFile = file;
                    setStatus (ok ? message + "  -  saved " + file.getFileName()
                                  : message + "  -  not saved: " + error);
                });
            });
        }
    };
}

JayProcessor::~JayProcessor()
{
    alive.reset();
    capture.onFinished = nullptr;
    capture.cancelAndWait();
    worker.removeAllJobs (true, 20000);
    rack.closeAllEditors();
}

// =============================================================================
// Audio
// =============================================================================
void JayProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    rack.prepare (sampleRate, samplesPerBlock);
    sampler.prepare (sampleRate, samplesPerBlock);
    fadeBuf.setSize (2, juce::jmax (samplesPerBlock, 4096), false, true, false);
    noMidi.ensureSize (256);
    linkScratch.ensureSize (8192);
    heard = monitor.load();
    synthDrain = 0;
}

void JayProcessor::releaseResources()
{
    rack.release();
}

bool JayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void JayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
            if (auto bpm = pos->getBpm())
                hostBpm.store (*bpm);

    linkMap.process (midi, linkScratch);        // MIDI LINK: a linked controller moves its control and plays nothing
    keyboardState.processNextMidiBuffer (midi, 0, buffer.getNumSamples(), true);

    const int now = monitor.load();
    if (now != heard) switchHeard (now, buffer);
    else if (synthDrain > 0 && now != monitorSynths && buffer.getNumSamples() <= fadeBuf.getNumSamples())
    {
        // The synths finish their releases unheard
        juce::AudioBuffer<float> view (fadeBuf.getArrayOfWritePointers(), 2, buffer.getNumSamples());
        view.clear();
        rack.process (view, noMidi, getPlayHead());
        synthDrain -= buffer.getNumSamples();
    }

    if (now == monitorSynths)
        rack.process (buffer, midi, getPlayHead());
    else
        sampler.process (buffer, midi, getPlayHead());

    midi.clear();
}

void JayProcessor::switchHeard (int now, juce::AudioBuffer<float>& buffer)
{
    // The engine heard until now: its last block, every note cut at once, faded out under the new
    // one. The MIDI of this block already belongs to the new engine.
    const int n = buffer.getNumSamples();
    const bool fade = n <= fadeBuf.getNumSamples();
    juce::AudioBuffer<float> view (fadeBuf.getArrayOfWritePointers(), 2, fade ? n : 0);
    view.clear();

    if (heard == monitorSynths)
    {
        rack.killNotes();
        if (fade) rack.process (view, noMidi, getPlayHead());
        synthDrain = (int) (getSampleRate() > 0 ? getSampleRate() : 44100.0);
    }
    else
    {
        if (fade) sampler.process (view, noMidi, getPlayHead());
        sampler.silence();
        synthDrain = 0;
    }

    if (fade)
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            buffer.addFromWithRamp (c, 0, view.getReadPointer (juce::jmin (c, 1)), n, 1.0f, 0.0f);

    heard = now;
}

juce::AudioProcessorEditor* JayProcessor::createEditor()
{
    return new JayEditor (*this);
}

// =============================================================================
// Status
// =============================================================================
juce::String JayProcessor::getStatus() const
{
    const juce::ScopedLock l (statusLock);
    return status;
}

void JayProcessor::setStatus (const juce::String& s)
{
    {
        const juce::ScopedLock l (statusLock);
        status = s;
    }
    onMessageThread ([this] { sendChangeMessage(); });
}

void JayProcessor::runOnWorker (std::function<void()> fn)
{
    worker.addJob ([fn] { fn(); });
}

void JayProcessor::onMessageThread (std::function<void()> fn)
{
    if (juce::MessageManager::existsAndIsCurrentThread()) { fn(); return; }
    juce::MessageManager::callAsync ([fn, a = std::weak_ptr<bool> (alive)] { if (! a.expired()) fn(); });
}

// =============================================================================
// Instruments
// =============================================================================
void JayProcessor::applyLoopSync (const jay::Instrument& inst)
{
    sampler.params.loopSyncEnabled.store (inst.tempoLoop);
    if (inst.tempoLoop)
    {
        sampler.params.loopSyncOrigBPM.store (inst.loopBpm);
        sampler.params.loopSyncBars.store (inst.loopBars);
        sampler.params.loopSyncToHost.store (true);
    }
}

void JayProcessor::install (std::shared_ptr<jay::Instrument> inst, bool freshParams, const juce::String& message)
{
    // Message thread
    if (freshParams && inst != nullptr && inst->source == jay::Instrument::Source::capture)
    {
        sampler.params.resetToDefaults();
        sampler.params.ampAttack.store (1.0f);   // the capture already holds the synth's attack
        applyLoopSync (*inst);
    }

    patchFile = juce::File();   // a new instrument is not saved anywhere yet
    jay::InstrumentPtr shared = inst;
    sampler.setInstrument (shared);
    if (shared != nullptr) encodeInstrumentState (shared);
    else
    {
        const juce::ScopedLock l (stateLock);
        instrumentState = {};
        instrumentStateFor = nullptr;
    }
    setStatus (message);
}

void JayProcessor::encodeInstrumentState (jay::InstrumentPtr inst)
{
    runOnWorker ([this, inst]
    {
        auto vt = jay::toValueTree (*inst);
        const juce::ScopedLock l (stateLock);
        if (sampler.getInstrument() == inst)
        {
            instrumentState = vt;
            instrumentStateFor = inst.get();
        }
    });
}

bool JayProcessor::startCapture (juce::String& error)
{
    // the demo: up to 8 keys, notes in seconds
    if (jay::isDemo())
    {
        const auto& s = captureSettings;
        if ((int) s.keys.size() > jay::demoMaxKeys)
        {
            error = "The demo captures up to " + juce::String (jay::demoMaxKeys) + " keys (this has " + juce::String ((int) s.keys.size())
                  + "). Remove some keys, or register Jay to capture as many as you like.";
            return false;
        }
        bool bars = s.durationInBars;
        for (auto& [k, o] : s.overrides) bars = bars || (s.keys.count (k) > 0 && o.customDur && o.durInBars);
        if (bars)
        {
            error = "Notes in bars (tempo loops) need a registered Jay. Set the note length in seconds, or register.";
            return false;
        }
    }
    if (! capture.start (captureSettings, hostBpm.load(), error)) return false;
    setStatus ("Capturing...");
    return true;
}

void JayProcessor::loadSfzAsync (const juce::File& file)
{
    if (loading.exchange (true)) return;
    setStatus ("Loading " + file.getFileName() + "...");
    runOnWorker ([this, file]
    {
        juce::String error;
        sampler.params.resetToDefaults();
        auto inst = jay::loadSfz (file, [this] (const juce::String& k, const juce::String& v) { sampler.params.applySfzOpcode (k, v); }, error);
        onMessageThread ([this, inst, error, file]
        {
            loading.store (false);
            if (inst == nullptr) { setStatus ("SFZ load failed: " + error); return; }
            sampler.params.loopSyncEnabled.store (false);
            install (inst, false, error.isNotEmpty() ? file.getFileName() + " loaded - " + error : file.getFileName() + " loaded");
            setTab (1);
        });
    });
}

void JayProcessor::loadBlobAsync (const juce::File& file, int preset)
{
    if (loading.exchange (true)) return;
    setStatus ("Loading " + file.getFileName() + "...");
    runOnWorker ([this, file, preset]
    {
        juce::String error;
        auto inst = jay::loadBlob (file, preset, blobAccessCode, error);
        onMessageThread ([this, inst, error, file]
        {
            loading.store (false);
            if (inst == nullptr) { setStatus ("Patch load failed: " + error); return; }
            if (inst->samplerSettings.isValid()) sampler.params.load (inst->samplerSettings);   // a Jay patch
            else                                 sampler.params.loopSyncEnabled.store (false);
            install (inst, false, inst->name + " loaded from " + file.getFileName());
            // Save Patch may overwrite it - unless it is a blob holding other presets Jay did not load
            if (inst->samplerSettings.isValid() || inst->blobPresets.size() <= 1) patchFile = file;
            setTab (1);
        });
    });
}

void JayProcessor::clearInstrument()
{
    install (nullptr, false, "Instrument cleared");
}

bool JayProcessor::exportSfz (const juce::File& file, juce::String& error)
{
    auto inst = sampler.getInstrument();
    if (inst == nullptr) { error = "Nothing to export - capture or load an instrument first."; return false; }
    return jay::exportSfz (*inst, file, sampler.params.sfzGlobalSection(), error);
}

bool JayProcessor::exportBlob (const juce::File& file, juce::String& error)
{
    auto inst = sampler.getInstrument();
    if (inst == nullptr) { error = "Nothing to export - capture or load an instrument first."; return false; }
    // A patch is named after its file
    return jay::exportBlob (*inst, file, blobAccessCode, error, samplerSettingsTree(), file.getFileNameWithoutExtension());
}

bool JayProcessor::savePatch (const juce::File& file, juce::String& error)
{
    const auto f = file.withFileExtension ("frb");
    if (! exportBlob (f, error)) return false;
    patchFile = f;
    return true;
}

juce::ValueTree JayProcessor::samplerSettingsTree() const
{
    juce::ValueTree vt ("SamplerParams");
    sampler.params.save (vt);
    return vt;
}

// =============================================================================
// State
// =============================================================================
void JayProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree vt ("JayState");
    vt.setProperty ("version", JAY_VERSION, nullptr);

    vt.setProperty ("tab", editorTab, nullptr);
    vt.setProperty ("patchFile", patchFile.getFullPathName(), nullptr);
    vt.appendChild (captureSettings.save(), nullptr);

    juce::ValueTree params ("SamplerParams");
    sampler.params.save (params);
    vt.appendChild (params, nullptr);

    vt.appendChild (rack.save(), nullptr);

    if (auto inst = sampler.getInstrument())
    {
        juce::ValueTree it;
        {
            const juce::ScopedLock l (stateLock);
            if (instrumentStateFor == inst.get()) it = instrumentState;
        }
        if (! it.isValid()) it = jay::toValueTree (*inst);   // not encoded yet
        vt.appendChild (it.createCopy(), nullptr);
    }

    if (auto x = linkMap.toXml())
        vt.setProperty ("midiLinks", x->toString (juce::XmlElement::TextFormat().singleLine()), nullptr);

    juce::MemoryOutputStream out (dest, false);
    vt.writeToStream (out);
}

void JayProcessor::setStateInformation (const void* data, int size)
{
    auto vt = juce::ValueTree::readFromData (data, (size_t) size);
    if (! vt.hasType ("JayState")) return;

    capture.cancelAndWait();

    setTab ((int) vt.getProperty ("tab", 0));
    if (vt.hasProperty ("midiLinks"))          // a project from before MIDI LINK keeps the rig's map
        if (auto x = juce::parseXML (vt.getProperty ("midiLinks").toString()))
            onMessageThread ([this, xml = std::shared_ptr<juce::XmlElement> (std::move (x))] { linkMap.fromXml (*xml, false); });   // the rig's file stays as it is
    captureSettings.load (vt.getChildWithName ("Capture"));
    sampler.params.load (vt.getChildWithName ("SamplerParams"));

    const auto slots = vt.getChildWithName ("Slots").createCopy();
    onMessageThread ([this, slots] { rack.restore (slots); });

    const auto instTree = vt.getChildWithName ("Instrument").createCopy();
    const auto patchPath = vt.getProperty ("patchFile").toString();
    if (! instTree.isValid())
    {
        onMessageThread ([this] { install (nullptr, false, {}); });
        return;
    }

    loading.store (true);
    runOnWorker ([this, instTree, patchPath]
    {
        // Params come from the project, so SFZ opcodes are not applied again
        std::shared_ptr<jay::Instrument> inst = jay::fromValueTree (instTree, nullptr, blobAccessCode);
        onMessageThread ([this, inst, instTree, patchPath]
        {
            loading.store (false);
            if (inst == nullptr)
            {
                setStatus ("The project's instrument could not be restored (" + instTree.getProperty ("file").toString() + ")");
                return;
            }
            jay::InstrumentPtr shared = inst;
            sampler.setInstrument (shared);
            patchFile = patchPath.isNotEmpty() ? juce::File (patchPath) : juce::File();
            {
                const juce::ScopedLock l (stateLock);
                instrumentState = instTree;     // already encoded: keep it as it is
                instrumentStateFor = shared.get();
            }
            setStatus (inst->name + " restored");
        });
    });
}

jay::link::Learnable JayProcessor::learnable (const juce::String& name) const
{
    const auto it = learnables.find (name);
    return it != learnables.end() ? it->second : jay::link::Learnable();
}

juce::String JayProcessor::nameOfParam (const void* ptr) const
{
    for (auto& [n, l] : learnables)
        if (l.ptr == ptr) return n;
    return {};
}

// =============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new JayProcessor();
}
