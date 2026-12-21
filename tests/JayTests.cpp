// Jay - smoke tests (console). Not part of the plugin.
//   JayTests <path to Jay.vst3> <path to a VSTi to capture> <temp folder>
// 1. Jay.vst3 loads through JUCE's VST3 host (as a DAW would), processes, opens its editor, saves/restores state.
// 2. Jay's own processor captures the VSTi (offline), plays the result, exports .frb / SFZ, reloads them,
//    and round-trips the DAW project state.
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Instrument.h"
#include "PluginEditor.h"
#include "SamplingKeyboard.h"
#include "BlobReader.h"
#include <array>
#include <cmath>
#include <clap/clap.h>

static int failures = 0;
#define CHECK(cond, what) do { if (cond) std::cout << "  ok   " << what << "\n"; \
                               else { std::cout << "  FAIL " << what << "\n"; ++failures; } } while (0)

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

static int ManualTextLength (juce::Component& c)
{
    if (auto* te = dynamic_cast<juce::TextEditor*> (&c)) return te->getTotalNumChars();
    int n = 0;
    for (auto* child : c.getChildren()) n = juce::jmax (n, ManualTextLength (*child));
    return n;
}

static float renderNote (JayProcessor& p, int note, int vel, int blocks)
{
    juce::AudioBuffer<float> buf (2, 512);
    float peak = 0.0f;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) vel), 0);
        if (b == blocks - 1) midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        p.processBlock (buf, midi);
        peak = juce::jmax (peak, buf.getMagnitude (0, 0, 512), buf.getMagnitude (1, 0, 512));
    }
    return peak;
}

static void testVst3Load (const juce::File& jayVst3)
{
    std::cout << "\n[1] Jay.vst3 through the VST3 host\n";
    juce::AudioPluginFormatManager fm;
    juce::addDefaultFormatsToManager (fm);
    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* f : fm.getFormats())
        if (f->fileMightContainThisPluginType (jayVst3.getFullPathName()))
            f->findAllTypesForFile (found, jayVst3.getFullPathName());
    CHECK (found.size() == 1, "one plugin type found in Jay.vst3");
    if (found.isEmpty()) return;
    CHECK (found[0]->isInstrument, "Jay is an instrument");
    CHECK (found[0]->name == "Jay", "named Jay (got " + found[0]->name.toStdString() + ")");

    juce::String err;
    auto inst = fm.createPluginInstance (*found[0], 48000.0, 512, err);
    CHECK (inst != nullptr, "instantiates " + err.toStdString());
    if (inst == nullptr) return;

    inst->prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buf (juce::jmax (2, inst->getTotalNumOutputChannels()), 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    for (int i = 0; i < 20; ++i) { inst->processBlock (buf, midi); midi.clear(); }
    CHECK (true, "processes 20 blocks");

    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (inst->createEditorAndMakeActive());
        CHECK (ed != nullptr, "editor opens (" + juce::String (ed ? ed->getWidth() : 0).toStdString() + "x"
                              + juce::String (ed ? ed->getHeight() : 0).toStdString() + ")");
        pump (300);
        if (ed != nullptr) inst->editorBeingDeleted (ed.get());
    }

    juce::MemoryBlock state;
    inst->getStateInformation (state);
    CHECK (state.getSize() > 0, "saves state (" + std::to_string (state.getSize()) + " bytes)");
    inst->setStateInformation (state.getData(), (int) state.getSize());
    pump (300);
    CHECK (true, "restores state");
    inst->releaseResources();
}

//==============================================================================
//  Jay.clap through CLAP's own C interface (JUCE 9 hosts no CLAP), as a CLAP DAW sees it
//==============================================================================
namespace clapt
{
    struct Host
    {
        clap_host host {};
        bool wantsCallback = false;
        Host()
        {
            host.clap_version = CLAP_VERSION;
            host.host_data = this;
            host.name = "JayTests"; host.vendor = "Fanan"; host.url = ""; host.version = "1.0";
            host.get_extension = [] (const clap_host*, const char*) -> const void* { return nullptr; };
            host.request_restart = [] (const clap_host*) {};
            host.request_process = [] (const clap_host*) {};
            host.request_callback = [] (const clap_host* h) { static_cast<Host*> (h->host_data)->wantsCallback = true; };
        }
    };

    struct InEvents
    {
        std::vector<clap_event_note> notes;
        clap_input_events list {};
        InEvents()
        {
            list.ctx = this;
            list.size = [] (const clap_input_events* l) -> uint32_t { return (uint32_t) static_cast<InEvents*> (l->ctx)->notes.size(); };
            list.get  = [] (const clap_input_events* l, uint32_t i) -> const clap_event_header_t* { return &static_cast<InEvents*> (l->ctx)->notes[i].header; };
        }
    };

    struct ReadStream
    {
        const juce::MemoryBlock& data; size_t at = 0; clap_istream stream {};
        explicit ReadStream (const juce::MemoryBlock& d) : data (d)
        {
            stream.ctx = this;
            stream.read = [] (const clap_istream* s, void* buffer, uint64_t size) -> int64_t
            {
                auto* r = static_cast<ReadStream*> (s->ctx);
                const auto n = (size_t) std::min<uint64_t> (size, r->data.getSize() - r->at);
                std::memcpy (buffer, static_cast<const char*> (r->data.getData()) + r->at, n);
                r->at += n;
                return (int64_t) n;
            };
        }
    };

    struct WriteStream
    {
        juce::MemoryBlock data; clap_ostream stream {};
        WriteStream()
        {
            stream.ctx = this;
            stream.write = [] (const clap_ostream* s, const void* buffer, uint64_t size) -> int64_t
            { static_cast<WriteStream*> (s->ctx)->data.append (buffer, (size_t) size); return (int64_t) size; };
        }
    };
}

static void testClapLoad (const juce::File& jayClap)
{
    std::cout << "\n[1b] Jay.clap through CLAP's own interface\n";
    if (! jayClap.existsAsFile()) { CHECK (false, "Jay.clap is there (" + jayClap.getFullPathName().toStdString() + ")"); return; }

    juce::DynamicLibrary lib;
    CHECK (lib.open (jayClap.getFullPathName()), "the library opens");
    auto* entry = static_cast<const clap_plugin_entry*> (lib.getFunction ("clap_entry"));
    CHECK (entry != nullptr, "it exports clap_entry");
    if (entry == nullptr) return;

    CHECK (entry->init (jayClap.getFullPathName().toRawUTF8()), "clap_entry init");
    auto* factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    CHECK (factory != nullptr && factory->get_plugin_count (factory) == 1, "one plugin in its factory");
    if (factory == nullptr) { entry->deinit(); return; }

    const auto* desc = factory->get_plugin_descriptor (factory, 0);
    bool instrument = false;
    juce::StringArray features;
    for (const char* const* f = desc->features; f != nullptr && *f != nullptr; ++f)
    {
        features.add (*f);
        instrument |= juce::String (*f) == CLAP_PLUGIN_FEATURE_INSTRUMENT;
    }
    CHECK (juce::String (desc->id) == "com.fanan.jay" && juce::String (desc->name) == "Jay" && instrument,
           "it is com.fanan.jay, named Jay, an instrument (" + features.joinIntoString (" ").toStdString()
           + ", version " + std::string (desc->version) + ")");

    clapt::Host ch;
    const auto* p = factory->create_plugin (factory, &ch.host, desc->id);
    CHECK (p != nullptr && p->init (p), "it opens");
    if (p == nullptr) { entry->deinit(); return; }

    auto* ports = static_cast<const clap_plugin_audio_ports*> (p->get_extension (p, CLAP_EXT_AUDIO_PORTS));
    clap_audio_port_info out {};
    CHECK (ports != nullptr && ports->count (p, false) >= 1 && ports->get (p, 0, false, &out) && out.channel_count == 2,
           "a stereo output port");
    auto* notePorts = static_cast<const clap_plugin_note_ports*> (p->get_extension (p, CLAP_EXT_NOTE_PORTS));
    CHECK (notePorts != nullptr && notePorts->count (p, true) >= 1, "a note input port (it takes MIDI)");
    auto* gui = static_cast<const clap_plugin_gui*> (p->get_extension (p, CLAP_EXT_GUI));
   #if JUCE_WINDOWS
    CHECK (gui != nullptr && gui->is_api_supported (p, CLAP_WINDOW_API_WIN32, false), "it has a window (CLAP gui, win32)");
   #else
    CHECK (gui != nullptr, "it has a window (CLAP gui)");
   #endif

    CHECK (p->activate (p, 48000.0, 32, 512), "activates at 48 kHz");
    CHECK (p->start_processing (p), "starts processing");

    juce::AudioBuffer<float> buf (2, 512);
    bool finite = true;
    for (int b = 0; b < 40; ++b)
    {
        clapt::InEvents in;
        if (b == 0 || b == 30)
        {
            clap_event_note e {};
            e.header.size = sizeof (e);
            e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
            e.header.type = b == 0 ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF;
            e.note_id = -1; e.port_index = 0; e.channel = 0; e.key = 60; e.velocity = b == 0 ? 0.8 : 0.0;
            in.notes.push_back (e);
        }
        clap_output_events outEvents {};
        outEvents.try_push = [] (const clap_output_events*, const clap_event_header_t*) { return true; };
        float* chans[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
        clap_audio_buffer outBuf {};
        outBuf.data32 = chans;
        outBuf.channel_count = 2;
        clap_process proc {};
        proc.steady_time = -1;
        proc.frames_count = 512;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &in.list;
        proc.out_events = &outEvents;
        p->process (p, &proc);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i) finite &= std::isfinite (buf.getSample (c, i));
        if (ch.wantsCallback) { ch.wantsCallback = false; p->on_main_thread (p); }
    }
    CHECK (finite, "plays 40 blocks with a note, every sample a number");
    p->stop_processing (p);

    auto* stateExt = static_cast<const clap_plugin_state*> (p->get_extension (p, CLAP_EXT_STATE));
    CHECK (stateExt != nullptr, "it has the state extension");
    if (stateExt != nullptr)
    {
        clapt::WriteStream first;
        CHECK (stateExt->save (p, &first.stream) && first.data.getSize() > 0,
               "the state saves (" + std::to_string (first.data.getSize()) + " bytes)");
        const auto* copy = factory->create_plugin (factory, &ch.host, desc->id);
        CHECK (copy != nullptr && copy->init (copy), "a second copy opens");
        if (copy != nullptr)
        {
            auto* copyState = static_cast<const clap_plugin_state*> (copy->get_extension (copy, CLAP_EXT_STATE));
            clapt::ReadStream rs (first.data);
            CHECK (copyState != nullptr && copyState->load (copy, &rs.stream), "the state loads in it");
            pump (300);
            clapt::WriteStream second;
            if (copyState != nullptr) copyState->save (copy, &second.stream);
            CHECK (second.data.getSize() > 0 && second.data.getSize() == first.data.getSize(),
                   "the second copy saves it back (" + std::to_string (second.data.getSize()) + " bytes)");
            copy->destroy (copy);
        }
    }

    p->deactivate (p);
    p->destroy (p);
    pump (300);
    entry->deinit();
    CHECK (true, "closes and unloads");
}

