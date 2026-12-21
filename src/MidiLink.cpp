// Jay - MIDI LINK (MidiLink.h has how it works)
#include "MidiLink.h"

namespace jay::link
{
    // =========================================================================
    // Message thread
    // =========================================================================
    int Map::assign (const Source& s, const Target& t, int mode)
    {
        if (! s.valid() || ! t.valid() || resolve == nullptr) return -1;
        const auto l = resolve (t.name);
        if (! l.valid()) return -1;

        const int key = s.key();
        for (int i = 0; i < kMaxLinks; ++i)
        {
            const int src = slots[(size_t) i].source.load();
            if (src >= 0 && (src == key || slots[(size_t) i].target.sameAs (t))) release (i);
        }

        // a free slot, looked for after the last one used (one just let go of is the last taken
        // again: the audio thread may still be reading it)
        for (int n = 0; n < kMaxLinks; ++n)
        {
            const int i = (nextFree + n) % kMaxLinks;
            auto& sl = slots[(size_t) i];
            if (sl.source.load() >= 0) continue;
            sl.target = t;
            sl.ptr.store (l.ptr);
            sl.type.store (l.type);
            sl.places.store (t.places);
            sl.mn.store (t.mn);
            sl.mx.store (t.mx);
            sl.log.store (t.log);
            sl.mode.store (juce::jlimit (0, 2, mode));
            sl.prev.store (0);
            sl.source.store (key, std::memory_order_release);
            nextFree = (i + 1) % kMaxLinks;
            changed();
            return i;
        }
        return -1;
    }

    void Map::clear (const Target& t)
    {
        bool any = false;
        for (int i = 0; i < kMaxLinks; ++i)
            if (slots[(size_t) i].source.load() >= 0 && slots[(size_t) i].target.sameAs (t)) { release (i); any = true; }
        if (any) changed();
    }

    void Map::clearAll()
    {
        for (int i = 0; i < kMaxLinks; ++i)
            if (slots[(size_t) i].source.load() >= 0) release (i);
        changed();
    }

    int Map::find (const Target& t) const
    {
        for (int i = 0; i < kMaxLinks; ++i)
            if (slots[(size_t) i].source.load() >= 0 && slots[(size_t) i].target.sameAs (t)) return i;
        return -1;
    }

    int Map::findSource (const Source& s) const
    {
        const int key = s.key();
        if (key < 0) return -1;
        for (int i = 0; i < kMaxLinks; ++i)
            if (slots[(size_t) i].source.load() == key) return i;
        return -1;
    }

    Source Map::sourceOf (int slot) const   { return slot >= 0 && slot < kMaxLinks ? Source::fromKey (slots[(size_t) slot].source.load()) : Source(); }
    int    Map::modeOf (int slot) const     { return slot >= 0 && slot < kMaxLinks ? slots[(size_t) slot].mode.load() : kKnob; }
    Target Map::targetOf (int slot) const   { return slot >= 0 && slot < kMaxLinks && slots[(size_t) slot].source.load() >= 0 ? slots[(size_t) slot].target : Target(); }

    void Map::setMode (int slot, int mode)
    {
        if (slot < 0 || slot >= kMaxLinks) return;
        slots[(size_t) slot].mode.store (juce::jlimit (0, 2, mode));
        changed();
    }

    int Map::count() const
    {
        int n = 0;
        for (const auto& s : slots) if (s.source.load() >= 0) ++n;
        return n;
    }

    void Map::release (int i)
    {
        auto& sl = slots[(size_t) i];
        sl.source.store (-1, std::memory_order_release);
    }

    void Map::changed()
    {
        gen.fetch_add (1);
        if (onChanged) onChanged();
    }

    std::unique_ptr<juce::XmlElement> Map::toXml() const
    {
        auto x = std::make_unique<juce::XmlElement> ("JAY_MIDI_MAP");
        for (int i = 0; i < kMaxLinks; ++i)
        {
            const auto& sl = slots[(size_t) i];
            const int src = sl.source.load();
            if (src < 0) continue;
            auto* e = x->createNewChildElement ("LINK");
            e->setAttribute ("source", src);
            e->setAttribute ("mode", sl.mode.load());
            e->setAttribute ("param", sl.target.name);
            e->setAttribute ("label", sl.target.label);
            e->setAttribute ("min", (double) sl.target.mn);
            e->setAttribute ("max", (double) sl.target.mx);
            e->setAttribute ("log", sl.target.log);
            e->setAttribute ("places", sl.target.places);
        }
        return x;
    }

