// Jay - built-in manual
#include "Manual.h"
#include "JayLookAndFeel.h"
#include "Version.h"

namespace jay
{
    namespace
    {
        // The chapters (as Grex has them): a row of topic buttons over one topic's text, which is
        // read-only, selectable and copyable - headings in gold, bullets, paragraphs.
        class ManualText final : public juce::Component
        {
        public:
            ManualText()
            {
                const auto titles = ManualWindow::chapterTitles();
                for (int c = 0; c < titles.size(); ++c)
                {
                    auto* b = chapters.add (new juce::TextButton (titles[c]));
                    b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff262626));
                    b->setColour (juce::TextButton::buttonOnColourId, colours::gold.darker (0.2f));
                    b->setColour (juce::TextButton::textColourOffId, juce::Colours::white.withAlpha (0.75f));
                    b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
                    b->onClick = [this, c] { showChapter (c); };
                    addAndMakeVisible (b);
                }

                text.setMultiLine (true, true);
                text.setReadOnly (true);
                text.setCaretVisible (false);
                text.setScrollbarsShown (true);
                text.setPopupMenuEnabled (true);          // right-click: Copy, Select All
                text.setScrollBarThickness (10);
                text.setIndents (18, 14);
                text.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1a1a1a));
                text.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
                text.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
                text.setColour (juce::TextEditor::highlightColourId, colours::gold.withAlpha (0.35f));
                text.setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
                addAndMakeVisible (text);

                hint.setText ("Drag to select, then Ctrl+C (or right-click > Copy).  Ctrl+A selects everything.",
                              juce::dontSendNotification);
                hint.setFont (juce::Font (juce::FontOptions (11.5f)));
                hint.setColour (juce::Label::textColourId, colours::textDim);
                addAndMakeVisible (hint);
                showChapter (0);
                setSize (820, 700);
            }

            void showChapter (int c)
            {
                chapter = juce::jlimit (0, juce::jmax (0, chapters.size() - 1), c);
                for (int i = 0; i < chapters.size(); ++i) chapters[i]->setToggleState (i == chapter, juce::dontSendNotification);
                text.clear();
                fill (ManualWindow::chapterText (chapter));
            }
            int currentChapter() const { return chapter; }

            void resized() override
            {
                auto r = getLocalBounds();
                // the topics: two rows, as many across as it takes
                const int perRow = (chapters.size() + 1) / 2, rowH = 28;
                auto sel = r.removeFromTop (rowH * 2 + 14).reduced (8, 6);
                for (int row = 0; row < 2; ++row)
                {
                    auto line = sel.removeFromTop (rowH - 2);
                    sel.removeFromTop (2);
                    const float bw = (float) line.getWidth() / (float) perRow;
                    for (int col = 0; col < perRow; ++col)
                    {
                        const int i = row * perRow + col;
                        if (i >= chapters.size()) break;
                        chapters[i]->setBounds (juce::Rectangle<float> ((float) line.getX() + col * bw, (float) line.getY(), bw, (float) line.getHeight())
                                                    .toNearestInt().reduced (2, 0));
                    }
                }
                hint.setBounds (r.removeFromBottom (24).reduced (12, 2));
                text.setBounds (r);
            }

            void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff141414)); }

        private:
            juce::OwnedArray<juce::TextButton> chapters;
            int chapter = 0;
            juce::TextEditor text;
            juce::Label hint;

            void add (const juce::String& s, float size, bool bold, juce::Colour c)
            {
                text.setFont (juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)));
                text.setColour (juce::TextEditor::textColourId, c);
                text.insertTextAtCaret (s);
            }

            // "# Heading", "- bullet", blank line = paragraph break; other lines join the block above
            void fill (const juce::String& src)
            {
                juce::StringArray blocks;
                juce::String current;
                for (auto line : juce::StringArray::fromLines (src))
                {
                    const auto t = line.trim();
                    if (t.startsWith ("@")) continue;     // a chapter's title (on its button)
                    const bool starts = t.startsWith ("#") || t.startsWith ("- ");
                    if (t.isEmpty() || starts)
                    {
                        if (current.isNotEmpty()) blocks.add (current);
                        current = t;
                        if (t.isEmpty()) { blocks.add ({}); current = {}; }
                    }
                    else current = current.isEmpty() ? t : current + " " + t;
                }
                if (current.isNotEmpty()) blocks.add (current);

                // 0 heading, 1 bullet, 2 paragraph: a small gap between blocks, none inside a list
                int prev = -1;
                for (auto& b : blocks)
                {
                    if (b.isEmpty()) continue;
                    const int kind = b.startsWith ("#") ? 0 : b.startsWith ("- ") ? 1 : 2;
                    if (kind == 0)
                    {
                        if (prev >= 0) add ("\n", 9.0f, false, colours::text);
                        add (b.trimCharactersAtStart ("# ").toUpperCase() + "\n", 16.0f, true, colours::gold);
                    }
                    else
                    {
                        if (prev > 0 && ! (kind == 1 && prev == 1)) add ("\n", 6.0f, false, colours::text);
                        if (kind == 1)
                            add (juce::String (juce::CharPointer_UTF8 ("  \xe2\x80\xa2  ")) + b.substring (2) + "\n", 14.0f, false, juce::Colour (0xffc8c8c8));
                        else
                            add (b + "\n", 14.0f, false, juce::Colour (0xffc8c8c8));
                    }
                    prev = kind;
                }
                text.moveCaretToTop (false);
            }
        };
    }

    ManualWindow::ManualWindow (std::function<void()> cb)
        : juce::DocumentWindow ("Jay " JAY_VERSION " - Manual", juce::Colour (0xff1a1a1a),
                                juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
          onClose (std::move (cb))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new ManualText(), true);
        setResizable (true, false);
        setResizeLimits (420, 300, 2000, 2000);
       #if ! JUCE_MAC
        setAlwaysOnTop (true);
       #endif
        juce::Rectangle<int> area (0, 0, 1200, 800);
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            area = d->userBounds.toNearestInt().reduced (40);
        centreWithSize (juce::jlimit (320, juce::jmax (320, area.getWidth()), getWidth()),
                        juce::jlimit (240, juce::jmax (240, area.getHeight()), getHeight()));
        setVisible (true);
    }

    void ManualWindow::closeButtonPressed()
    {
        if (onClose) juce::MessageManager::callAsync (onClose);
    }

    juce::StringArray ManualWindow::chapterTitles()
    {
        juce::StringArray t;
        for (auto line : juce::StringArray::fromLines (manualText()))
            if (line.startsWith ("@ ")) t.add (line.substring (2).trim());
        return t;
    }

    juce::String ManualWindow::chapterText (int index)
    {
        juce::String out;
        int at = -1;
        for (auto line : juce::StringArray::fromLines (manualText()))
        {
            if (line.startsWith ("@ ")) { ++at; continue; }
            if (at == index) out << line << "\n";
        }
        return out;
    }

    juce::String ManualWindow::manualText()
    {
        return R"TXT(
@ WELCOME
# What Jay is

Jay turns the synths you already own into sampled instruments, right inside your DAW. Load up to 8 VSTi
synths, pick the keys you want, press CAPTURE, and Jay plays every note through them, records the result
and builds a playable multisampled instrument from it - a patch. The Play tab then plays that patch with all
the controls of the Fanan SFZ Player.

Why sample a synth? A sampled instrument uses a fraction of the CPU, loads the same everywhere, never
changes when the synth is updated, and can be shared as a single patch file (.frb) or as an SFZ with WAV files.

# Quick start

- Capture tab: click Load in slot 1 and choose the synth's file (.vst3, or a VST 2 .dll).
- Its window opens. Choose the patch you want to sample.
- Play your MIDI keyboard: what you hear is exactly what will be captured.
- In the capture panel, open KEYS and click the keys to sample (or use Fill), and give it a Patch name.
- Press CAPTURE. When it is done, Jay switches to the Play tab and plays the new instrument.
- The capture is kept inside your DAW project, and also saved as a patch (.frb) in the samples folder.

# The screen

The header has the CAPTURE and PLAY tabs in the middle. The tab you are on decides what you hear: on
CAPTURE your MIDI plays the synths live, on PLAY it plays the sampled instrument. The status line on the
right tells you what Jay last did (saves and loads too), and MANUAL opens this window.

The keyboard along the bottom plays whatever the open tab plays, so you can test without a MIDI keyboard.

@ SYNTH SLOTS
# Synth slots

There are 8 slots. Every slot that holds a synth and is not muted plays live, and everything you hear is
captured together, as ONE instrument. Layering two synths is as easy as loading both and leaving both
unmuted.

- Load: choose a synth file. Jay does not scan your plugin folders - it loads exactly the file you pick,
  so it starts instantly. Jay remembers the last folder you used.
- The name button opens the synth's window (or loads one into an empty slot).
- Edit: opens the synth's own window. These windows float above the DAW and have minimise and close buttons.
- M: mutes the slot. Muted slots are not heard and not captured.
- The slider sets the slot's level in the mix (and in the capture).
- X: removes the synth from the slot.

@ KEYS
# Keys tab - the sampling keyboard

The keys you choose here are the notes that get sampled. The coloured boxes above the keys show the zone
each sample will cover when you play the instrument.

- Click a key to choose it, click it again to remove it. Drag across keys to choose (or remove) many at once.
- Right-click a key to hear the synths play it. Higher on the key plays softer, lower plays louder.
  Drag with the right button held to glide across the keys.
- Drag a yellow bar to move the edge between two zones. Each zone always keeps its own key.
- Fill: chooses keys from the lowest to the highest chosen key (C2 to C7 when fewer than two are chosen)
  every key, every 2nd, 3rd, 4th or 6th key, or octaves.
- Clear keys: removes every key and every key's own settings.

A sample covers up to 3 keys below its own key, and up to the next sample. With Fill key gaps on, the lowest
sample reaches down to key 0 and the highest up to key 127.

# The E button - one key's own settings

Every chosen key has a small E button. It opens that key's own settings. A key with its own settings turns
a darker green and its E button turns gold. Anything not ticked follows the Settings tab.

- Own velocity layers: give this key its own layers. It starts from a copy of the Settings tab's layers.
  Each layer has a lowest and a highest velocity, and is recorded at its highest velocity. + Layer splits
  the top layer in two (up to 8), X removes one, Even split spreads them evenly again. Untick it and the
  key follows the Settings tab again (the panel shows which layers that means).
- Own note length: how long this key is held, in seconds or in bars.
- Key shift: the synth plays this key, but the sample is placed on another key. Use it to move drum sounds
  onto the keys you want, or to put a sample where there is no room for it.
- File name: replaces "<name>_<note>" in this key's file names (velocity, round robin and tempo are still added).
- Reset this key: back to the Settings tab's values.

@ SETTINGS
# Settings tab

One column of boxes - Timing, Layers, Recording, Keys and samples, Samples folder - that scrolls when the
window is short.

- Note length: how long each note is held before its release. The list beside the slider picks Seconds
  or Bars. In bars it follows the
  capture tempo and the time signature, and the instrument is set up as a tempo loop (see Loop Sync below).
- Time signature: beats per bar, for lengths in bars and for the synths' clock.
- Synth tempo: the tempo the synths see during the capture (tempo-synced arpeggios, gates and LFOs).
  Host tempo uses your song's tempo.
- BPM layers: capture everything once per tempo, for example 80, 120, 160. Separate the values with
  commas. Leave it empty for a single pass at the synth tempo. See BPM layers below.
- Velocity layers: how many velocity layers every key gets. Moving the slider spreads them evenly over
  1-127. Each layer is recorded at its highest velocity.
- Edit (next to the slider, with 2 or more layers): set the lowest and highest velocity of every layer,
  add or remove layers, or spread them evenly again - the same editor as the E button. These layers go to
  every chosen key, except the keys whose E panel has Own velocity layers ticked: those keep their own.
  The Edit button turns gold when the layers are not an even split. Moving the slider afterwards spreads
  the new number of layers evenly again.
- Round robins: records every note 1 to 4 times. The sampler then takes turns, so repeated notes sound
  less mechanical (useful for synths with random or analog-style variation).
- MIDI channel: the channel the notes are sent on.
- Channels: Stereo, Mono (Left) - only the left channel, or Mono (L+R mix) - both channels summed to one.
  Mono halves the memory and the file sizes.
- Speed: Turbo renders as fast as the synths can go - usually many times faster than real time. Real-time
  plays every note at normal speed, for synths that misbehave when rendered faster; the synths' windows can
  stay open while it runs.
- Max release tail: how long Jay waits for the sound to die away after a note is released, at most.
- Silence below: the level that counts as silence. It ends each recording and trims the samples.
- Don't use key ranges: every sample plays only on its own key, at its own pitch. For drum kits, effects
  and chord stabs.
- Fill key gaps: the lowest and highest samples stretch to the ends of the keyboard.
- Normalize: one gain for the whole instrument, so the loudest sample peaks at -1 dB. The level differences
  between velocity layers and between keys are kept.
- Trim start: cuts the silence before each sample (not for notes in bars, where the timing matters).
- Auto loop: finds a crossfaded sustain loop in every sample, so notes can be held longer than they were
  recorded. Works best on steady sounds (pads, organs, strings).
- Unload synths after: removes the synths when the capture is done, to free CPU and memory.
- Samples folder: where captures and exports are saved. Choose... picks another folder; Jay remembers it.
  Open samples folder shows it in Explorer.
- Save every capture to the folder: writes each capture there as a patch (.frb), named after the
  instrument. Files are never overwritten - a number is added to the name instead.

# Capture presets

Save preset and Load preset sit at the top right of the capture panel. A preset keeps every capture setting:
the chosen keys, each key's own E settings, dragged zone edges, the global velocity layers and everything on
the Settings tab. Use them for setups you capture again and again - a drum layout, an 88-key piano with 4
velocity layers, a 4-bar loop at three tempos.

- Save preset: writes a .jaypreset file (named after the instrument to start with).
- Load preset: puts all of those settings back. The Patch name is kept, and so are the samples folder
  and the loaded synths.
- Presets live in Documents\Fanan\Jay\Capture Presets; Jay remembers the last folder you used.
- Your DAW project also keeps the capture settings, so a preset is only needed to reuse them elsewhere.

@ CAPTURING
# Capturing

The line above the CAPTURE button tells you how many samples the capture will make, how much audio that is
at most, and which synths are layered. Press CAPTURE to start; Cancel stops it and keeps the instrument you
had. While a capture runs the synths are not heard live.

When it is done, Jay trims, normalises and loops the samples, builds the instrument and switches to the
Play tab. The sampler starts with the amp envelope wide open, so you hear the synth's own attack and release.

@ PLAY TAB
# Play tab

The Play tab is the Fanan SFZ Player engine with Cayman's filters, effects and mod matrix, laid out as a
hardware panel: knobs on a red plate, and black glass round it - a band across the top for the patch, a
column down the right for the voice, Loop Sync and the matrix, and a band along the bottom for the
effects. What it plays is a patch: one .frb file that holds the samples and every setting on this tab
(envelopes, filter, unison, analog, LFOs, effects, matrix, voice, Loop Sync...).

The glass band across the top:
- Load Patch: opens a patch - the samples and the settings come back exactly as they were saved. Other
  Fanan blobs open too; a blob with several presets brings no settings, and the arrows either side of the
  name (or a click on the name, for a list) step through its presets.
- Save: saves the current settings and the samples into the current patch file, at once. A new capture
  is already saved as a patch in the samples folder, so Save updates that file. When there is no patch
  file yet, it asks for a name.
- Save As: saves a new patch file under a new name; that file becomes the current patch. The old file
  stays as it was. A patch is always named after its file.
- Export SFZ: writes the instrument as an .sfz with a folder of 24-bit WAV files.
- The window in the middle shows the patch's name and what it holds.

Patches are written next to the target first, so a save that fails or is cut off never damages the patch.
The samples inside are 16-bit, and saving a patch again never changes them. The SFZ Player opens Jay
patches too (it plays the samples and ignores Jay's settings).

)TXT" R"TXT(The plate:
- Amp Envelope: attack, hold, decay, sustain, release, and Velocity - how much velocity changes the volume.
- Filter: the type in the black niche, cutoff, resonance and key tracking. The types are Cayman's 17:
  LP, HP and BP at 12 or 24 dB, Notch, Peak, Low Shelf, High Shelf, Dirty LP, Ladder, Formant (a vowel),
  Comb + and Comb -, Phaser and Acid. The arrows step through them; a click on the name gives the list.
- Filter Envelope: the filter's own envelope; Amount sets how far, up or down, it moves the cutoff.
- Pitch Envelope, Pitch: the pitch envelope (Depth in semitones), bend range, key tracking and
  velocity-to-pitch.
- Output: the volume.
- Unison: Voices plays that many copies of the sample together (1 = off), Detune tunes them apart (in
  cents) and Spread places them across the stereo. Not with Loop Sync.
- Analog: Heat makes every note drift a little in pitch and gives it its own cutoff and level, and runs
  the output warm and slightly saturated, as a valve stage would. Drive pushes each voice into Cayman's
  warm clip, before the filter. Sub Osc adds a sine an octave under each note, before the drive and the
  filter.

Knob colours: grey for times and rates, gold for levels and amounts, black for the rest. Drag a knob up
and down (the mouse wheel only scrolls); while the mouse is on it, its name turns into its value.

@ VOICE & MATRIX
# Voice, Sync and Matrix

The glass column has three tabs:
- Voice: Poly or Mono; in Mono, what happens to a held note when a newer one is let go (Hold Stolen,
  Retrig New, Retrig Stolen), and the glide time. Octave shifts everything by octaves. Poly Voices is how
  many notes can sound at once, up to 512 (click it for a list, or drag); when more are played, the
  oldest is let go. Playing shows the
  voices sounding now and the BPM layer playing.
- Sync: Loop Sync, see below. Loop BPM is the tempo the loops were played at, Bars how long a loop is,
  Target BPM the tempo to play them at when Host Tempo is off.
- Matrix: sends LFO 1 and LFO 2 to knobs. Pick an LFO on the left, then click the knobs it should play;
  they light up. The LFO's Matrix Amt knob (on its page in the effects band) sets how far it moves them
  - at 100 %, half the knob's travel either way. A knob being moved shows it: the pointer swings, and a
  white notch marks where the knob itself is set. It can play the cutoff, resonance, envelope amount, key
  tracking, the amp envelope, velocity, volume, and the chorus, phaser and delay mixes, the reverb's
  wet level and the wah's frequency.

The value windows on the glass: drag up and down, or double-click to type a value.

@ EFFECTS
# Effects

The effects band, along the bottom, is Cayman's effects section and the two LFOs. A grey tab per page:
click a name to see its page, and click the red LED on a tab to switch that effect or LFO on or off (a
glowing LED: on). A switched-on effect starts at a mix you can hear. The effects run after the voices, in
this order:
- LFO 1, LFO 2: Wave (sine, triangle, square, random and Cayman's wavetables), Rate - or, with Sync on, a
  note value in time with the song. An LFO moves only the knobs the matrix sends it to (the Matrix tab),
  by its Matrix Amt; Delay fades it in when a note starts from silence. Older patches and SFZs: an amp
  LFO comes in as an LFO sent to Volume, a filter LFO as one sent to Cutoff, and a pitch LFO as the
  Vibration at its rate and depth.
- Vibration: a vibrato (in cents) and a tremolo with their own rate. The mod wheel adds up to 50 cents
  of vibrato, even with the LED off.
- Chorus: Classic or Super. Classic is a Juno-style chorus: Rate, Depth, Mix. Super is a supersaw made out of
  any sound: it holds 2 to 8 copies of it a few cents apart (closer in the middle, wider at the edges, like
  a JP-8000), so they beat against each other and never come back into tune, panned left and right in
  turn. Rate is a slow drift that keeps it breathing, Detune how far apart the copies are (3 to 40 cents),
  Voices how many, Spread how wide, Mix how much. The lows stay in the middle and out of it. Patches made
  before Super open on Classic.
- Phaser: rate, depth, feedback, mix.
- Wah: an envelope wah with its own LFO, over the full range: the whole sound goes through, and a
  resonant bell sweeps across it between a gentle low cut and high cut that follow it (dark and full with
  the pedal back, bright with it forward). Sens is how far the sound's own level opens it, Rate and Depth
  the LFO, Freq where it sits, Q how high and narrow the bell is, Mix how much of it you hear.
- Vowel: eight columns, a vowel each (A E O U I) - drag the dots. A marker steps across the columns in
  time with the song (Rate: how long it stays in each); Morph glides from vowel to vowel, Jump changes at
  once. Up runs the columns 1 to 8 over and over; Up-Down runs 1 to 8 and back down. Under the columns is
a 16-step gate, two steps a column: click a step to close it, and Gate sets
  how far a closed step turns the sound down. The gate's steps follow the marker, backwards on the way down.
- Delay: a ping-pong delay. Time in milliseconds, or with Sync on a note value; Feedback, Tone (how dark
  the echoes get), Mix.
- Reverb: Grex's reverb. Hall is a small room at low Size and a big hall at high Size; Plate is bright
  and dense from the start. Size, Damp (how fast the highs die), Pre (the pre-delay), Dry (the
  sound itself, 100 % = untouched) and Wet (the reverb added to it) - two levels, not one mix.

Export SFZ writes the samples and the SFZ Player's own settings: an LFO sent to Cutoff or Volume as its
filter or amp LFO, and the Vibration as its pitch LFO; the effects, the matrix, unison, the analog side and the filter types SFZ has no word for
(Phaser) stay in Jay.

)TXT" R"TXT(@ LOOP SYNC
# BPM layers and Loop Sync

When a sound depends on tempo - an arpeggio, a gated pad, a synced LFO - capture it with Note length in
Bars. The instrument is then a tempo loop, and Loop Sync on the Play tab stretches it to the song's tempo
without changing its pitch.

Stretching works best over small tempo changes. With BPM layers you capture the sound at several tempos;
the Play tab always plays the layer captured nearest the song's tempo and stretches only the difference.
The Playing window on the glass shows which layer is playing.

A patch keeps every tempo together: Load Patch brings all of them back, so the nearest-tempo choice keeps
working. (In the SFZ Player the same patch shows one preset per tempo, "Name 120 bpm".) Export SFZ writes
one .sfz per tempo ("Name 120bpm.sfz") that share one folder of samples.

)TXT" R"TXT(@ MIDI LINK
# MIDI LINK: your controller's knobs on Jay's

Any knob, value or switch of the Play tab can be moved from a MIDI controller - the effects' LEDs too.
This is Zodiak's MIDI link, done the same way: by drag and drop.

- Move a knob, fader or pad on your controller. Its number shows in the MIDI LINK window, at the top of
  the Play tab, beside Export SFZ ("CC 21", with its MIDI channel).
- Drag it from there onto a control and drop it. That is the link, made and kept. While you drag, every
  control that can take it is outlined; the one under the mouse lights up.
- Or click the MIDI LINK window (it lights up), then click the control.
- A small window then shows the link: KNOB, TOGGLE or PUSH, CLEAR, and CANCEL (which puts back what was
  there before the drop).
- A linked control shows its source in a small badge in its corner ("CC21"). Right double-click it to
  open its link again, to change it or clear it.

How a source drives its control:
- KNOB: the controller's travel moves it across its range. A choice (a filter type, a wave, Hall or
  Plate) steps through its places at equal points of the travel.
- TOGGLE: each press flips it - a switch on or off, a knob to its top or its bottom. A new link takes
  TOGGLE on a switch, or when a key or pad was dropped.
- PUSH: on while held.

One source moves one control, and a control takes one source: linking a source again moves it to the
new control. A linked controller is Jay's - it plays nothing and reaches no synth.

The links are kept in the DAW project, and in the MIDI map on this computer
(%APPDATA%\Fanan\Jay\MIDI Map.jmap), written at every change - a new Jay starts with it. Right-click the
MIDI LINK window for every link (click one to forget it), Save map as / Load map (named maps for
different controllers, in Documents\Jay\MIDI Maps) and Clear all links.

@ PROJECT & TIPS
# Your DAW project

Everything is saved with the project: the synths in the slots (with their patches), the capture settings,
the keys and their own settings, the sampler's settings and the captured instrument itself (stored losslessly
as FLAC inside the project). A patch loaded from a file is reloaded from that file, and Save still
knows which file it is.

The DAW's own preset list shows a single program, "Jay". It is there so the DAW has a program to keep
the project's state in (some hosts save or recall nothing without one): saving it in the DAW's preset
browser saves everything above, and choosing it changes nothing. Jay's real presets are its patches and
capture presets. The MIDI links are kept with the project too.

# Tips

- Capture what you hear: check the sound on the Capture tab first, including the synth's effects.
- Tails: a long reverb needs a longer Max release tail; turn the synth's reverb off if you would rather
  add one in the DAW.
- Fewer samples, smaller instrument: every 3rd or 4th key is plenty for most synths; use every key for
  sounds that change a lot across the keyboard.
- Velocity layers only help when the patch responds to velocity.
- If a synth sounds wrong in Turbo, capture it in Real-time.
- Jay cannot load itself into a slot.

@ REGISTRATION
# Registration

Jay and Sampler Arena share one registration (they come in one pack). Click REGISTER in the header:
it shows your Machine ID (Copy ID puts it on the clipboard). Send it to us with your purchase, then enter
the serial you get and click Register. The lamp on the button turns green.

- One serial unlocks both: registering Jay registers Sampler Arena on this machine, and the other way round.
- Unregistered (demo), a capture takes up to 8 keys, and notes in bars (tempo loops) are off - the
  note length is in seconds. Everything else works, and plays without a break.
- The serial is made for one machine: a new computer (or a new system drive) needs a new one.

@ TROUBLESHOOTING
# Troubleshooting

- "Every take was silent": the synth made no sound. Check that you hear it on the Capture tab, that the
  MIDI channel matches the synth, and that Silence below is not set too high.
- A synth does not load: Jay loads the file you choose. Make sure it is a 64-bit instrument (.vst3, or a
  VST 2 .dll), and not an effect.
- Notes cut off early: raise Max release tail, or lower Silence below.
- Clicks at loop points: turn Auto loop off for sounds that keep changing.
)TXT";
    }
}