static void testCapture (const juce::File& synth, const juce::File& temp)
{
    std::cout << "\n[2] Capture " << synth.getFileName() << " inside Jay\n";
    auto p = std::make_unique<JayProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, 512);
    p->prepareToPlay (48000.0, 512);

    bool loaded = false;
    juce::String loadError;
    p->rack.loadAsync (0, synth, [&] (const juce::String& e) { loaded = true; loadError = e; });
    for (int i = 0; i < 300 && ! loaded; ++i) pump (100);
    CHECK (loaded && loadError.isEmpty(), "slot 1 loads the synth " + loadError.toStdString());
    if (! p->rack.slot (0).isLoaded()) return;
    std::cout << "       (" << p->rack.slot (0).name << ", latency " << p->rack.slot (0).latency() << ")\n";

    p->setTab (0);
    const float livePeak = renderNote (*p, 60, 110, 60);
    CHECK (livePeak > 0.001f, "the synth plays live through Jay (peak " + std::to_string (livePeak) + ")");

    // The synth's window, opened from a button at the very top of the screen, must sit fully
    // on the screen with its title bar visible so it can be dragged
    if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        const auto area = display->userBounds.toNearestInt();
        juce::Component button;
        button.setBounds (area.getX() + 20, area.getY() + 2, 120, 30);
        button.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        button.setVisible (true);
        p->rack.showEditor (0, &button);
        pump (1500);   // the synth may resize its own window after opening
        if (auto* w = p->rack.editorWindow (0))
        {
            juce::BorderSize<int> frame;
            if (auto* peer = w->getPeer())
                if (auto f = peer->getFrameSizeIfPresent()) frame = *f;
            const auto outer = frame.addedTo (w->getScreenBounds());
            std::cout << "       window " << outer.toString() << " (frame top " << frame.getTop() << ") on screen " << area.toString() << "\n";
            CHECK (outer.getY() >= area.getY() && outer.getX() >= area.getX() && frame.getTop() > 0,
                   "the synth window's title bar is on the screen");
            CHECK (outer.getHeight() > area.getHeight() || outer.getBottom() <= area.getBottom(), "the synth window fits on the screen");
            CHECK (w->isOnDesktop() && w->isVisible() && w->isAlwaysOnTop(), "the synth window floats on its own");
        }
        else CHECK (false, "the synth window opens");
        p->rack.closeEditor (0);
        pump (200);
        button.removeFromDesktop();
    }

    auto& s = p->captureSettings;
    bool finished = false;
    p->onCaptureFinished = [&] { finished = true; };
    juce::String err;

    // Runs a capture to the end while the live audio keeps going (as in a DAW)
    auto runCapture = [&] (const std::string& what, double& secs) -> bool
    {
        finished = false;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        if (! p->startCapture (err)) { CHECK (false, what + " starts: " + err.toStdString()); return false; }
        for (int i = 0; i < 2400 && ! finished && p->capture.running(); ++i)
        {
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            p->processBlock (buf, midi);
            pump (25);
        }
        for (int i = 0; i < 40 && ! finished; ++i) pump (25);
        secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        CHECK (finished, what + " finishes (" + std::to_string (secs) + " s: " + p->getStatus().toStdString() + ")");
        return finished;
    };

    // Use a scratch samples folder; put the user's choice back at the end
    const auto folderSetting = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                   .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("samples folder.txt");
    const bool hadSetting = folderSetting.existsAsFile();
    const auto oldSetting = hadSetting ? folderSetting.loadFileAsString() : juce::String();
    const auto samples = temp.getChildFile ("samples");
    samples.deleteRecursively();
    jay::setSamplesFolder (samples);

    // ---- 1. Keys from the keyboard, 2 velocity layers, auto loop ---------------------
    s.name = "Test Capture";
    s.setKeys ({ 48, 60, 72 });
    s.velocityLayers = 2;
    s.roundRobins = 1;
    s.holdSec = 0.6f; s.maxTailSec = 1.5f;
    s.useHostTempo = false; s.bpm = 120.0f;
    s.autoLoop = true;
    s.speed = jay::CaptureSettings::turbo;

    double secs = 0;
    runCapture ("capture 1 (3 keys x 2 vel)", secs);
    auto inst = p->sampler.getInstrument();
    CHECK (inst != nullptr, "an instrument is installed");
    if (inst == nullptr) return;
    CHECK (inst->zones.size() == 6, "6 zones (3 keys x 2 velocities), got " + std::to_string (inst->zones.size()));
    float maxPeak = 0.0f; int looped = 0;
    for (auto& z : inst->zones)
    {
        maxPeak = juce::jmax (maxPeak, z.audio.getMagnitude (0, 0, z.audio.getNumSamples()));
        if (z.loop) ++looped;
    }
    CHECK (std::abs (maxPeak - juce::Decibels::decibelsToGain (-1.0f)) < 0.02f, "normalised to -1 dB (peak " + std::to_string (maxPeak) + ")");
    std::cout << "       " << inst->describe() << ", " << looped << " looped\n";
    {
        // Sampler Arena's zones: up to 3 keys below each sample
        std::map<int, std::pair<int, int>> ranges;
        for (auto& z : inst->zones) ranges[z.keycenter] = { z.lokey, z.hikey };
        CHECK (ranges[48] == std::make_pair (0, 56) && ranges[60] == std::make_pair (57, 68) && ranges[72] == std::make_pair (69, 127),
               "zones 0-56 / 57-68 / 69-127");
        bool vels = true;
        for (auto& z : inst->zones) vels = vels && ((z.lovel == 1 && z.hivel == 64) || (z.lovel == 65 && z.hivel == 127));
        CHECK (vels, "velocity layers 1-64 and 65-127");
    }
    CHECK (p->monitor.load() == JayProcessor::monitorSampler && p->editorTab == 1, "Jay switched to the Play tab and the sampler");

    const float playPeak = renderNote (*p, 62, 100, 60);
    CHECK (playPeak > 0.01f, "the captured instrument plays (peak " + std::to_string (playPeak) + ")");

    // ---- Switching tabs cuts every note: nothing keeps playing, nothing comes back stuck ----
    {
        juce::AudioBuffer<float> buf (2, 512);
        auto run = [&] (int blocks, int noteOn, int skip)
        {
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer midi;
                if (b == 0 && noteOn >= 0) midi.addEvent (juce::MidiMessage::noteOn (1, noteOn, (juce::uint8) 110), 0);
                p->processBlock (buf, midi);
                if (b >= skip) peak = juce::jmax (peak, buf.getMagnitude (0, 0, 512), buf.getMagnitude (1, 0, 512));
            }
            return peak;
        };

        // the sampler holds a note (no note-off ever comes), then Capture, then back
        p->setTab (1);
        const float held = run (20, 62, 0);
        p->setTab (0);
        const float afterSwitch = run (4, -1, 1);
        p->setTab (1);
        const float backInPlay = run (20, -1, 1);
        CHECK (held > 0.01f && backInPlay < 1.0e-4f,
               "a note held in the sampler is gone after Capture and back (" + std::to_string (held) + " -> " + std::to_string (backInPlay) + ")");
        CHECK (afterSwitch < held * 0.5f, "the Capture tab does not hear the sampler's held note (" + std::to_string (afterSwitch) + ")");

        // a synth holds a note, then Play for a while, then back
        p->setTab (0);
        run (200, -1, 0);                                    // let earlier synth tails die
        const float synthHeld = run (40, 60, 0);
        p->setTab (1);
        const float playAfter = run (200, -1, 1);
        p->setTab (0);
        const float synthBack = run (40, -1, 1);
        std::cout << "       synth held " << synthHeld << ", in Play " << playAfter << ", back in Capture " << synthBack << "\n";
        CHECK (synthHeld > 0.001f && playAfter < 1.0e-4f, "the Play tab does not hear the synth's held note");
        CHECK (synthBack < synthHeld * 0.1f, "the synth's held note is not stuck when coming back to Capture");
        p->setTab (1);
        run (4, -1, 0);
    }

    for (int i = 0; i < 100 && ! p->lastSavedBlob.existsAsFile(); ++i) pump (50);
    CHECK (p->lastSavedBlob.existsAsFile() && p->lastSavedBlob.getParentDirectory() == samples,
           "saved to the samples folder as " + p->lastSavedBlob.getFileName().toStdString());

    // ---- Pictures --------------------------------------------------------------------
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditorAndMakeActive());
        if (auto* je = dynamic_cast<JayEditor*> (ed.get()))
        {
            je->setSize (JayEditor::designW, JayEditor::designH);
            auto shot = [&] (const char* file)
            {
                pump (200);
                auto img = je->createComponentSnapshot (je->getLocalBounds(), true, 1.0f);
                juce::FileOutputStream os (temp.getChildFile (file));
                os.setPosition (0); os.truncate();
                juce::PNGImageFormat().writeImageToStream (img, os);
            };
            je->showTab (0);
            je->getCaptureTab().showPage (0);  shot ("capture_keys.png");
            je->getCaptureTab().showPage (1);  shot ("capture_settings.png");
            je->getCaptureTab().showPage (0);
            {
                jay::link::Source s; s.kind = jay::link::srcCc; s.number = 21;
                jay::link::Target t; t.name = "filterCutoff"; t.label = "Filter Cutoff"; t.mn = 20.0f; t.mx = 20000.0f; t.log = true;
                p->links().assign (s, t, jay::link::kKnob);
                jay::ui::refreshLinkTargets();
            }
            je->showTab (1);                   shot ("play_tab.png");
            p->links().clearAll();
            {
                // the mouse wheel only scrolls: no knob, slider or value box takes it
                int wheelers = 0, sliders = 0;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    if (auto* s = dynamic_cast<juce::Slider*> (&c)) { ++sliders; if (s->isScrollWheelEnabled()) ++wheelers; }
                    for (auto* k : c.getChildren()) walk (*k);
                };
                walk (*je);
                std::cout << "       sliders: " << sliders << ", taking the wheel: " << wheelers << "\n";
                CHECK (sliders > 60 && wheelers == 0, "the mouse wheel never moves a knob or slider");
            }
            {
                // the matrix with a route lit, the vowel page, the delay page
                auto& lfo = p->sampler.params.modLfo[0];
                const int keep = lfo.routes.load();
                lfo.routes.store ((1 << jay::SamplerEngine::dCutoff) | (1 << jay::SamplerEngine::dDelayMix));
                auto& lamps = p->sampler.params.effectOn;
                lfo.on.store (true);
                lamps[jay::SamplerEngine::Params::eDelay].store (true);
                lamps[jay::SamplerEngine::Params::eVowel].store (true);
                je->getPlayTab().showPages (2, 6);  shot ("play_matrix_vowel.png");
                je->getPlayTab().showPages (1, 7);  shot ("play_sync_delay.png");
                je->getPlayTab().showPages (0, 5);  shot ("play_wah.png");
                je->getPlayTab().showPages (0, 8);  shot ("play_reverb.png");
                lamps[jay::SamplerEngine::Params::eChorus].store (true);
                const int keepMode = p->sampler.params.chorusMode.load();
                p->sampler.params.chorusMode.store (1);
                p->keyboardState.noteOn (1, 60, 1.0f);
                p->keyboardState.noteOn (1, 63, 1.0f);
                pump (100);
                pump (150);
                je->getPlayTab().showPages (0, 3);  shot ("play_chorus.png");
                p->sampler.params.chorusMode.store (keepMode);
                p->keyboardState.allNotesOff (1);
                je->getPlayTab().showPages (0, 0);
                lfo.routes.store (keep);
                lfo.on.store (false);
                for (auto& e : lamps) e.store (false);
            }
            CHECK (p->monitor.load() == JayProcessor::monitorSampler, "the Play tab hears the sampler");
            je->showTab (0);
            CHECK (p->monitor.load() == JayProcessor::monitorSynths, "the Capture tab hears the synths");
            CHECK (true, "tab pictures saved");

            {
                jay::RegistrationWindow regWin ({});
                pump (300);
                if (auto* rc = regWin.getContentComponent())
                {
                    auto img = rc->createComponentSnapshot (rc->getLocalBounds(), true, 1.0f);
                    juce::FileOutputStream os (temp.getChildFile ("registration.png"));
                    os.setPosition (0); os.truncate();
                    juce::PNGImageFormat().writeImageToStream (img, os);
                }
                CHECK (regWin.isVisible(), "the registration window opens");
            }

            jay::ManualWindow manual ({});
            pump (300);
            if (auto* mc = manual.getContentComponent())
            {
                auto img = mc->createComponentSnapshot (mc->getLocalBounds(), true, 1.0f);
                juce::FileOutputStream os (temp.getChildFile ("manual.png"));
                os.setPosition (0); os.truncate();
                juce::PNGImageFormat().writeImageToStream (img, os);
            }
            CHECK (manual.isVisible() && ManualTextLength (manual) > 800, "the manual opens with its first topic");
            {
                const auto titles = jay::ManualWindow::chapterTitles();
                bool full = titles.size() >= 10;
                for (int c = 0; c < titles.size(); ++c) full = full && jay::ManualWindow::chapterText (c).length() > 300;
                std::cout << "       manual topics: " << titles.joinIntoString (" | ") << "\n";
                CHECK (full && titles.contains ("WELCOME") && titles.contains ("EFFECTS") && titles.contains ("REGISTRATION"),
                       "the manual is split into topics, each with its own text");
            }
        }
        if (ed != nullptr) p->editorBeingDeleted (ed.get());
        ed.reset();
        p->onCaptureFinished = [&] { finished = true; };   // the editor took it over while it was open
    }

    // ---- Export / import ----------------------------------------------------------------
    const auto frb = temp.getChildFile ("jay_test.frb");
    CHECK (p->exportBlob (frb, err), "exports .frb " + err.toStdString());
    auto back = jay::loadBlob (frb, 0, JayProcessor::blobAccessCode, err);
    CHECK (back != nullptr && back->zones.size() == inst->zones.size(), "the .frb reads back with the same zones " + err.toStdString());

    const auto sfz = temp.getChildFile ("jay_test.sfz");
    CHECK (p->exportSfz (sfz, err), "exports SFZ + WAV " + err.toStdString());
    auto sfzBack = jay::loadSfz (sfz, nullptr, err);
    CHECK (sfzBack != nullptr && sfzBack->zones.size() == inst->zones.size(), "the SFZ reads back with the same zones " + err.toStdString());
    if (sfzBack != nullptr)
        CHECK (sfzBack->zones.front().loop == inst->zones.front().loop, "loop points survive the SFZ");

    // ---- DAW project round trip -------------------------------------------------------
    s.overrides[60].customShift = true;   // keys and their own settings are saved too
    s.overrides[60].shift = 2;
    s.boundaries[1] = 55;
    pump (1500);   // let the background FLAC encoding finish
    juce::MemoryBlock state;
    p->getStateInformation (state);
    std::cout << "       project state " << state.getSize() / 1024 << " KB\n";

    auto q = std::make_unique<JayProcessor>();
    q->setRateAndBufferSizeDetails (48000.0, 512);
    q->prepareToPlay (48000.0, 512);
    q->setStateInformation (state.getData(), (int) state.getSize());
    for (int i = 0; i < 100 && q->sampler.getInstrument() == nullptr; ++i) pump (50);
    for (int i = 0; i < 100 && ! q->rack.slot (0).isLoaded(); ++i) pump (50);
    auto restored = q->sampler.getInstrument();
    CHECK (restored != nullptr && restored->zones.size() == inst->zones.size(), "the project restores the captured instrument");
    CHECK (q->rack.slot (0).isLoaded(), "the project restores the synth in slot 1");
    CHECK (q->captureSettings.keys == s.keys && q->captureSettings.shiftFor (60) == 2 && q->captureSettings.boundaries[1] == 55,
           "the project restores the keys, a key's own settings and a dragged zone edge");
    if (restored != nullptr)
    {
        const auto& a = inst->zones[2].audio;
        const auto& b = restored->zones[2].audio;
        float diff = 0.0f;
        for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
            diff = juce::jmax (diff, std::abs (a.getSample (0, i) - b.getSample (0, i)));
        CHECK (a.getNumSamples() == b.getNumSamples() && diff < 1.0e-4f, "restored audio matches (24-bit FLAC, max diff " + std::to_string (diff) + ")");
    }
    q->setTab (1);
    CHECK (renderNote (*q, 60, 100, 40) > 0.01f, "the restored instrument plays");
    q.reset();
    s.overrides.clear();
    s.boundaries.clear();

    // ---- Patches: the samples and the Play tab settings in one .frb -------------------------
    {
        auto waitLoaded = [&] { pump (100); for (int i = 0; i < 400 && p->isLoading(); ++i) pump (25); pump (100); };
        CHECK (p->patchFile == p->lastSavedBlob && jay::isJayPatch (p->patchFile),
               "the saved capture is the current patch (" + p->patchFile.getFileName().toStdString() + ")");

        auto& pr = p->sampler.params;
        pr.ampRelease.store (1234.0f);
        pr.filterCutoff.store (3333.0f);
        const auto patch = p->patchFile;
        CHECK (p->savePatch (patch, err) && p->patchFile == patch, "Save Patch writes into the same patch file " + err.toStdString());

        pr.ampRelease.store (50.0f);
        pr.filterCutoff.store (20000.0f);
        p->loadBlobAsync (patch, 0);
        waitLoaded();
        auto loaded = p->sampler.getInstrument();
        CHECK (loaded != nullptr && loaded != inst && loaded->zones.size() == inst->zones.size() && p->patchFile == patch,
               "Load Patch brings the samples back");
        CHECK (std::abs (pr.ampRelease.load() - 1234.0f) < 0.01f && std::abs (pr.filterCutoff.load() - 3333.0f) < 0.01f,
               "Load Patch brings the Play tab settings back");

        const auto renamed = temp.getChildFile ("Renamed Pad.frb");
        renamed.deleteFile();
        CHECK (p->savePatch (renamed, err) && p->patchFile == renamed && patch.existsAsFile(),
               "Save Patch As writes a new patch, which becomes the current one (the old one stays)");
        auto again = jay::loadBlob (renamed, 0, JayProcessor::blobAccessCode, err);
        CHECK (again != nullptr && again->name == "Renamed Pad", "the new patch carries its new name");
        bool exact = again != nullptr && loaded != nullptr && again->zones.size() == loaded->zones.size();
        for (size_t z = 0; exact && z < loaded->zones.size(); ++z)
        {
            const auto& a = loaded->zones[z].audio;
            const auto& b = again->zones[z].audio;
            exact = a.getNumSamples() == b.getNumSamples() && a.getNumChannels() == b.getNumChannels();
            for (int c = 0; exact && c < a.getNumChannels(); ++c)
                exact = std::memcmp (a.getReadPointer (c), b.getReadPointer (c), sizeof (float) * (size_t) a.getNumSamples()) == 0;
        }
        CHECK (exact, "saving a patch again keeps every sample exactly as it was");
    }

    // ---- 2. A key's own settings, no key ranges, mono ------------------------------------
    s.setKeys ({ 48, 60 });
    s.velocityLayers = 1;
    s.autoLoop = false;
    s.noKeyRanges = true;
    s.channels = jay::CaptureSettings::monoMix;
    auto& o = s.overrides[60];
    o.customVel = true;  o.layers = { { 1, 40 }, { 41, 127 } };
    o.customShift = true; o.shift = 2;
    o.name = "Mid";
    if (runCapture ("capture 2 (E-button key, no key ranges, mono)", secs))
    {
        auto i2 = p->sampler.getInstrument();
        bool mono = true, single = true, shifted = false, named = false;
        int at62 = 0;
        for (auto& z : i2->zones)
        {
            mono = mono && z.audio.getNumChannels() == 1;
            single = single && z.lokey == z.hikey && z.lokey == z.keycenter;
            if (z.keycenter == 62) { ++at62; shifted = true; named = named || z.sampleName.startsWith ("Mid_v"); }
        }
        CHECK (i2->zones.size() == 3, "3 zones (1 + key 60's own 2 layers), got " + std::to_string (i2->zones.size()));
        CHECK (mono, "Mono (L+R mix) makes 1-channel samples");
        CHECK (single, "Don't use key ranges: every sample on its own key");
        CHECK (shifted && at62 == 2, "key shift +2 places key 60's samples on 62");
        CHECK (named, "the key's own name is used for its files");
    }
    s.overrides.clear();
    s.noKeyRanges = false;
    s.channels = jay::CaptureSettings::stereo;

    // ---- 3. BPM layers, bars, 3/4 ----------------------------------------------------------
    s.setKeys ({ 60 });
    s.bpmLayers = "90, 140";
    s.durationInBars = true;
    s.bars = 1.0f;
    s.timeSigNum = 3; s.timeSigDen = 4;
    if (runCapture ("capture 3 (BPM layers 90, 140, 1 bar of 3/4)", secs))
    {
        auto i3 = p->sampler.getInstrument();
        std::map<int, int> lenAt;
        for (auto& z : i3->zones) lenAt[z.bpm] = z.audio.getNumSamples();
        CHECK (i3->bpmLayers() == std::vector<int> ({ 90, 140 }), "2 BPM layers: 90 and 140");
        // 1 bar of 3/4 = 3 beats: 2.0 s at 90 bpm, 1.29 s at 140 (plus the release tail)
        CHECK (lenAt[90] > lenAt[140] && lenAt[90] >= (int) (48000 * 1.95), "the 90 bpm bar is longer (" + std::to_string (lenAt[90]) + " vs "
               + std::to_string (lenAt[140]) + " samples)");
        CHECK (i3->tempoLoop && p->sampler.params.loopSyncEnabled.load(), "bars make a tempo loop with Loop Sync on");
        renderNote (*p, 60, 100, 10);   // no host tempo here: 120 bpm, nearest layer is 140
        CHECK (p->sampler.playingBpmLayer() == 140, "the sampler plays the layer nearest the tempo (" + std::to_string (p->sampler.playingBpmLayer()) + ")");

        const auto lf = temp.getChildFile ("layers.frb");
        CHECK (p->exportBlob (lf, err), "exports the layered patch");
        {
            BlobReader raw;   // what the SFZ Player sees: one preset per tempo
            const bool opened = raw.open (lf.getFullPathName().toStdString(), JayProcessor::blobAccessCode);
            juce::StringArray names;
            if (opened) for (auto& pr : raw.getPresets()) names.add (pr.name);
            CHECK (opened && names == juce::StringArray ({ "layers 90 bpm", "layers 140 bpm" }),
                   "the SFZ Player sees one preset per tempo (" + names.joinIntoString (" / ").toStdString() + ")");
        }
        auto whole = jay::loadBlob (lf, 0, JayProcessor::blobAccessCode, err);
        CHECK (whole != nullptr && whole->bpmLayers() == std::vector<int> ({ 90, 140 }) && whole->zones.size() == i3->zones.size()
                   && whole->tempoLoop && whole->samplerSettings.isValid() && whole->blobPresets.size() == 1,
               "Jay loads the patch whole: both tempos, the tempo loop and the Play tab settings");
        const auto lsfz = temp.getChildFile ("layers.sfz");
        CHECK (p->exportSfz (lsfz, err) && temp.getChildFile ("layers 90bpm.sfz").existsAsFile()
               && temp.getChildFile ("layers 140bpm.sfz").existsAsFile(), "one SFZ per tempo");
    }
    s.bpmLayers = {};
    s.durationInBars = false;
    s.timeSigNum = 4;

    // ---- 4. Real-time speed -----------------------------------------------------------------
    s.setKeys ({ 60 });
    s.holdSec = 1.0f; s.maxTailSec = 0.5f;
    s.speed = jay::CaptureSettings::realTime;
    if (runCapture ("capture 4 (real time, one 1 s note)", secs))
        CHECK (secs >= 1.0, "real time takes at least as long as the note (" + std::to_string (secs) + " s)");
    s.speed = jay::CaptureSettings::turbo;

    // ---- Cancel mid-way ------------------------------------------------------------------------
    auto before = p->sampler.getInstrument();
    {
        std::set<int> all;
        for (int n = 21; n <= 108; ++n) all.insert (n);
        s.setKeys (all);
    }
    s.velocityLayers = 4; s.roundRobins = 4; s.holdSec = 8.0f;
    finished = false;
    CHECK (p->startCapture (err), "a long capture starts " + err.toStdString());
    pump (150);
    CHECK (p->capture.running(), "it is still running when cancelled");
    p->capture.cancel();
    for (int i = 0; i < 200 && p->capture.running(); ++i) pump (50);
    pump (200);
    CHECK (! p->capture.running(), "cancel stops it (" + p->getStatus().toStdString() + ")");
    CHECK (p->sampler.getInstrument() == before, "a cancelled capture keeps the previous instrument");
    p->setTab (0);
    CHECK (renderNote (*p, 60, 110, 40) > 0.001f, "the synth plays live again after the capture");

    // Put the user's samples folder back
    if (hadSetting) folderSetting.replaceWithText (oldSetting);
    else            folderSetting.deleteFile();
}

