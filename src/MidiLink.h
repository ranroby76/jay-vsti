// Jay - MIDI LINK: which knob, fader or pad of a MIDI controller moves which control of the Play tab.
//   Zodiak's MIDI link system (Zodiak_VSTI/src/zodiak/ZodiakLink.h), brought to Jay.
//
//   HOW IT IS USED.  Move a control on the hardware: its number shows in the MIDI LINK window at the
//   top of the Play tab. Drag it from there onto any knob, value or switch of the Play tab (an effect's
//   LED too) and drop it: that is the link. A small window then offers how the control is driven
//   (below), CLEAR and CANCEL. Tapping the MIDI LINK window arms its source instead: the next click on
//   a control takes it. A right double-click on a linked control opens the same small window.
//
//   ONE SOURCE, ONE CONTROL: a source linked to a control leaves whatever it moved before, and a
//   control takes one source. A linked source is Jay's: it plays nothing and reaches no synth.
//
//   HOW A SOURCE DRIVES ITS CONTROL (Mode):
//       KNOB    the source's 0..127 across the control's range (a control with places - a choice, a
//               switch - gets them as equal stations: 2 places, 0-63 and 64-127).
//       TOGGLE  each press flips it (a knob: to its top or its bottom). Releases do nothing.
//       PUSH    on while held: press = top, release = bottom.
//   A controller's press is its value crossing 64 upward, its release crossing back. A new link takes
//   KNOB on a control with a range, TOGGLE on a switch (and on anything a key or pad is dropped on).
//
//   WHERE IT IS KEPT: in the DAW project (with everything else), and in the rig's own file
//   (%APPDATA%\Fanan\Jay\MIDI Map.jmap), written at every change - a new Jay starts with it.
//
//   THREADS. The map is atomics: the audio thread finds a source's control and moves it without a lock.
#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <functional>

namespace jay::link
{
    // What a target is: a parameter of the sampler, by its name, and how to read it
    enum ValueType : int { vtFloat = 0, vtInt = 1, vtBool = 2 };

    struct Learnable
    {
        juce::String name;
        void* ptr = nullptr;                 // std::atomic<float / int / bool>*
        int type = vtFloat;
        bool valid() const noexcept { return ptr != nullptr; }
    };

    struct Target
    {
        juce::String name;                   // the parameter (Params' own name, as saved)
        juce::String label;                  // as a person reads it ("Chorus Rate")
        float mn = 0.0f, mx = 1.0f;
        bool log = false;
        int places = 0;                      // 0: a range; else how many stations (a choice, a switch)

        bool valid() const noexcept          { return name.isNotEmpty(); }
        bool sameAs (const Target& o) const  { return name == o.name; }
    };

    enum SourceKind : int { srcNone = 0, srcNote = 1, srcCc = 2 };

    struct Source
    {
        int kind = srcNone, midiCh = 0, number = -1;

        bool valid() const noexcept          { return kind != srcNone && number >= 0; }
        int  key() const noexcept            { return valid() ? (kind << 12) | ((midiCh & 15) << 8) | (number & 127) : -1; }

        static Source fromKey (int k) noexcept
        {
            Source s;
            if (k < 0) return s;
            s.kind = (k >> 12) & 3; s.midiCh = (k >> 8) & 15; s.number = k & 127;
            return s;
        }

        juce::String shortText() const      { return valid() ? (kind == srcCc ? "CC " : "NOTE ") + juce::String (number) : juce::String ("--"); }
        juce::String text() const           { return valid() ? shortText() + "  (MIDI ch " + juce::String (midiCh + 1) + ")" : juce::String ("--"); }
    };

    enum Mode : int { kKnob = 0, kToggle = 1, kPush = 2 };
    inline const char* modeName (int m) noexcept { return m == kToggle ? "TOGGLE" : m == kPush ? "PUSH" : "KNOB"; }

    // The last source seen, for the MIDI LINK window: a count (to tell a new one) | kind | channel | number
    inline int packLast (int count, int kind, int midiCh, int number) noexcept
    {
        return ((count & 0x3FFFF) << 13) | ((kind & 3) << 11) | ((midiCh & 15) << 7) | (number & 127);
    }
    inline Source unpackLast (int word) noexcept
    {
        Source s;
        if (word == 0) return s;
        s.kind = (word >> 11) & 3; s.midiCh = (word >> 7) & 15; s.number = word & 127;
        return s;
    }

    class Map
    {
    public:
        static constexpr int kMaxLinks = 128;

        /** How a parameter's name is found (the processor's list). */
        std::function<Learnable (const juce::String&)> resolve;
        /** Called (message thread) after every change: the rig's file is written. */
        std::function<void()> onChanged;

        // ---- message thread --------------------------------------------------------------------
        int  assign (const Source&, const Target&, int mode);   // its slot, or -1
        void clear (const Target&);
        void clearAll();
        int  find (const Target&) const;
        int  findSource (const Source&) const;
        Source sourceOf (int slot) const;
        int    modeOf (int slot) const;
        void   setMode (int slot, int mode);
        Target targetOf (int slot) const;
        int    count() const;
        int    generation() const noexcept { return gen.load(); }

        std::unique_ptr<juce::XmlElement> toXml() const;
        void fromXml (const juce::XmlElement&, bool tellOnChanged = true);   // replaces the map (a project's: quietly)
        bool save (const juce::File&) const;
        bool load (const juce::File&);

        static int defaultMode (const Target& t, const Source& s)
        {
            return (t.places == 2 || s.kind == srcNote) ? kToggle : kKnob;
        }

        // ---- audio thread ----------------------------------------------------------------------
        /** The linked messages are taken out of `midi` and move their controls; the last source
            seen is kept for the MIDI LINK window. `scratch` must be big enough (prepareToPlay). */
        void process (juce::MidiBuffer& midi, juce::MidiBuffer& scratch) noexcept;
        int lastSource() const noexcept { return last.load (std::memory_order_relaxed); }

    private:
        struct Slot
        {
            std::atomic<int> source { -1 };
            std::atomic<void*> ptr { nullptr };
            std::atomic<int> type { vtFloat }, places { 0 }, mode { kKnob }, prev { 0 };
            std::atomic<float> mn { 0.0f }, mx { 1.0f };
            std::atomic<bool> log { false };
            Target target;                                      // message thread
        };

        void release (int i);
        void changed();
        bool handle (const juce::MidiMessage&) noexcept;
        static void apply (Slot&, int event, int value) noexcept;

        std::array<Slot, kMaxLinks> slots;
        int nextFree = 0;
        std::atomic<int> gen { 0 }, last { 0 };
        int seen = 0;                                           // audio thread
    };

    /** The tests point this elsewhere, so they never touch the rig's own map. */
    inline juce::File& mapFileForTesting() { static juce::File f; return f; }

    /** The rig's map, written at every change. */
    inline juce::File mapFile()
    {
        if (mapFileForTesting() != juce::File()) return mapFileForTesting();
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Fanan").getChildFile ("Jay").getChildFile ("MIDI Map.jmap");
    }
    inline juce::File mapsFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Jay").getChildFile ("MIDI Maps");
    }
    static constexpr const char* kMapExtension = ".jmap";
}
