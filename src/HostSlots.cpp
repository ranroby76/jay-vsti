// Jay - hosted instrument slots
#include "HostSlots.h"

namespace jay
{
    // =========================================================================
    // Formats
    // =========================================================================
    juce::AudioPluginFormatManager& pluginFormats()
    {
        struct F { F() { juce::addDefaultFormatsToManager (m); } juce::AudioPluginFormatManager m; };
        static F f;
        return f.m;
    }

    juce::String pluginFilePatterns()
    {
       #if JUCE_MAC
        return "*.vst3;*.vst;*.component";
       #elif JUCE_WINDOWS
        return JUCE_PLUGINHOST_VST ? "*.vst3;*.dll" : "*.vst3";
       #else
        return JUCE_PLUGINHOST_VST ? "*.vst3;*.so" : "*.vst3";
       #endif
    }

    juce::File defaultPluginFolder()
    {
        auto remembered = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                              .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("last plugin folder.txt");
        if (remembered.existsAsFile())
        {
            juce::File f (remembered.loadFileAsString().trim());
            if (f.isDirectory()) return f;
        }
       #if JUCE_WINDOWS
        return juce::File ("C:\\Program Files\\Common Files\\VST3");
       #elif JUCE_MAC
        return juce::File ("/Library/Audio/Plug-Ins/VST3");
       #else
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".vst3");
       #endif
    }

    namespace
    {
        void rememberPluginFolder (const juce::File& f)
        {
            auto store = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                             .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("last plugin folder.txt");
            store.getParentDirectory().createDirectory();
            store.replaceWithText (f.getParentDirectory().getFullPathName());
        }

        // <name>.vst3\Contents\<arch>\<name>.vst3: the bundle is the plugin
        juce::File normalisePluginFile (const juce::File& chosen)
        {
            for (auto f = chosen.getParentDirectory(); f.exists() && f != f.getParentDirectory(); f = f.getParentDirectory())
                if (f.isDirectory() && f.hasFileExtension ("vst3"))
                    return f;
            return chosen;
        }

        bool findDescription (const juce::File& file, juce::PluginDescription& out, juce::String& error)
        {
            juce::OwnedArray<juce::PluginDescription> found;
            for (auto* format : pluginFormats().getFormats())
                if (format->fileMightContainThisPluginType (file.getFullPathName()))
                    format->findAllTypesForFile (found, file.getFullPathName());

            if (found.isEmpty())
            {
                error = file.getFileName() + " is not a plugin Jay can load.";
                return false;
            }

            out = *found.getFirst();
            for (auto* d : found)
                if (d->isInstrument) { out = *d; break; }

            if (out.name.equalsIgnoreCase ("Jay"))
            {
                error = "Jay cannot be loaded inside itself.";
                return false;
            }
            return true;
        }
    }

    // =========================================================================
    // Editor windows
    // =========================================================================
    class SlotRack::EditorWindow final : public juce::DocumentWindow
    {
    public:
        EditorWindow (SlotRack& r, int i, const juce::String& title)
            : juce::DocumentWindow (title, juce::Colour (0xff2d2d2d),
                                    juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
              rack (r), index (i)
        {
            setUsingNativeTitleBar (true);
            setAlwaysOnTop (true);   // floats over the DAW instead of falling behind it
        }

        ~EditorWindow() override
        {
            if (auto* ed = dynamic_cast<juce::AudioProcessorEditor*> (getContentComponent()))
                if (auto* p = ed->getAudioProcessor())
                    p->editorBeingDeleted (ed);
            clearContentComponent();
        }

        // Places the whole window - title bar and frame included - on the screen holding `centre`.
        // A window taller than the screen keeps its title bar visible so it can always be dragged.
        void placeOnScreen (juce::Point<int> centre)
        {
            auto& displays = juce::Desktop::getInstance().getDisplays();
            const auto* d = displays.getDisplayForPoint (centre.toFloat());
            if (d == nullptr) d = displays.getPrimaryDisplay();
            if (d == nullptr) return;

            const auto area = d->userBounds.toNearestInt();
            const auto frame = frameSize();
            const int w = getWidth() + frame.getLeftAndRight();
            const int h = getHeight() + frame.getTopAndBottom();
            const int x = juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - w), centre.x - w / 2);
            const int y = juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - h), centre.y - h / 2);
            setTopLeftPosition (x + frame.getLeft(), y + frame.getTop());
        }

        // The synth resized its own window: pull it back up/left if it now runs off the screen
        void childBoundsChanged (juce::Component* child) override
        {
            const auto before = getBounds();
            juce::DocumentWindow::childBoundsChanged (child);
            if (getBounds().getHeight() == before.getHeight() && getBounds().getWidth() == before.getWidth()) return;

            const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
            if (d == nullptr) return;
            const auto area = d->userBounds.toNearestInt();
            const auto frame = frameSize();
            const auto outer = frame.addedTo (getBounds());
            const int x = juce::jmax (area.getX(), juce::jmin (outer.getX(), area.getRight() - outer.getWidth()));
            const int y = juce::jmax (area.getY(), juce::jmin (outer.getY(), area.getBottom() - outer.getHeight()));
            if (x != outer.getX() || y != outer.getY())
                setTopLeftPosition (x + frame.getLeft(), y + frame.getTop());
        }

        void closeButtonPressed() override
        {
            juce::MessageManager::callAsync ([&r = rack, i = index, a = std::weak_ptr<bool> (rack.alive)]
            {
                if (! a.expired()) r.closeEditor (i);
            });
        }

    private:
        juce::BorderSize<int> frameSize() const
        {
            if (auto* peer = getPeer())
                if (auto f = peer->getFrameSizeIfPresent())
                    return *f;
            return { 32, 8, 8, 8 };   // a typical Windows title bar and border
        }

        SlotRack& rack;
        int index;
    };

    // =========================================================================
    // Rack
    // =========================================================================
    SlotRack::SlotRack()
    {
        for (auto& s : slots) s = std::make_unique<HostSlot>();
    }

    SlotRack::~SlotRack()
    {
        alive.reset();
        closeAllEditors();
        unloadAll();
    }

    int SlotRack::numLoaded() const
    {
        int n = 0;
        for (auto& s : slots) if (s->isLoaded()) ++n;
        return n;
    }

    int SlotRack::numAudible() const
    {
        int n = 0;
        for (auto& s : slots) if (s->isLoaded() && ! s->muted.load()) ++n;
        return n;
    }

    juce::String SlotRack::audibleNames() const
    {
        juce::StringArray names;
        for (auto& s : slots) if (s->isLoaded() && ! s->muted.load()) names.add (s->name);
        return names.joinIntoString (" + ");
    }

    void SlotRack::prepareSlotBuffers (HostSlot& s) const
    {
        int ch = 2;
        if (s.plugin != nullptr)
            ch = juce::jmax (2, s.plugin->getTotalNumInputChannels(), s.plugin->getTotalNumOutputChannels());
        s.scratch.setSize (ch, juce::jmax (maxBlock, 4096), false, true, false);
        s.midiScratch.ensureSize (32768);   // room for a full note kill
    }

    void SlotRack::preparePlugin (juce::AudioPluginInstance& p) const
    {
        // Prefer a stereo main output where the plugin allows it
        auto layout = p.getBusesLayout();
        if (! layout.outputBuses.isEmpty() && layout.outputBuses.getReference (0) != juce::AudioChannelSet::stereo())
        {
            auto stereo = layout;
            stereo.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
            if (p.checkBusesLayoutSupported (stereo)) p.setBusesLayout (stereo);
        }
        p.setRateAndBufferSizeDetails (sampleRate, maxBlock);
        p.prepareToPlay (sampleRate, maxBlock);
    }

    void SlotRack::prepare (double sr, int block)
    {
        sampleRate = sr > 0 ? sr : 44100.0;
        maxBlock = juce::jmax (32, block);
        for (auto& s : slots)
        {
            const juce::ScopedLock l (s->lock);
            if (s->plugin != nullptr)
            {
                s->plugin->releaseResources();
                preparePlugin (*s->plugin);
            }
            s->lastHead = nullptr;
            prepareSlotBuffers (*s);
        }
    }

    void SlotRack::release()
    {
        for (auto& s : slots)
        {
            const juce::ScopedLock l (s->lock);
            if (s->plugin != nullptr) s->plugin->releaseResources();
        }
    }

    void SlotRack::process (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi, juce::AudioPlayHead* head)
    {
        if (captureActive.load()) return;     // the capture thread owns the plugins

        const int n = out.getNumSamples();
        const bool kill = killRequested.exchange (false);
        for (auto& sp : slots)
        {
            auto& s = *sp;
            const juce::ScopedTryLock tl (s.lock);
            if (! tl.isLocked() || s.plugin == nullptr) { if (kill) s.sendNotesOff.store (true); continue; }
            if (s.muted.load()) continue;

            auto& p = *s.plugin;
            const int ch = juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
            if (ch > s.scratch.getNumChannels() || n > s.scratch.getNumSamples() || ch <= 0) continue;

            juce::AudioBuffer<float> view (s.scratch.getArrayOfWritePointers(), ch, n);
            view.clear();

            s.midiScratch.clear();
            if (s.sendNotesOff.exchange (false) || kill) addKill (s.midiScratch);
            s.midiScratch.addEvents (midi, 0, n, 0);

            if (s.lastHead != head) { p.setPlayHead (head); s.lastHead = head; }
            p.processBlock (view, s.midiScratch);

            const int outs = p.getTotalNumOutputChannels();
            if (outs <= 0) continue;
            const float g = s.gain.load();
            out.addFrom (0, 0, view, 0, 0, n, g);
            if (out.getNumChannels() > 1)
                out.addFrom (1, 0, view, outs > 1 ? 1 : 0, 0, n, g);
        }

        // What the slots now hold
        if (kill) for (auto& ch : held) ch.fill (false);
        for (const auto m : midi)
        {
            const auto msg = m.getMessage();
            const int c = msg.getChannel() - 1;
            if (c < 0 || c >= 16) continue;
            if (msg.isNoteOn())                               held[(size_t) c][(size_t) msg.getNoteNumber()] = true;
            else if (msg.isNoteOff())                         held[(size_t) c][(size_t) msg.getNoteNumber()] = false;
            else if (msg.isAllNotesOff() || msg.isAllSoundOff()) held[(size_t) c].fill (false);
        }
    }

    void SlotRack::addKill (juce::MidiBuffer& m) const
    {
        for (int c = 1; c <= 16; ++c)
        {
            for (int note = 0; note < 128; ++note)
                if (held[(size_t) (c - 1)][(size_t) note])
                    m.addEvent (juce::MidiMessage::noteOff (c, note), 0);
            m.addEvent (juce::MidiMessage::controllerEvent (c, 64, 0), 0);   // sustain pedal up
            m.addEvent (juce::MidiMessage::allNotesOff (c), 0);
            m.addEvent (juce::MidiMessage::allSoundOff (c), 0);
        }
    }

    void SlotRack::install (int index, std::unique_ptr<juce::AudioPluginInstance> instance,
                            const juce::PluginDescription& desc, const juce::File& file)
    {
        auto& s = slot (index);
        closeEditor (index);

        preparePlugin (*instance);
        std::unique_ptr<juce::AudioPluginInstance> old;
        {
            const juce::ScopedLock l (s.lock);
            old = std::move (s.plugin);
            s.plugin = std::move (instance);
            s.description = desc;
            s.file = file;
            s.name = desc.name;
            s.lastHead = nullptr;
            prepareSlotBuffers (s);
        }
        if (old != nullptr) old->releaseResources();
        old.reset();
    }

    void SlotRack::loadAsync (int index, const juce::File& chosen, std::function<void (const juce::String&)> done)
    {
        if (index < 0 || index >= numSlots || captureActive.load()) return;
        auto& s = slot (index);
        if (s.loading.load()) return;

        const auto file = normalisePluginFile (chosen);
        juce::PluginDescription desc;
        juce::String error;
        if (! findDescription (file, desc, error)) { if (done) done (error); return; }

        rememberPluginFolder (file);
        s.loading.store (true);
        changed();

        pluginFormats().createPluginInstanceAsync (desc, sampleRate, maxBlock,
            [this, index, desc, file, done, a = std::weak_ptr<bool> (alive)]
            (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& err)
            {
                if (a.expired()) return;
                slot (index).loading.store (false);
                if (instance == nullptr)
                {
                    changed();
                    if (done) done (err.isNotEmpty() ? err : desc.name + " did not open.");
                    return;
                }
                install (index, std::move (instance), desc, file);
                changed();
                if (done) done ({});
            });
    }

    void SlotRack::unload (int index)
    {
        if (index < 0 || index >= numSlots || captureActive.load()) return;
        auto& s = slot (index);
        closeEditor (index);
        std::unique_ptr<juce::AudioPluginInstance> old;
        {
            const juce::ScopedLock l (s.lock);
            old = std::move (s.plugin);
            s.name = {};
            s.file = juce::File();
            s.description = {};
        }
        if (old != nullptr) old->releaseResources();
        old.reset();
        changed();
    }

    void SlotRack::unloadAll()
    {
        for (int i = 0; i < numSlots; ++i) unload (i);
    }

    void SlotRack::setMuted (int index, bool m)
    {
        auto& s = slot (index);
        if (s.muted.exchange (m) && ! m) s.sendNotesOff.store (true);
    }

    void SlotRack::showEditor (int index, juce::Component* near)
    {
        auto& s = slot (index);
        if (s.plugin == nullptr) return;

        if (auto it = windows.find (index); it != windows.end())
        {
            it->second->setMinimised (false);
            it->second->setVisible (true);
            it->second->toFront (true);
            return;
        }

        auto* editor = s.plugin->createEditorAndMakeActive();
        if (editor == nullptr)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, s.name,
                                                    s.name + " has no window of its own.", "OK");
            return;
        }

        auto w = std::make_unique<EditorWindow> (*this, index, juce::String (index + 1) + ": " + s.name);
        w->setContentOwned (editor, true);
        w->setResizable (editor->isResizable(), false);
        const auto centre = (near != nullptr && near->isShowing()) ? near->getScreenBounds().getCentre()
                          : juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr
                              ? juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.toNearestInt().getCentre()
                              : juce::Point<int> (600, 400);
        w->placeOnScreen (centre);
        w->setVisible (true);
        w->placeOnScreen (centre);   // again, now the native frame is surely its real size
        w->toFront (true);
        windows[index] = std::move (w);
    }

    juce::Component* SlotRack::editorWindow (int index) const
    {
        auto it = windows.find (index);
        return it != windows.end() ? it->second.get() : nullptr;
    }

    void SlotRack::closeEditor (int index)
    {
        if (auto it = windows.find (index); it != windows.end())
        {
            auto w = std::move (it->second);
            windows.erase (it);
            w.reset();
        }
    }

    void SlotRack::closeAllEditors()
    {
        auto all = std::move (windows);
        windows.clear();
        all.clear();
    }

    // =========================================================================
    // State
    // =========================================================================
    juce::ValueTree SlotRack::save() const
    {
        juce::ValueTree vt ("Slots");
        for (int i = 0; i < numSlots; ++i)
        {
            auto& s = slot (i);
            juce::ValueTree st ("Slot");
            st.setProperty ("index", i, nullptr);
            st.setProperty ("muted", s.muted.load(), nullptr);
            st.setProperty ("gain", (double) s.gain.load(), nullptr);
            if (s.plugin != nullptr)
            {
                st.setProperty ("file", s.file.getFullPathName(), nullptr);
                st.setProperty ("name", s.name, nullptr);
                if (auto xml = s.description.createXml())
                    st.setProperty ("desc", xml->toString (juce::XmlElement::TextFormat().singleLine()), nullptr);
                juce::MemoryBlock mb;
                s.plugin->getStateInformation (mb);
                st.setProperty ("state", mb.toBase64Encoding(), nullptr);
            }
            vt.appendChild (st, nullptr);
        }
        return vt;
    }

    void SlotRack::restore (const juce::ValueTree& vt)
    {
        jassert (juce::MessageManager::existsAndIsCurrentThread());
        closeAllEditors();
        unloadAll();

        for (auto st : vt)
        {
            const int i = st.getProperty ("index", -1);
            if (i < 0 || i >= numSlots) continue;
            auto& s = slot (i);
            s.muted.store ((bool) st.getProperty ("muted", false));
            s.gain.store ((float) (double) st.getProperty ("gain", 1.0));

            const juce::File file (st.getProperty ("file").toString());
            if (file == juce::File()) continue;

            juce::PluginDescription desc;
            bool haveDesc = false;
            if (auto xml = juce::parseXML (st.getProperty ("desc").toString()))
                haveDesc = desc.loadFromXml (*xml);

            juce::String error;
            if (! haveDesc && ! findDescription (file, desc, error)) continue;

            auto instance = pluginFormats().createPluginInstance (desc, sampleRate, maxBlock, error);
            if (instance == nullptr && haveDesc && findDescription (file, desc, error))
                instance = pluginFormats().createPluginInstance (desc, sampleRate, maxBlock, error);
            if (instance == nullptr) continue;

            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding (st.getProperty ("state").toString()) && mb.getSize() > 0)
                instance->setStateInformation (mb.getData(), (int) mb.getSize());

            install (i, std::move (instance), desc, file);
        }
        changed();
    }
}