// ---- Global velocity layers (the Settings tab's Edit button) ---------------------------
static void testVelocityLayers (const juce::File& temp)
{
    std::cout << "\n[3] Global velocity layers\n";
    jay::CaptureSettings s;
    s.setKeys ({ 48, 60 });
    s.setGlobalLayers ({ { 1, 40 }, { 41, 90 }, { 91, 127 } });   // edited in the global panel
    s.overrides[60].customVel = true;                              // key 60 changed by hand (E)
    s.overrides[60].layers = { { 1, 64 }, { 65, 127 } };

    juce::String err;
    auto takes = jay::buildTakes (s, 120.0, err);
    std::map<int, std::vector<std::array<int, 3>>> at;
    for (auto& t : takes) at[t.note].push_back ({ t.lovel, t.hivel, t.velocity });
    using L = std::vector<std::array<int, 3>>;
    CHECK (s.velocityLayers == 3 && ! s.globalLayersEven(), "the slider shows 3 layers, the Edit button is marked as edited");
    CHECK (at[48] == L ({ { 1, 40, 40 }, { 41, 90, 90 }, { 91, 127, 127 } }), "a key without its own layers gets the global layers");
    CHECK (at[60] == L ({ { 1, 64, 64 }, { 65, 127, 127 } }), "a key changed by hand keeps its own layers");

    // Saved with the project
    jay::CaptureSettings back;
    back.load (s.save());
    CHECK (back.globalLayers().size() == 3 && back.globalLayers()[1].lo == 41 && back.globalLayers()[1].hi == 90,
           "the global layers are saved with the project");

    // Moving the slider to a new count spreads the layers evenly
    s.setGlobalLayers (jay::evenLayers (4));
    CHECK (s.velocityLayers == 4 && s.globalLayersEven() && s.layersFor (48).size() == 4 && s.layersFor (60).size() == 2,
           "a new count from the slider: 4 even layers, key 60 still keeps its 2");

    // A key whose own layers are switched off follows the global layers again
    s.overrides[60].customVel = false;
    CHECK (s.layersFor (60).size() == 4, "unticking Own velocity layers returns the key to the global layers");

    // Pictures of both panels
    s.setGlobalLayers ({ { 1, 40 }, { 41, 90 }, { 91, 127 } });
    s.overrides[60].customVel = true;
    auto shot = [&] (juce::Component& c, const char* file)
    {
        auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
        juce::Image bg (juce::Image::ARGB, img.getWidth(), img.getHeight(), true);
        { juce::Graphics g (bg); g.fillAll (juce::Colour (0xff262626)); g.drawImageAt (img, 0, 0); }
        juce::FileOutputStream os (temp.getChildFile (file));
        os.setPosition (0); os.truncate();
        juce::PNGImageFormat().writeImageToStream (bg, os);
    };
    jay::GlobalVelocityPanel global (s, {});
    shot (global, "global_velocity.png");
    jay::KeyEditPanel key60 (s, 60, {});
    shot (key60, "key_edit.png");
    s.overrides[60].customVel = false;
    jay::KeyEditPanel key48 (s, 48, {});
    shot (key48, "key_edit_follows.png");
    CHECK (global.getHeight() > 100 && key60.getHeight() > key48.getHeight(), "both panels lay out (pictures saved)");
}