    void Map::fromXml (const juce::XmlElement& x, bool tellOnChanged)
    {
        // quietly: one change at the end
        auto keep = std::move (onChanged);
        onChanged = nullptr;
        for (int i = 0; i < kMaxLinks; ++i)
            if (slots[(size_t) i].source.load() >= 0) release (i);
        for (auto* e : x.getChildWithTagNameIterator ("LINK"))
        {
            Target t;
            t.name = e->getStringAttribute ("param");
            t.label = e->getStringAttribute ("label", t.name);
            t.mn = (float) e->getDoubleAttribute ("min", 0.0);
            t.mx = (float) e->getDoubleAttribute ("max", 1.0);
            t.log = e->getBoolAttribute ("log");
            t.places = e->getIntAttribute ("places");
            assign (Source::fromKey (e->getIntAttribute ("source", -1)), t, e->getIntAttribute ("mode"));
        }
        onChanged = keep;
        if (tellOnChanged) changed(); else gen.fetch_add (1);
    }

    bool Map::save (const juce::File& f) const
    {
        if (auto x = toXml()) { f.getParentDirectory().createDirectory(); return x->writeTo (f); }
        return false;
    }

    bool Map::load (const juce::File& f)
    {
        if (! f.existsAsFile()) return false;
        if (auto x = juce::XmlDocument::parse (f))
            if (x->hasTagName ("JAY_MIDI_MAP")) { fromXml (*x); return true; }
        return false;
    }

    // =========================================================================
    // Audio thread
    // =========================================================================
    namespace { enum Event { evKnob = 0, evPress = 1, evRelease = 2 }; }

    void Map::apply (Slot& sl, int event, int value) noexcept
    {
        auto* p = sl.ptr.load (std::memory_order_acquire);
        if (p == nullptr) return;
        const int type = sl.type.load(), places = sl.places.load();
        const float mn = sl.mn.load(), mx = sl.mx.load();
        const bool lg = sl.log.load() && mn > 0.0f && mx > 0.0f;

        // where it is now, 0..1
        auto now = [&]() -> float
        {
            float v = 0.0f;
            if (type == vtFloat)    v = static_cast<std::atomic<float>*> (p)->load();
            else if (type == vtInt) v = (float) static_cast<std::atomic<int>*> (p)->load();
            else                    return static_cast<std::atomic<bool>*> (p)->load() ? 1.0f : 0.0f;
            if (lg) return std::log (juce::jmax (v, 1.0e-6f) / mn) / std::log (mx / mn);
            return mx != mn ? (v - mn) / (mx - mn) : 0.0f;
        };

        float n;
        switch (event)
        {
            case evKnob:
            {
                value = juce::jlimit (0, 127, value);
                if (places > 1) n = (float) juce::jmin (places - 1, (value * places) >> 7) / (float) (places - 1);
                else            n = (float) value / 127.0f;
                break;
            }
            case evPress:   n = sl.mode.load() == kToggle ? (now() > 0.5f ? 0.0f : 1.0f) : 1.0f; break;
            default:        n = 0.0f; break;
        }
        n = juce::jlimit (0.0f, 1.0f, n);

        if (type == vtBool) { static_cast<std::atomic<bool>*> (p)->store (n >= 0.5f); return; }
        const float v = lg ? mn * std::pow (mx / mn, n) : mn + n * (mx - mn);
        if (type == vtInt) static_cast<std::atomic<int>*> (p)->store (juce::roundToInt (v));
        else               static_cast<std::atomic<float>*> (p)->store (v);
    }

    bool Map::handle (const juce::MidiMessage& m) noexcept
    {
        Source s;
        int value = 0;
        bool on = false, off = false;
        if (m.isController())                     { s.kind = srcCc;   s.number = m.getControllerNumber(); value = m.getControllerValue(); }
        else if (m.isNoteOn())                    { s.kind = srcNote; s.number = m.getNoteNumber(); value = m.getVelocity(); on = true; }
        else if (m.isNoteOff())                   { s.kind = srcNote; s.number = m.getNoteNumber(); off = true; }
        else return false;
        s.midiCh = m.getChannel() - 1;

        if (! off) last.store (packLast (++seen, s.kind, s.midiCh, s.number), std::memory_order_relaxed);

        const int key = s.key();
        for (auto& sl : slots)
        {
            if (sl.source.load (std::memory_order_acquire) != key) continue;
            const int mode = sl.mode.load();
            if (s.kind == srcCc)
            {
                const int prev = sl.prev.exchange (value);
                const bool up = prev < 64 && value >= 64, down = prev >= 64 && value < 64;
                if (mode == kKnob)                  apply (sl, evKnob, value);
                else if (up)                        apply (sl, evPress, value);
                else if (down && mode == kPush)     apply (sl, evRelease, value);
            }
            else if (on)
            {
                if (mode == kKnob) apply (sl, evKnob, value);
                else               apply (sl, evPress, value);
            }
            else if (off && mode == kPush) apply (sl, evRelease, 0);
            return true;            // a linked source plays nothing
        }
        return false;
    }

    void Map::process (juce::MidiBuffer& midi, juce::MidiBuffer& scratch) noexcept
    {
        if (midi.isEmpty()) return;
        scratch.clear();
        bool taken = false;
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (handle (m)) taken = true;
            else scratch.addEvent (m, meta.samplePosition);
        }
        if (taken) midi.swapWith (scratch);
    }
}