// ---- Capture presets (Save preset / Load preset) ------------------------------------------
static void testCapturePresets (const juce::File& temp)
{
    std::cout << "\n[4] Capture presets\n";
    jay::CaptureSettings a;
    a.name = "Drums";
    a.setKeys ({ 36, 38, 42, 46 });
    a.overrides[38].customShift = true;  a.overrides[38].shift = -2;  a.overrides[38].name = "Snare";
    a.overrides[42].customVel = true;    a.overrides[42].layers = { { 1, 70 }, { 71, 127 } };
    a.boundaries[1] = 37;
    a.setGlobalLayers ({ { 1, 30 }, { 31, 100 }, { 101, 127 } });
    a.roundRobins = 3;
    a.bpmLayers = "90, 128";
    a.durationInBars = true;  a.bars = 2.0f;  a.timeSigNum = 7;  a.timeSigDen = 8;
    a.channels = jay::CaptureSettings::monoMix;
    a.speed = jay::CaptureSettings::realTime;
    a.noKeyRanges = true;  a.autoLoop = false;  a.maxTailSec = 2.5f;

    const auto file = temp.getChildFile (juce::String ("Drum kit") + jay::capturePresetExt);
    juce::String err;
    CHECK (jay::saveCapturePreset (a, file, err) && file.existsAsFile(), "saves a capture preset " + err.toStdString());

    jay::CaptureSettings b;
    b.name = "My Instrument";
    CHECK (jay::loadCapturePreset (b, file, err), "loads it back " + err.toStdString());
    CHECK (b.name == "My Instrument", "loading a preset keeps the instrument name");
    CHECK (b.keys == a.keys && b.boundaries == a.boundaries, "the keys and the dragged zone edge come back");
    CHECK (b.shiftFor (38) == -2 && b.overrides[38].name == "Snare" && b.layersFor (42).size() == 2 && b.layersFor (42)[0].hi == 70,
           "each key's own E settings come back");
    CHECK (b.layersFor (36).size() == 3 && b.layersFor (36)[1].lo == 31 && b.layersFor (36)[1].hi == 100 && b.roundRobins == 3,
           "the global velocity layers and round robins come back");
    CHECK (b.parsedBpmLayers() == std::vector<int> ({ 90, 128 }) && b.durationInBars && b.bars == 2.0f
               && b.timeSigNum == 7 && b.timeSigDen == 8,
           "BPM layers, bars and the time signature come back");
    CHECK (b.channels == jay::CaptureSettings::monoMix && b.speed == jay::CaptureSettings::realTime && b.noKeyRanges
               && ! b.autoLoop && std::abs (b.maxTailSec - 2.5f) < 0.001f,
           "channels, speed and the switches come back");

    const auto notPreset = temp.getChildFile ("not a preset.jaypreset");
    notPreset.replaceWithText ("<Something/>");
    jay::CaptureSettings c;
    c.setKeys ({ 60 });
    CHECK (! jay::loadCapturePreset (c, notPreset, err) && c.keys == std::set<int> ({ 60 }),
           "a file that is not a preset is refused and changes nothing (" + err.toStdString() + ")");
}

// ---- Patch format: what the blob alone cannot hold survives a save -------------------------
static void testPatchFormat (const juce::File& temp)
{
    std::cout << "\n[5] Patch format\n";
    jay::Instrument inst;
    inst.source = jay::Instrument::Source::capture;
    inst.name = "Unit";
    inst.captureInfo = "test synth";
    inst.tempoLoop = true; inst.loopBpm = 90.0f; inst.loopBars = 2.0f;
    for (int i = 0; i < 4; ++i)
    {
        jay::Zone z;
        z.lokey = 0; z.hikey = 127; z.keycenter = 60;
        z.lovel = 1; z.hivel = 127;
        z.seqLength = 2; z.seqPosition = (i % 2) + 1;   // 2 round robins
        z.bpm = i < 2 ? 90 : 140;                       // 2 tempos
        z.recordedVelocity = 100;
        z.sampleName = "Unit_rr" + juce::String (i);
        z.sampleRate = 48000.0;
        z.audio.setSize (2, 4800);
        for (int s = 0; s < 4800; ++s)
            for (int c = 0; c < 2; ++c)
                z.audio.setSample (c, s, 0.5f * std::sin ((float) s * 0.05f * (float) (i + 1)) * (c == 0 ? 1.0f : -1.0f));
        inst.zones.push_back (std::move (z));
    }
    juce::ValueTree settings ("SamplerParams");
    settings.setProperty ("ampRelease", 777.0, nullptr);

    const auto file = temp.getChildFile ("unit patch.frb");
    juce::String err;
    CHECK (jay::exportBlob (inst, file, JayProcessor::blobAccessCode, err, settings) && jay::isJayPatch (file), "writes a patch " + err.toStdString());
    auto back = jay::loadBlob (file, 0, JayProcessor::blobAccessCode, err);
    CHECK (back != nullptr && back->zones.size() == 4, "reads all 4 zones back (both tempos)");
    if (back == nullptr || back->zones.size() != 4) return;
    bool rr = true, tempos = true, names = true;
    for (size_t i = 0; i < 4; ++i)
    {
        rr = rr && back->zones[i].seqLength == 2 && back->zones[i].seqPosition == (int) (i % 2) + 1;
        tempos = tempos && back->zones[i].bpm == (i < 2 ? 90 : 140);
        names = names && back->zones[i].sampleName == "Unit_rr" + juce::String ((int) i) && back->zones[i].recordedVelocity == 100;
    }
    CHECK (rr, "round robins survive (the blob format has no place for them)");
    CHECK (tempos, "BPM layers survive");
    CHECK (names, "sample names and recorded velocities survive");
    CHECK (back->tempoLoop && back->loopBpm == 90.0f && back->loopBars == 2.0f && back->captureInfo == "test synth",
           "the tempo loop and the capture info survive");
    CHECK ((double) back->samplerSettings.getProperty ("ampRelease") == 777.0, "the Play tab settings are inside");

    // A plain blob (no Jay block) still loads one preset at a time, as before
    const auto plain = temp.getChildFile ("plain.frb");
    {
        juce::FileInputStream in (file);
        juce::MemoryBlock mb;
        in.readIntoMemoryBlock (mb);
        const auto blockSize = (size_t) *reinterpret_cast<const juce::int64*> (static_cast<const char*> (mb.getData()) + mb.getSize() - 16);
        plain.replaceWithData (mb.getData(), mb.getSize() - 16 - blockSize);
    }
    auto p1 = jay::loadBlob (plain, 1, JayProcessor::blobAccessCode, err);
    CHECK (! jay::isJayPatch (plain) && p1 != nullptr && p1->zones.size() == 2 && p1->blobPresets.size() == 2 && ! p1->samplerSettings.isValid(),
           "a blob from elsewhere loads its chosen preset, with no settings");
}

// ---- The sound engine: Cayman's filters, effects and matrix ------------------------------------
namespace
{
    struct EngineRun
    {
        jay::SamplerEngine engine;
        EngineRun()
        {
            engine.prepare (48000.0, 512);
            auto inst = std::make_shared<jay::Instrument>();
            inst->name = "Saw";
            jay::Zone z;
            z.lokey = 0; z.hikey = 127; z.keycenter = 60; z.lovel = 1; z.hivel = 127;
            z.sampleRate = 48000.0;
            z.audio.setSize (2, 96000);
            for (int s = 0; s < 96000; ++s)
            {
                const float saw = 2.0f * std::fmod ((float) s * 261.6f / 48000.0f, 1.0f) - 1.0f;
                z.audio.setSample (0, s, 0.4f * saw);
                z.audio.setSample (1, s, 0.4f * saw);
            }
            inst->zones.push_back (std::move (z));
            engine.setInstrument (inst);
        }
        // the block levels (RMS) of a note held for `held` blocks, then `tail` blocks after it ends
        std::vector<float> play (int held, int tail, bool& finite)
        {
            std::vector<float> levels;
            finite = true;
            juce::AudioBuffer<float> buf (2, 512);
            for (int b = 0; b < held + tail; ++b)
            {
                buf.clear();
                juce::MidiBuffer midi;
                if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 0);
                if (b == held) midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                engine.process (buf, midi, nullptr);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i)
                        if (! std::isfinite (buf.getSample (c, i)) || std::abs (buf.getSample (c, i)) > 8.0f) finite = false;
                levels.push_back (buf.getRMSLevel (0, 0, 512));
            }
            return levels;
        }
    };

    float sumOf (const std::vector<float>& v, int from, int to)
    {
        float s = 0.0f;
        for (int i = from; i < to && i < (int) v.size(); ++i) s += v[(size_t) i];
        return s;
    }
}

static void testSoundEngine()
{
    std::cout << "\n[6] Sound engine (Cayman's filters, effects, matrix)\n";
    using SE = jay::SamplerEngine;

    // every filter type sounds, and stays sane at high resonance
    {
        bool allSound = true, allFinite = true;
        juce::String quiet;
        for (int t = 0; t < SE::Params::numFilterTypes; ++t)
        {
            EngineRun r;
            auto& p = r.engine.params;
            p.filterType.store (t);
            p.filterCutoff.store (1200.0f);
            p.filterReso.store (0.85f);
            p.ampRelease.store (5.0f);
            bool finite = false;
            const auto levels = r.play (12, 4, finite);
            allFinite = allFinite && finite;
            if (sumOf (levels, 2, 12) < 0.01f) { allSound = false; quiet << caymanflt::names[t] << " "; }
        }
        CHECK (allSound, "all " + std::to_string (SE::Params::numFilterTypes) + " filter types sound " + quiet.toStdString());
        CHECK (allFinite, "no filter type blows up at resonance 85 %");
    }

    // the low pass takes the top off: a saw through LP 24 at 300 Hz is quieter than with the filter open
    {
        EngineRun open, shut;
        open.engine.params.ampRelease.store (5.0f);
        shut.engine.params.ampRelease.store (5.0f);
        shut.engine.params.filterType.store (SE::Params::LowPass24);
        shut.engine.params.filterCutoff.store (300.0f);
        bool f1 = false, f2 = false;
        const float a = sumOf (open.play (10, 0, f1), 2, 10), b = sumOf (shut.play (10, 0, f2), 2, 10);
        CHECK (f1 && f2 && b < a * 0.8f, "LP 24 at 300 Hz darkens the saw (" + juce::String (b / juce::jmax (a, 1.0e-6f), 2).toStdString() + " of the level)");
    }

    // each effect, on its own, sounds and stays sane; the delay and the reverb ring on after the note
    {
        struct Fx { const char* name; std::function<void (SE::Params&)> on; bool rings; };
        const std::vector<Fx> fx {
            { "chorus", [] (SE::Params& p) { p.effectOn[SE::Params::eChorus].store (true); }, false },
            { "phaser", [] (SE::Params& p) { p.effectOn[SE::Params::ePhaser].store (true); }, false },
            { "wah",    [] (SE::Params& p) { p.effectOn[SE::Params::eWah].store (true); }, false },
            { "vowel",  [] (SE::Params& p) { p.effectOn[SE::Params::eVowel].store (true); }, false },
            { "gate",   [] (SE::Params& p) { p.effectOn[SE::Params::eVowel].store (true); p.vowelMix.store (0.0f);
                                             p.gateSteps.store (0x5555); p.vowelGate.store (1.0f); }, false },
            { "delay",  [] (SE::Params& p) { p.effectOn[SE::Params::eDelay].store (true); p.delayTime.store (120.0f); }, true },
            { "reverb", [] (SE::Params& p) { p.effectOn[SE::Params::eReverb].store (true); }, true },
        };
        EngineRun dry;
        dry.engine.params.ampRelease.store (5.0f);
        bool finite = false;
        const float dryTail = sumOf (dry.play (6, 14, finite), 12, 20);   // the release (5 ms, exponential) is over by block 11
        for (auto& f : fx)
        {
            EngineRun r;
            r.engine.params.ampRelease.store (5.0f);
            f.on (r.engine.params);
            const auto levels = r.play (6, 14, finite);
            const bool sounds = sumOf (levels, 1, 6) > 0.01f;
            const bool tail = sumOf (levels, 12, 20) > dryTail + 0.01f;
            CHECK (finite && sounds && (! f.rings || tail), std::string ("the ") + f.name + (f.rings ? " sounds and rings on after the note" : " sounds and stays sane"));
        }
        CHECK (dryTail < 0.001f, "with every effect off, the note stops when it ends (tail " + juce::String (dryTail, 5).toStdString() + ")");

        // an LED off silences its effect, whatever its mix
        EngineRun lampOff;
        lampOff.engine.params.ampRelease.store (5.0f);
        lampOff.engine.params.reverbMix.store (0.8f);
        lampOff.engine.params.delayMix.store (0.8f);
        const float offTail = sumOf (lampOff.play (6, 14, finite), 12, 20);
        CHECK (offTail < 0.001f, "with the delay's and the reverb's LEDs off, their mixes up do nothing");
    }

    // the matrix: LFO 1 on the volume moves it, and the knob is shown moving
    {
        EngineRun r;
        auto& p = r.engine.params;
        p.modLfo[0].wave.store (0);
        p.modLfo[0].rate.store (6.0f);
        p.modLfo[0].depth.store (1.0f);
        p.modLfo[0].routes.store (1 << SE::dVolume);
        p.modLfo[0].on.store (true);
        bool finite = false;
        const auto levels = r.play (40, 0, finite);
        float lo = 1.0e9f, hi = 0.0f, moved = 0.0f;
        for (int i = 4; i < 40; ++i) { lo = juce::jmin (lo, levels[(size_t) i]); hi = juce::jmax (hi, levels[(size_t) i]); }
        for (int i = 0; i < 8; ++i) { r.play (1, 0, finite); moved = juce::jmax (moved, std::abs (r.engine.modulation (SE::dVolume))); }
        CHECK (finite && hi > lo * 1.5f, "LFO 1 routed to VOLUME makes the level rise and fall");
        CHECK (moved > 0.05f && r.engine.modulation (SE::dCutoff) == 0.0f, "the routed knob is reported moving, the others not");
    }

    // vibrato bends the pitch: the same note with and without it differs
    {
        EngineRun a, b;
        b.engine.params.effectOn[SE::Params::eVibration].store (true);
        b.engine.params.vibrato.store (100.0f);
        b.engine.params.vibRate.store (8.0f);
        juce::AudioBuffer<float> x (2, 512), y (2, 512);
        float diff = 0.0f;
        for (int blk = 0; blk < 10; ++blk)
        {
            x.clear(); y.clear();
            juce::MidiBuffer midi;
            if (blk == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 0);
            a.engine.process (x, midi, nullptr);
            b.engine.process (y, midi, nullptr);
            for (int i = 0; i < 512; ++i) diff += std::abs (x.getSample (0, i) - y.getSample (0, i));
        }
        CHECK (diff > 10.0f, "vibrato moves the pitch");
    }

    // the settings round-trip, old patches' filter types map across, SFZ filter types come in
    {
        SE::Params p;
        p.filterType.store (16);
        p.vowelColumns[3].store (4);
        p.gateSteps.store (0x0f0f);
        p.delaySync.store (true);
        p.delayNote.store (9);
        p.reverbMix.store (0.37f);
        p.modLfo[1].routes.store (0x5);
        p.modLfo[1].wave.store (7);
        p.modLfo[1].sync.store (true);
        p.modLfo[1].on.store (true);
        p.modLfo[1].delay.store (800.0f);
        p.vowelUpDown.store (true);
        p.reverbAlgo.store (1);
        p.polyVoices.store (300);
        p.effectOn[SE::Params::eWah].store (true);
        p.unison.store (5);
        p.heat.store (0.4f);
        p.subLevel.store (0.6f);
        juce::ValueTree vt ("SamplerParams");
        p.save (vt);
        SE::Params q;
        q.load (vt);
        CHECK (q.filterType.load() == 16 && q.vowelColumns[3].load() == 4 && q.gateSteps.load() == 0x0f0f
               && q.delaySync.load() && q.delayNote.load() == 9 && std::abs (q.reverbMix.load() - 0.37f) < 1.0e-4f
               && q.modLfo[1].routes.load() == 0x5 && q.modLfo[1].wave.load() == 7 && q.modLfo[1].sync.load(),
               "the filter type, effects and matrix save and load");
        CHECK (q.modLfo[1].on.load() && q.modLfo[1].routes.load() == 0x5
               && std::abs (q.modLfo[1].delay.load() - 800.0f) < 0.01f && ! q.modLfo[0].on.load()
               && q.vowelUpDown.load() && q.reverbAlgo.load() == 1 && q.polyVoices.load() == 300
               && q.effectOn[SE::Params::eWah].load() && ! q.effectOn[SE::Params::eChorus].load()
               && q.unison.load() == 5 && std::abs (q.heat.load() - 0.4f) < 1.0e-4f && std::abs (q.subLevel.load() - 0.6f) < 1.0e-4f,
               "the LEDs, the LFOs, unison, the analog side, the vowel's up-down, the plate and the poly voices save and load");

        juce::ValueTree old ("SamplerParams");
        old.setProperty ("filterType", 1, nullptr);
        SE::Params o;
        o.load (old);
        juce::ValueTree old3 ("SamplerParams");
        old3.setProperty ("filterType", 3, nullptr);
        SE::Params o3;
        o3.load (old3);
        CHECK (o.filterType.load() == SE::Params::HighPass && o3.filterType.load() == SE::Params::Notch
               && ! o.effectOn[SE::Params::eChorus].load() && ! o.effectOn[SE::Params::eReverb].load() && ! o.modLfo[0].on.load(),
               "an older patch keeps its filter (HP, notch) and loads with the effects and matrix off");

        SE::Params s;
        s.applySfzOpcode ("fil_type", "hpf_4p");
        const int hp24 = s.filterType.load();
        s.applySfzOpcode ("fil_type", "lsh");
        CHECK (hp24 == SE::Params::HighPass24 && s.filterType.load() == 8, "SFZ fil_type hpf_4p and lsh pick the 24 dB high pass and the low shelf");

        // a patch saved before the LEDs: an effect heard was on, one at 0 is off with a mix to start at
        juce::ValueTree lamps ("SamplerParams");
        lamps.setProperty ("chorusMix", 0.4, nullptr);
        lamps.setProperty ("reverbMix", 0.0, nullptr);
        lamps.setProperty ("lfo1Routes", 1 << SE::dCutoff, nullptr);
        lamps.setProperty ("lfo1Depth", 0.5, nullptr);
        SE::Params l;
        l.load (lamps);
        CHECK (l.effectOn[SE::Params::eChorus].load() && std::abs (l.chorusMix.load() - 0.4f) < 1.0e-4f
               && ! l.effectOn[SE::Params::eReverb].load() && l.reverbMix.load() > 0.1f && l.modLfo[0].on.load() && ! l.modLfo[1].on.load(),
               "a patch from before the LEDs keeps what it played switched on");

        // the SFZ Player's old LFOs: amp -> an LFO sent to VOLUME, pitch -> the Vibration
        juce::ValueTree oldLfos ("SamplerParams");
        oldLfos.setProperty ("ampLfoRate", 4.0, nullptr);
        oldLfos.setProperty ("ampLfoDepth", 0.5, nullptr);
        oldLfos.setProperty ("ampLfoDelay", 300.0, nullptr);
        oldLfos.setProperty ("pitchLfoRate", 5.0, nullptr);
        oldLfos.setProperty ("pitchLfoDepth", 0.05, nullptr);    // semitones: 5 cents
        SE::Params ol;
        ol.load (oldLfos);
        const auto& la = ol.modLfo[0];
        CHECK (la.on.load() && la.routes.load() == (1 << SE::dVolume) && std::abs (la.rate.load() - 4.0f) < 1.0e-4f
               && std::abs (la.depth.load() - 0.25f) < 1.0e-4f && std::abs (la.delay.load() - 300.0f) < 0.01f && ! ol.modLfo[1].on.load(),
               "an older patch's amp LFO becomes LFO 1 sent to Volume");
        CHECK (ol.effectOn[SE::Params::eVibration].load() && std::abs (ol.vibRate.load() - 5.0f) < 1.0e-4f
               && std::abs (ol.vibrato.load() - 5.0f) < 0.01f, "and its pitch LFO the Vibration, at its rate and depth");

        // the AMP / FILTER / PITCH types LFO 1 and 2 had for a while
        juce::ValueTree typed ("SamplerParams");
        typed.setProperty ("effectsOn", 0, nullptr);
        typed.setProperty ("lfo1On", true, nullptr);
        typed.setProperty ("lfo1Type", 1, nullptr);
        typed.setProperty ("lfo1Amount", 0.5, nullptr);
        typed.setProperty ("lfo1Routes", 0, nullptr);
        typed.setProperty ("lfo2On", true, nullptr);
        typed.setProperty ("lfo2Type", 2, nullptr);
        typed.setProperty ("lfo2Amount", 0.05, nullptr);
        typed.setProperty ("lfo2Rate", 6.0, nullptr);
        SE::Params ty;
        ty.load (typed);
        CHECK (ty.modLfo[0].on.load() && ty.modLfo[0].routes.load() == (1 << SE::dCutoff) && std::abs (ty.modLfo[0].depth.load() - 0.4f) < 1.0e-4f
               && ! ty.modLfo[1].on.load() && ty.effectOn[SE::Params::eVibration].load() && std::abs (ty.vibrato.load() - 60.0f) < 0.01f
               && std::abs (ty.vibRate.load() - 6.0f) < 1.0e-4f,
               "an LFO typed FILTER becomes a route to Cutoff, one typed PITCH the Vibration");

        SE::Params sz;
        sz.applySfzOpcode ("fillfo_freq", "3");
        sz.applySfzOpcode ("fillfo_depth", "1200");
        sz.applySfzOpcode ("amplfo_freq", "2");
        CHECK (sz.modLfo[0].on.load() && sz.modLfo[0].routes.load() == (1 << SE::dCutoff) && std::abs (sz.modLfo[0].depth.load() - 0.2f) < 1.0e-4f
               && ! sz.modLfo[1].on.load(), "an SFZ's filter LFO (1200 cents) becomes LFO 1 sent to Cutoff");
        const auto global = sz.sfzGlobalSection();
        CHECK (global.contains ("fillfo_freq=3") && global.contains ("fillfo_depth=1200"), "and goes back out to SFZ as fillfo");
    }

    // LFO types, unison, heat, drive and the sub each change the sound and stay sane
    {
        auto render = [] (std::function<void (SE::Params&)> set, std::vector<float>& left, std::vector<float>& right, bool& finite)
        {
            EngineRun r;
            set (r.engine.params);
            juce::AudioBuffer<float> buf (2, 512);
            finite = true;
            for (int blk = 0; blk < 24; ++blk)
            {
                buf.clear();
                juce::MidiBuffer midi;
                if (blk == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 0);
                r.engine.process (buf, midi, nullptr);
                for (int i = 0; i < 512; ++i)
                {
                    left.push_back (buf.getSample (0, i));
                    right.push_back (buf.getSample (1, i));
                    if (! std::isfinite (buf.getSample (0, i)) || std::abs (buf.getSample (0, i)) > 8.0f) finite = false;
                }
            }
        };
        std::vector<float> dl, dr;
        bool ok = false;
        render ([] (SE::Params&) {}, dl, dr, ok);
        auto differs = [&dl] (const std::vector<float>& x, int from = 0, int to = 24 * 512)
        {
            float d = 0.0f;
            for (int i = from; i < to; ++i) d += std::abs (x[(size_t) i] - dl[(size_t) i]);
            return d / (float) (to - from);
        };
        auto blockLevels = [] (const std::vector<float>& x)
        {
            std::vector<float> lv;
            for (int b = 0; b < 24; ++b)
            {
                float s = 0.0f;
                for (int i = 0; i < 512; ++i) s += x[(size_t) (b * 512 + i)] * x[(size_t) (b * 512 + i)];
                lv.push_back (std::sqrt (s / 512.0f));
            }
            return lv;
        };

        struct Case { const char* name; std::function<void (SE::Params&)> set; };
        const std::vector<Case> cases {
            { "LFO 1 to VOLUME", [] (SE::Params& p) { auto& m = p.modLfo[0]; m.on.store (true); m.routes.store (1 << SE::dVolume); m.depth.store (1.0f); m.rate.store (6.0f); } },
            { "LFO 2 to CUTOFF", [] (SE::Params& p) { auto& m = p.modLfo[1]; m.on.store (true); m.routes.store (1 << SE::dCutoff); m.depth.store (0.5f); m.rate.store (6.0f);
                                                      p.filterCutoff.store (1500.0f); } },
            { "the plate",       [] (SE::Params& p) { p.effectOn[SE::Params::eReverb].store (true); p.reverbAlgo.store (1); } },
            { "unison",          [] (SE::Params& p) { p.unison.store (5); p.unisonDetune.store (40.0f); } },
            { "heat",            [] (SE::Params& p) { p.heat.store (1.0f); } },
            { "drive",           [] (SE::Params& p) { p.drive.store (0.8f); } },
            { "the sub osc",     [] (SE::Params& p) { p.subLevel.store (1.0f); } },
        };
        for (auto& c : cases)
        {
            std::vector<float> l, r;
            bool finite = false;
            render (c.set, l, r, finite);
            CHECK (finite && differs (l) > 0.01f, std::string (c.name) + " changes the sound and stays sane ("
                                                  + juce::String (differs (l), 4).toStdString() + ")");
        }

        // the amp LFO makes the level rise and fall; with its LED off it does nothing
        {
            std::vector<float> l, r, l2, r2;
            render (cases[0].set, l, r, ok);
            const auto lv = blockLevels (l);
            float lo = 1.0e9f, hi = 0.0f;
            for (int i = 4; i < 24; ++i) { lo = juce::jmin (lo, lv[(size_t) i]); hi = juce::jmax (hi, lv[(size_t) i]); }
            render ([&cases] (SE::Params& p) { cases[0].set (p); p.modLfo[0].on.store (false); }, l2, r2, ok);
            CHECK (hi > lo * 1.5f && differs (l2) < 1.0e-6f, "LFO 1 sent to Volume moves the level; with its LED off, nothing");
        }
        // its delay fades it in: the first blocks are as dry
        {
            std::vector<float> l, r;
            render ([&cases] (SE::Params& p) { cases[0].set (p); p.modLfo[0].delay.store (2000.0f); }, l, r, ok);
            CHECK (differs (l, 0, 2 * 512) < 0.002f && differs (l, 16 * 512, 24 * 512) > 0.01f, "an LFO's delay fades it in after a note starts from silence");
        }
        // unison spread puts the copies apart in the stereo
        {
            std::vector<float> l, r;
            render ([] (SE::Params& p) { p.unison.store (4); p.unisonSpread.store (1.0f); }, l, r, ok);
            float side = 0.0f;
            for (size_t i = 0; i < l.size(); ++i) side += std::abs (l[i] - r[i]);
            CHECK (side / (float) l.size() > 0.01f, "unison spread makes the two sides differ");
        }
        // an LFO moves only what the matrix sends it to: switched on with no route, nothing changes
        {
            std::vector<float> l, r;
            render ([] (SE::Params& p) { auto& m = p.modLfo[0]; m.on.store (true); m.routes.store (0); m.depth.store (1.0f); }, l, r, ok);
            CHECK (differs (l) < 1.0e-6f, "an LFO with no matrix route does nothing (no destinations of its own)");
        }
        // Grex's reverb: the hall and the plate are two different sounds
        {
            std::vector<float> h, hr, pl, pr;
            render ([] (SE::Params& p) { p.effectOn[SE::Params::eReverb].store (true); p.reverbAlgo.store (0); }, h, hr, ok);
            render ([] (SE::Params& p) { p.effectOn[SE::Params::eReverb].store (true); p.reverbAlgo.store (1); }, pl, pr, ok);
            float d = 0.0f;
            for (size_t i = 0; i < h.size(); ++i) d += std::abs (h[i] - pl[i]);
            CHECK (ok && differs (h) > 0.01f && d / (float) h.size() > 0.005f, "Grex's reverb: hall and plate both sound, and differ");
        }
        // the SUPER chorus: a supersaw - wider than the classic one, and a different sound
        {
            auto side = [] (const std::vector<float>& l, const std::vector<float>& r)
            {
                double s = 0.0, m = 0.0;
                for (size_t i = 0; i < l.size(); ++i) { s += std::abs (l[i] - r[i]); m += std::abs (l[i] + r[i]); }
                return (float) (s / juce::jmax (1.0e-9, m));
            };
            std::vector<float> cl, cr, sl, sr;
            bool ok2 = false;
            render ([] (SE::Params& p) { p.effectOn[SE::Params::eChorus].store (true); p.chorusMode.store (0); p.chorusMix.store (1.0f); }, cl, cr, ok);
            render ([] (SE::Params& p) { p.effectOn[SE::Params::eChorus].store (true); p.chorusMode.store (1); p.chorusMix.store (1.0f);
                                         p.chorusVoices.store (8.0f); p.chorusSpread.store (1.0f); }, sl, sr, ok2);
            float d = 0.0f;
            for (size_t i = 0; i < cl.size(); ++i) d += std::abs (cl[i] - sl[i]);
            std::cout << "       chorus width (side/mid): classic " << side (cl, cr) << ", super " << side (sl, sr) << "\n";
            CHECK (ok && ok2 && differs (sl) > 0.01f && d / (float) cl.size() > 0.005f, "the SUPER chorus sounds, stays sane, and is not the classic one");
            CHECK (side (sl, sr) > 0.15f, "the SUPER chorus spreads the copies across the stereo");
            SE::Params old;
            juce::ValueTree vt ("p");
            old.save (vt);
            vt.removeProperty ("chorusMode", nullptr);
            SE::Params back;
            back.load (vt);
            CHECK (back.chorusMode.load() == 0 && SE::Params().chorusMode.load() == 1, "a patch from before SUPER opens on CLASSIC; new ones start on SUPER");
        }
        // the reverb's own DRY and WET: two levels, not one mix
        {
            auto level = [] (const std::vector<float>& x) { double e = 0.0; for (auto v : x) e += (double) v * v; return (float) std::sqrt (e / (double) x.size()); };
            std::vector<float> a, ar, b, br, c, cr;
            render ([] (SE::Params& p) { p.effectOn[SE::Params::eReverb].store (true); p.reverbMix.store (0.0f); p.reverbDry.store (0.0f); }, a, ar, ok);
            render ([] (SE::Params& p) { p.effectOn[SE::Params::eReverb].store (true); p.reverbMix.store (0.5f); p.reverbDry.store (0.0f); }, b, br, ok);
            render ([] (SE::Params& p) { p.effectOn[SE::Params::eReverb].store (true); p.reverbMix.store (0.0f); p.reverbDry.store (1.0f); }, c, cr, ok);
            std::cout << "       reverb levels: dry 0 wet 0 " << level (a) << ", wet only " << level (b) << ", dry only " << level (c) << " (plain " << level (dl) << ")\n";
            CHECK (level (a) < 1.0e-4f && level (b) > 0.005f && std::abs (level (c) - level (dl)) < 0.02f * level (dl),
                   "reverb: DRY 0 + WET 0 is silent, WET alone is the reverb, DRY 100 % alone is the plain sound");
        }
    }

    // poly voices: the limit holds, and goes past the old 128
    {
        auto voicesFor = [] (int limit, int notes)
        {
            EngineRun r;
            r.engine.params.polyVoices.store (limit);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            for (int i = 0; i < notes; ++i) midi.addEvent (juce::MidiMessage::noteOn (1, 30 + i % 60, (juce::uint8) 100), i % 512);
            r.engine.process (buf, midi, nullptr);
            buf.clear();
            juce::MidiBuffer none;
            r.engine.process (buf, none, nullptr);
            return r.engine.activeVoiceCount();
        };
        const int four = voicesFor (4, 10), many = voicesFor (512, 400), def = voicesFor (128, 400);
        std::cout << "       voices: limit 4 -> " << four << ", limit 512 -> " << many << ", limit 128 -> " << def << "\n";
        CHECK (four == 4 && many == 400 && def == 128, "POLY VOICES caps the notes sounding (4, 128) and reaches past 128 (400 of 512)");
    }

    // Loop Sync with more voices than stretchers: the extra ones play unstretched, nothing breaks
    {
        EngineRun r;
        r.engine.params.polyVoices.store (200);
        r.engine.params.loopSyncEnabled.store (true);
        r.engine.params.loopSyncToHost.store (false);
        r.engine.params.loopSyncTargetBPM.store (140.0f);
        juce::AudioBuffer<float> buf (2, 512);
        bool finite = true;
        for (int blk = 0; blk < 6; ++blk)
        {
            juce::MidiBuffer midi;
            if (blk == 0) for (int i = 0; i < 160; ++i) midi.addEvent (juce::MidiMessage::noteOn (1, 40 + i % 40, (juce::uint8) 100), i);
            buf.clear();
            r.engine.process (buf, midi, nullptr);
            for (int i = 0; i < 512; ++i) if (! std::isfinite (buf.getSample (0, i))) finite = false;
        }
        CHECK (finite && r.engine.activeVoiceCount() == 160, "160 Loop Sync voices on 128 stretchers play and stay sane");
    }

    // the vowel's marker: up runs 1..8 again and again, up-down 1..8 and back
    {
        using VF = jay::cayfx::VowelFilter;
        const auto u = VF::place (8.5, false), d1 = VF::place (8.5, true), d2 = VF::place (13.5, true), d3 = VF::place (14.2, true),
                   d0 = VF::place (7.5, true);
        CHECK (u.column == 0 && d0.column == 7 && ! d0.down && d1.column == 6 && d1.down && d1.next == 5 && d2.column == 1 && d3.column == 0 && ! d3.down,
               "the vowel sequencer: up wraps 8 -> 1, up-down turns back at 8 and at 1");
        std::vector<float> lu, ld;
        for (bool upDown : { false, true })
        {
            EngineRun r;
            auto& p = r.engine.params;
            p.effectOn[SE::Params::eVowel].store (true);
            p.vowelMix.store (1.0f);
            p.vowelNote.store (7);                  // 1/32: a column every few milliseconds
            for (int c = 0; c < 8; ++c) p.vowelColumns[(size_t) c].store (c % 5);
            p.vowelUpDown.store (upDown);
            juce::AudioBuffer<float> buf (2, 512);
            for (int blk = 0; blk < 80; ++blk)
            {
                juce::MidiBuffer midi;
                if (blk == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 0);
                buf.clear();
                r.engine.process (buf, midi, nullptr);
                for (int i = 0; i < 512; ++i) (upDown ? ld : lu).push_back (buf.getSample (0, i));
            }
        }
        float d = 0.0f;
        for (size_t i = 0; i < lu.size(); ++i) d += std::abs (lu[i] - ld[i]);
        CHECK (d / (float) lu.size() > 0.002f, "up-down plays the vowels in another order than up");
    }

    // the wah: the whole spectrum goes through, the bell rises with Q
    {
        auto through = [] (float hz, float baseHz, float q)
        {
            jay::cayfx::WahFx wah;
            wah.prepare (48000.0);
            std::vector<float> l (48000), r (48000);
            for (int i = 0; i < 48000; ++i) l[(size_t) i] = r[(size_t) i] = 0.3f * std::sin (juce::MathConstants<float>::twoPi * hz * (float) i / 48000.0f);
            wah.process (l.data(), r.data(), 48000, 0.0f, 1.0f, 0.0f, baseHz, q, 1.0f, 48000.0);
            double e = 0.0;
            for (int i = 24000; i < 48000; ++i) e += (double) l[(size_t) i] * l[(size_t) i];
            return (float) std::sqrt (e / 24000.0) / (0.3f / std::sqrt (2.0f));
        };
        const float low = through (90.0f, 400.0f, 0.6f), high = through (8000.0f, 400.0f, 0.6f);
        const float bell0 = through (1000.0f, 1000.0f, 0.0f), bell1 = through (1000.0f, 1000.0f, 1.0f);
        const float off = through (4000.0f, 1000.0f, 1.0f);
        std::cout << "       wah: 90 Hz x" << low << ", bell at Q 0 x" << bell0 << ", Q 1 x" << bell1 << ", 4 kHz x" << off << "\n";
        CHECK (low > 0.5f, "the wah keeps the low end (90 Hz under a 400 Hz pedal)");
        CHECK (bell1 > 2.5f && bell1 > bell0 * 1.8f && bell0 > 1.0f, "Q raises the wah's bell at the pedal's frequency");
        CHECK (off < bell1 * 0.3f && high < 0.5f, "the high cut above the pedal: highs are darker with the pedal back");
    }
}

// =============================================================================
static void testRegistration()
{
    std::cout << "\n[0] Registration (shared with Sampler Arena)\n";
    auto& reg = jay::Registration::get();
    const auto key = jay::Registration::licenseFile();
    const bool hadKey = key.existsAsFile();
    const auto keyText = hadKey ? key.loadFileAsString() : juce::String();
    std::cout << "       machine ID " << reg.machineId() << ", license " << key.getFullPathName()
              << (hadKey ? " (present)" : " (none)") << ", " << (reg.isRegistered() ? "registered" : "demo") << "\n";

    CHECK (reg.machineId().containsOnly ("0123456789") && reg.machineId().isNotEmpty(), "a numeric machine ID");
    CHECK (key.getParentDirectory().getFileName() == "Sampler Arena" && key.getFileName() == "samplerarena_license.key",
           "Jay reads Sampler Arena's license file");
    if (hadKey) CHECK (reg.isRegistered(), "Sampler Arena's license on this machine registers Jay");

    CHECK (! reg.tryRegister ("12345") && ! reg.tryRegister ("abc") && ! reg.tryRegister (""), "wrong serials are refused");
    CHECK (key.existsAsFile() == hadKey && (! hadKey || key.loadFileAsString() == keyText), "a wrong serial leaves the license file alone");

    // The demo: up to 8 keys a capture, notes in seconds only - and no silence any more
    const bool was = reg.isRegistered();
    reg.setRegisteredForTesting (false);
    {
        JayProcessor demo;
        CHECK ((int) demo.captureSettings.keys.size() == jay::demoMaxKeys, "demo: a new Jay starts with 8 keys");
        std::set<int> twelve;
        for (int n = 36; n < 36 + 12 * 4; n += 4) twelve.insert (n);
        demo.captureSettings.setKeys (twelve);
        juce::String error;
        const bool started = demo.startCapture (error);
        CHECK (! started && error.contains ("8 keys"), "demo: a capture of 12 keys is refused (\"" + error.substring (0, 40) + "...\")");
        demo.captureSettings.setKeys ({ 48, 60, 72 });
        demo.captureSettings.durationInBars = true;
        error = {};
        CHECK (! demo.startCapture (error) && error.contains ("bars"), "demo: notes in bars are refused");
        demo.captureSettings.durationInBars = false;
        demo.captureSettings.overrides[60].customDur = true;
        demo.captureSettings.overrides[60].durInBars = true;
        error = {};
        CHECK (! demo.startCapture (error) && error.contains ("bars"), "demo: a key's own length in bars is refused too");

        reg.setRegisteredForTesting (true);
        demo.captureSettings.setKeys (twelve);
        demo.captureSettings.durationInBars = true;
        error = {};
        demo.startCapture (error);
        CHECK (! error.contains ("demo") && ! error.containsIgnoreCase ("register"), "registered: 12 keys in bars are not limited");
        demo.capture.cancel();
        demo.releaseResources();
    }
    reg.setRegisteredForTesting (was);
}

// =============================================================================
static void testDawProgramAndMidiLink (const juce::File& temp)
{
    std::cout << "\n[9] The DAW's program, and MIDI LINK\n";
    using namespace jay::link;

    // the hidden DAW preset: one program, named, that is the project's state
    {
        JayProcessor p;
        p.sampler.params.filterCutoff.store (1234.0f);
        juce::MemoryBlock a, b;
        p.getStateInformation (a);
        p.getCurrentProgramStateInformation (b);
        p.setCurrentProgram (0);
        CHECK (p.getNumPrograms() == 1 && p.getCurrentProgram() == 0 && p.getProgramName (0) == "Jay"
               && a == b && std::abs (p.sampler.params.filterCutoff.load() - 1234.0f) < 0.01f,
               "one DAW program, \"Jay\": its state is the project's, and choosing it changes nothing");
    }

    JayProcessor p;
    p.prepareToPlay (48000.0, 512);
    auto& map = p.links();
    auto& pr = p.sampler.params;
    map.clearAll();
    const auto rig = mapFileForTesting();

    auto cc = [] (int ch, int n, int v) { Source s; s.kind = srcCc; s.midiCh = ch; s.number = n; juce::ignoreUnused (v); return s; };
    auto note = [] (int n) { Source s; s.kind = srcNote; s.number = n; return s; };
    auto run = [&p] (std::initializer_list<juce::MidiMessage> msgs)
    {
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        int t = 0;
        for (auto& m : msgs) midi.addEvent (m, t++);
        p.processBlock (buf, midi);
        return midi;
    };
    auto target = [] (const char* name, float mn, float mx, bool log, int places)
    {
        Target t; t.name = name; t.label = name; t.mn = mn; t.mx = mx; t.log = log; t.places = places; return t;
    };

    // KNOB on the cutoff (a log range)
    map.assign (cc (0, 21, 0), target ("filterCutoff", 20.0f, 20000.0f, true, 0), kKnob);
    run ({ juce::MidiMessage::controllerEvent (1, 21, 127) });
    const float top = pr.filterCutoff.load();
    run ({ juce::MidiMessage::controllerEvent (1, 21, 0) });
    const float bottom = pr.filterCutoff.load();
    run ({ juce::MidiMessage::controllerEvent (1, 21, 64) });
    const float mid = pr.filterCutoff.load();
    std::cout << "       CC 21 -> cutoff: 127 = " << top << ", 0 = " << bottom << ", 64 = " << mid << "\n";
    CHECK (std::abs (top - 20000.0f) < 1.0f && std::abs (bottom - 20.0f) < 0.01f && mid > 500.0f && mid < 800.0f,
           "KNOB: a controller moves the cutoff over its range (log, as the knob does)");

    // the linked CC plays nothing; an unlinked one passes, and shows in the MIDI LINK window
    juce::MidiBuffer scratch;
    scratch.ensureSize (1024);
    juce::MidiBuffer m1;
    m1.addEvent (juce::MidiMessage::controllerEvent (1, 21, 10), 0);
    m1.addEvent (juce::MidiMessage::controllerEvent (1, 30, 10), 1);
    m1.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 2);
    map.process (m1, scratch);
    const auto shown = unpackLast (map.lastSource());
    CHECK (m1.getNumEvents() == 2 && shown.kind == srcNote && shown.number == 60, "a linked controller is Jay's; the rest pass on, and the last one shows");

    // TOGGLE from a pad on the chorus LED; PUSH from a CC on LFO 1
    map.assign (note (36), target ("effectOn1", 0.0f, 1.0f, false, 2), kToggle);
    pr.effectOn[1].store (false);
    run ({ juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90), juce::MidiMessage::noteOff (1, 36) });
    const bool afterOne = pr.effectOn[1].load();
    run ({ juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90), juce::MidiMessage::noteOff (1, 36) });
    CHECK (afterOne && ! pr.effectOn[1].load(), "TOGGLE: each press of a pad flips the chorus on and off");

    map.assign (cc (0, 64, 0), target ("lfo1On", 0.0f, 1.0f, false, 2), kPush);
    run ({ juce::MidiMessage::controllerEvent (1, 64, 127) });
    const bool held = pr.modLfo[0].on.load();
    run ({ juce::MidiMessage::controllerEvent (1, 64, 0) });
    CHECK (held && ! pr.modLfo[0].on.load(), "PUSH: LFO 1 is on while the pedal is down");

    // a choice steps through its places
    const int types = jay::SamplerEngine::Params::numFilterTypes;
    map.assign (cc (0, 22, 0), target ("filterType", 0.0f, (float) (types - 1), false, types), kKnob);
    run ({ juce::MidiMessage::controllerEvent (1, 22, 127) });
    const int last = pr.filterType.load();
    run ({ juce::MidiMessage::controllerEvent (1, 22, 0) });
    CHECK (last == types - 1 && pr.filterType.load() == 0, "a choice (the filter type) steps through its places");

    // one source, one control: CC 21 moved to the resonance leaves the cutoff
    const int before = map.count();
    map.assign (cc (0, 21, 0), target ("filterReso", 0.0f, 1.0f, false, 0), kKnob);
    CHECK (map.count() == before && map.find (target ("filterCutoff", 0, 1, false, 0)) < 0
           && map.find (target ("filterReso", 0, 1, false, 0)) >= 0, "one source moves one control: linking it again moves it");
    CHECK (map.assign (cc (0, 23, 0), target ("noSuchThing", 0, 1, false, 0), kKnob) < 0, "a parameter Jay does not have cannot be linked");

    // kept in the rig's file and in the project
    CHECK (rig.existsAsFile() && rig.loadFileAsString().contains ("filterReso"), "every change is written to the MIDI map file");
    juce::MemoryBlock state;
    p.getStateInformation (state);
    {
        JayProcessor q;
        const auto rigBefore = rig.loadFileAsString();
        q.setStateInformation (state.getData(), (int) state.getSize());
        pump (200);
        const int n = q.links().count();
        q.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 21, 127), 0);
        q.processBlock (buf, midi);
        CHECK (n == map.count() && std::abs (q.sampler.params.filterReso.load() - 1.0f) < 1.0e-4f,
               "the links come back with the project, and work");
        juce::ignoreUnused (rigBefore);
        q.releaseResources();
    }
    {
        JayProcessor fresh;     // a new Jay starts with the rig's map
        CHECK (fresh.links().count() == map.count(), "a new Jay starts with the MIDI map of this computer");
    }
    map.clearAll();
    p.releaseResources();
    juce::ignoreUnused (temp);
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 4) { std::cout << "JayTests <Jay.vst3> <synth.vst3> <temp folder> [Jay.clap]\n"; return 2; }

    const auto temp = juce::File (juce::String (argv[3]));
    temp.createDirectory();
    jay::link::mapFileForTesting() = temp.getChildFile ("MIDI Map test.jmap");   // never the rig's own
    jay::link::mapFileForTesting().deleteFile();

    testRegistration();
    testVst3Load (juce::File (juce::String (argv[1])));
    if (argc > 4) testClapLoad (juce::File (juce::String (argv[4])));
    testCapture (juce::File (juce::String (argv[2])), temp);
    testVelocityLayers (temp);
    testCapturePresets (temp);
    testPatchFormat (temp);
    testSoundEngine();
    testDawProgramAndMidiLink (temp);

    std::cout << "\n" << (failures == 0 ? "ALL PASSED" : std::to_string (failures) + " FAILED") << "\n";
    return failures == 0 ? 0 : 1;
}
