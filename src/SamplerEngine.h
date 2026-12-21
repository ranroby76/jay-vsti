// Jay - the sampler engine (Play tab).
// Taken from the SFZ Player (Sampler Arena) engine: AHDSR amp / filter / pitch
// envelopes, SVF filter with keytrack, poly + 3 mono modes, portamento,
// pitch bend, octave, Loop Sync (WSOLA tempo stretch).
// From Cayman: its 17 filter types (CaymanFilters.h), its effects after the voices - Grex's chorus,
// phaser and auto-wah (GrexFx.h), Grex's current hall / plate reverb (GrexReverb.h), the vowel filter with its gate and the ping-pong delay
// (CaymanFx.h) - each switched by its lamp; the vibration (vibrato and tremolo, the mod wheel adding
// vibrato); two LFOs that move the knobs through a matrix; the
// synth's unison stack, drive and sub; and an analog heat (drift and a warm output stage).
// New in Jay: instruments are swapped whole under a lock (no half-loaded state),
// MIDI is sample accurate, round robins (seq_length/seq_position), velocity
// tracking amount, pitch keytrack / veltrack, pitch envelope release.
#pragma once

#include <JuceHeader.h>
#include "Instrument.h"
#include "CaymanFilters.h"
#include "CaymanFx.h"
#if defined (_MSC_VER)
 #pragma warning (push)
 #pragma warning (disable: 4189)     // a local Grex never reads (the file is kept as Cayman has it)
#endif
#include "GrexFx.h"
#include "GrexReverb.h"
#if defined (_MSC_VER)
 #pragma warning (pop)
#endif
#include <array>
#include <atomic>
#include <vector>

namespace jay
{
    class SamplerEngine
    {
    public:
        // ---- Parameters (same names and units as the SFZ Player) -------------
        struct Params
        {
            std::atomic<float> ampAttack { 10.0f }, ampHold { 0.0f }, ampDecay { 200.0f },
                               ampSustain { 1.0f }, ampRelease { 300.0f };
            std::atomic<float> ampVeltrack { 1.0f };                   // 0..1

            // The filter's type: Cayman's 17 (caymanflt::names). The first SFZ Player four map onto
            // LP 12, HP 12, BP 12 and Notch.
            enum FilterType { LowPass = 0, LowPass24, HighPass, HighPass24, BandPass, BandPass24, Notch };
            static constexpr int numFilterTypes = caymanflt::numTypes;
            std::atomic<int>   filterType { LowPass };
            std::atomic<float> filterCutoff { 20000.0f }, filterReso { 0.0f }, filterKeytrack { 0.0f };

            std::atomic<float> filtAttack { 10.0f }, filtHold { 0.0f }, filtDecay { 200.0f },
                               filtSustain { 1.0f }, filtRelease { 300.0f }, filtEnvAmount { 0.0f };

            std::atomic<int>   octaveOffset { 0 };
            enum PlayMode { Poly = 0, Mono = 1 };
            std::atomic<int>   playMode { Poly };
            std::atomic<bool>  monoHoldStolen { true }, monoRetrigNew { false }, monoRetrigStolen { false };
            std::atomic<float> portamentoTime { 100.0f };
            std::atomic<float> masterVolume { 1.0f };
            std::atomic<float> pitchBendRange { 2.0f };

            std::atomic<float> pitchAttack { 0.0f }, pitchHold { 0.0f }, pitchDecay { 0.0f },
                               pitchSustain { 0.0f }, pitchRelease { 0.0f }, pitchEnvDepth { 0.0f };
            std::atomic<float> pitchKeytrack { 100.0f };               // cents per key
            std::atomic<float> pitchVeltrack { 0.0f };                 // cents at velocity 127

            // ---- Unison: copies of the sample, detuned and spread across the stereo (Cayman's stack)
            std::atomic<int>   unison { 1 };                     // 1..maxUnison
            std::atomic<float> unisonDetune { 20.0f }, unisonSpread { 0.5f };   // cents, 0..1

            // ---- The analog side: heat (drift and a warm output stage), drive (Cayman's, in each
            //      voice before the filter), a sine an octave down
            std::atomic<float> heat { 0.0f }, drive { 0.0f }, subLevel { 0.0f };   // 0..1

            std::atomic<bool>  loopSyncEnabled { false };
            std::atomic<float> loopSyncOrigBPM { 120.0f }, loopSyncBars { 1.0f }, loopSyncTargetBPM { 120.0f };
            std::atomic<bool>  loopSyncToHost { true };

            // ---- Cayman's effects, in their order after the voices, each switched on and off by its
            //      lamp (effectOn) - the mixes start where a switched-on effect is heard
            enum Effect { eVibration, eChorus, ePhaser, eWah, eVowel, eDelay, eReverb, numEffects };
            std::array<std::atomic<bool>, numEffects> effectOn {};
            std::atomic<float> chorusRate { 0.25f }, chorusDepth { 0.6f }, chorusMix { 0.5f };               // 0..1
            std::atomic<float> chorusVoices { 6.0f }, chorusSpread { 0.8f };   // SUPER: copies 2..8, width 0..1
            std::atomic<int>   chorusMode { 1 };                               // 0 classic (Juno), 1 super (supersaw)
            std::atomic<float> phaserRate { 0.5f }, phaserDepth { 0.8f }, phaserFeedback { 0.5f }, phaserMix { 0.5f };   // Hz, 0..1, 0..0.9, 0..1
            std::atomic<float> wahSens { 0.5f }, wahFreq { 400.0f }, wahQ { 0.6f }, wahRate { 1.0f }, wahDepth { 0.6f }, wahMix { 1.0f };
            std::array<std::atomic<int>, 8> vowelColumns { 0, 1, 2, 3, 4, 3, 2, 1 };                     // A E O U I
            std::atomic<int>   vowelNote { 4 };                  // a column's length: noteNames
            std::atomic<bool>  vowelJump { true };               // jump to a column's vowel, else morph
            std::atomic<bool>  vowelUpDown { false };            // the marker runs 1..8 and back (else 1..8, 1..8)
            std::atomic<int>   reverbAlgo { 0 };                 // Grex's reverb: 0 hall / room, 1 plate
            std::atomic<int>   polyVoices { 128 };               // the most notes at once (poly)
            std::atomic<float> vowelRes { 0.5f }, vowelMix { 0.7f }, vowelGate { 1.0f };
            std::atomic<int>   gateSteps { 0xffff };             // the gate's 16 steps, a bit each (all open)
            std::atomic<float> delayTime { 375.0f }, delayFeedback { 0.45f }, delayTone { 5000.0f }, delayMix { 0.3f };   // ms, 0..0.95, Hz
            std::atomic<bool>  delaySync { false };
            std::atomic<int>   delayNote { 7 };                  // delayNoteNames
            std::atomic<float> reverbSize { 0.5f }, reverbDamp { 0.5f }, reverbPre { 20.0f }, reverbMix { 0.3f },   // ms for the pre-delay; reverbMix is the WET level
                               reverbDry { 1.0f };                          // the dry level through the reverb

            // ---- The vibration: its own sine (vibrato in cents, the mod wheel adding up to 50)
            std::atomic<float> vibRate { 5.0f }, vibrato { 20.0f }, tremolo { 0.0f };

            // ---- Two LFOs: each, while its lamp is on, moves the volume, the cutoff or the pitch (its
            //      type) by its amount, fading in over its delay as a note starts; and the knobs the
            //      matrix routes it to, by up to half their travel either way at depth 1
            struct ModLfo
            {
                std::atomic<int>   wave { 0 };         // lfoWaveNames
                std::atomic<float> rate { 2.0f };      // Hz
                std::atomic<bool>  sync { false };
                std::atomic<int>   note { 4 };         // noteNames, when synced
                std::atomic<float> depth { 0.5f };
                std::atomic<int>   routes { 0 };       // a bit for each destination
                std::atomic<bool>  on { false };
                std::atomic<float> delay { 0.0f };     // ms: fades in after a note starts from silence
            };
            std::array<ModLfo, 2> modLfo;

            // The SFZ Player's three LFOs (amp, filter, pitch), from an older patch or an SFZ, and the
            // AMP / FILTER / PITCH types LFO 1 and 2 had for a while: amp and filter become matrix
            // routes (VOLUME, CUTOFF), pitch becomes the Vibration. Amounts 0..1 (filter: of 4 octaves,
            // pitch: of 12 semitones).
            struct LegacyLfo { float rate = 0.0f, amount = 0.0f, delay = 0.0f; };
            std::array<LegacyLfo, 3> legacy {};
            void adoptLegacyLfos();
            bool routeLegacy (ModLfo&, int type, float amount);   // false: it went to the Vibration

            /** Every parameter MIDI LINK can move: its name (as saved), where it is, 0 float / 1 int / 2 bool. */
            void forEachLearnable (const std::function<void (const juce::String&, void*, int)>&);
            void save (juce::ValueTree& vt) const;
            void load (const juce::ValueTree& vt);
            void resetToDefaults();
            void applySfzOpcode (const juce::String& key, const juce::String& value);
            juce::String sfzGlobalSection() const;
        };

        Params params;
        static constexpr int maxUnison = 7;      // the unison's most copies

        // ---- Names the panel shows --------------------------------------------------------
        static constexpr int numNotes = 14;
        static const char* const noteNames[numNotes];        // the LFOs' and the vowel's note values
        static const char* const delayNoteNames[numNotes];   // the delay's
        static constexpr int numLfoWaves = 16;
        static const char* const lfoWaveNames[numLfoWaves];

        // ---- The matrix's destinations: knobs, each moved through its own travel ----------
        enum Destination { dCutoff, dResonance, dEnvAmount, dKeyTrack, dAttack, dDecay, dSustain, dRelease,
                           dVelocity, dVolume, dChorusMix, dPhaserMix, dWahFreq, dDelayMix, dReverbMix, numDestinations };
        struct DestinationSpec { const char* name; float mn, mx; bool log; };
        static const DestinationSpec destinations[numDestinations];
        static float toTravel (const DestinationSpec&, float value);
        static float fromTravel (const DestinationSpec&, float travel);

        // How far the matrix moves a destination now, in its travel (for the knobs to show)
        float modulation (int d) const   { return d >= 0 && d < numDestinations ? modShown[(size_t) d].load (std::memory_order_relaxed) : 0.0f; }
        float lfoNow (int i) const       { return lfoShown[(size_t) (i & 1)].load (std::memory_order_relaxed); }
        double vowelMarker() const       { return vowelShown.load (std::memory_order_relaxed); }    // 0..8, the column playing

        SamplerEngine();

        void prepare (double sampleRate, int maxBlock);

        // Message thread. The old instrument is released on the calling thread.
        void setInstrument (InstrumentPtr newInstrument);
        InstrumentPtr getInstrument() const;

        // Audio thread. Adds into buffer.
        void process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, juce::AudioPlayHead* head);

        void panic()   { panicRequested.store (true); }
        // Every voice and every effect tail gone, at the start of the next block (a tab switch)
        void silence() { silenceRequested.store (true); }
        int  activeVoiceCount() const { return voicesPlaying.load(); }
        int  playingBpmLayer() const  { return bpmLayerPlaying.load(); }   // 0 = no BPM layers

    private:
        struct AHDSR
        {
            enum Stage { Idle, Attack, Hold, Decay, Sustain, Release };
            Stage stage = Idle;
            float level = 0.0f, attackRate = 0.0f, holdSamples = 0.0f, decayRate = 0.0f,
                  sustainLevel = 0.0f, releaseRate = 0.0f;
            int holdCounter = 0;

            void noteOn (float aMs, float hMs, float dMs, float sus, double sr);
            void noteOff (float rMs, double sr);
            // The matrix moving the times and the sustain while a note plays
            void follow (float aMs, float dMs, float sus, float rMs, double sr);
            float process();
            bool isActive() const { return stage != Idle; }
        };

        struct WSOLA
        {
            bool active = false;
            double speedRatio = 1.0, sourcePosition = 0.0;
            int windowSize = 0, hopSynthesis = 0, searchRange = 0;
            juce::int64 srcLength = 0;
            static constexpr int maxBufSize = 16384;
            float bufL[maxBufSize] = {}, bufR[maxBufSize] = {};
            int writePos = 0, readPos = 0, available = 0;
            float hannWin[8192] = {};

            void prepare (double sr, double ratio, juce::int64 srcLen);
            void updateRatio (double r) { speedRatio = juce::jlimit (0.25, 4.0, r); }
            void writeGrain (const float* srcL, const float* srcR, int srcLen, int numCh);
            bool readSample (float& l, float& r);
            static int wrap (int pos, int len) { if (len <= 0) return 0; pos %= len; return pos < 0 ? pos + len : pos; }
        };

        struct Voice
        {
            bool active = false;
            int note = -1, velocity = 0, zone = -1;
            double playPosition = 0.0;
            double currentPitch = 0.0, targetPitch = 0.0, portaRate = 0.0;
            bool portaActive = false;
            float velocityGain = 1.0f, zoneGain = 1.0f;
            AHDSR ampEnv, filtEnv, pitchEnv;
            caymanflt::Filter filterL, filterR;
            int filterCountdown = 0;           // the filter is set every few samples
            std::array<double, maxUnison> uniPos {};     // the unison's copies (the first is playPosition; -1: ended)
            int uniLive = 1;                   // how many of them are under way
            unsigned age = 0;                  // when it started (a count): the oldest is stolen first
            double subPhase = 0.0;
            float drift = 0.0f, driftTarget = 0.0f;      // the heat: a slow wander, in cents
            float noteCut = 0.0f, noteLevel = 0.0f;      // and this note's own cutoff and level (-1..1)
            bool looping = false;
            juce::int64 loopStart = 0, loopEnd = 0;
            double sourceRate = 44100.0;
            bool useStretcher = false;
            float origBpm = 120.0f;             // the tempo the sample was captured at
            WSOLA* stretcher = nullptr;         // one of the engine's, while Loop Sync plays this voice

            void reset();
        };

        static constexpr int maxVoices = 512, maxStretchers = 128;   // Loop Sync's stretchers, shared by the voices

        // Instrument swap
        mutable juce::SpinLock instrumentLock;
        InstrumentPtr instrument;
        const Instrument* lastRendered = nullptr;

        std::vector<Voice> voices;
        std::vector<int> heldNotes;
        float pitchBend = 0.0f;
        int roundRobin = 0;
        double sampleRate = 44100.0;
        double hostBpm = 120.0;
        std::array<int, 32> bpmLayers {};     // of the current instrument, sorted
        int numBpmLayers = 0;
        int bpmLayer = 0;                     // the layer that plays now (0 = all)
        std::atomic<int> bpmLayerPlaying { 0 };
        void scanBpmLayers (const Instrument&);
        std::atomic<bool> panicRequested { false }, silenceRequested { false };
        std::atomic<int> voicesPlaying { 0 };

        void resetVoices();
        void handleMidi (const Instrument&, const juce::MidiMessage&);
        void noteOn (const Instrument&, int note, int velocity);
        void noteOff (const Instrument&, int note);
        void allNotesOff();
        int  findZone (const Instrument&, int note, int velocity, bool advanceRoundRobin);
        Voice* allocateVoice();
        void startVoice (const Instrument&, Voice&, int note, int velocity, int zone, bool glide);
        void retarget (const Instrument&, Voice&, int note, int zone, bool retriggerEnvelopes, bool resetPosition);
        double pitchFor (const Zone&, int note) const;
        void renderVoice (const Instrument&, Voice&, juce::AudioBuffer<float>&, int start, int num);
        int  monoMode() const;

        // ---- The knobs' values as they play: the params, the matrix's LFOs on top -----------
        struct Live
        {
            float cutoff = 20000.0f, resonance = 0.0f, envAmount = 0.0f, keyTrack = 0.0f;
            float attack = 10.0f, decay = 200.0f, sustain = 1.0f, release = 300.0f, velTrack = 1.0f, volume = 1.0f;
            float chorusMix = 0.0f, phaserMix = 0.0f, wahFreq = 400.0f, delayMix = 0.0f, reverbMix = 0.0f;
            float wahMix = 0.0f, vowelMix = 0.0f;
            bool gate = false;                           // the vowel's gate (on with the vowel page)
        };
        Live live;
        bool envelopesRouted = false;
        static constexpr int controlStep = 32;           // the matrix and the vibration move every 32 samples
        void updateControls (int samples);               // then advances the LFOs by `samples`
        double lfoPhase[2] {}, lfoRandom[2] {};
        double vibPhase = 0.0;
        float vibSemis = 0.0f, tremGain = 1.0f, modWheel = 0.0f;
        // the LFOs' own targets this step: which (-1: none), the value times the amount, the delay
        long long lfoAge = 0;                  // samples since a note started from silence (the LFOs' delay)
        unsigned voiceOrder = 0;
        std::vector<WSOLA> stretchers;
        WSOLA* claimStretcher();
        // the unison's stack, the drive's curve, the heat's stage
        int uniCount = 1;
        float uniNorm = 1.0f;
        std::array<float, maxUnison> uniRatio {}, uniPanL {}, uniPanR {};
        float driveGain = 1.0f, driveComp = 1.0f, driveWet = 0.0f, driveTrim = 1.0f;
        float heatNow = 0.0f, subNow = 0.0f;
        std::array<float, 2> heatDc {}, heatDcIn {}, heatTone {};
        bool heatOn = false;
        void heatStage (juce::AudioBuffer<float>&);
        juce::Random random;
        std::array<std::atomic<float>, numDestinations> modShown {};
        std::array<std::atomic<float>, 2> lfoShown {};
        std::atomic<double> vowelShown { 0.0 };

        // ---- The effects -----------------------------------------------------------------------
        GrexFx::ChorusFx chorusFx;
        cayfx::SuperChorus superChorus;      // the SUPER chorus
        GrexFx::PhaserFx phaserFx;
        cayfx::WahFx wahFx;                  // full range: a swept bell between a low and a high cut
        cayfx::VowelFilter vowelFx;
        cayfx::PingPongDelay delayFx;
        GrexVerb::ReverbFx reverbFx;          // Grex's hall / room and plate
        bool phaserOn = false, wahOn = false, vowelOn = false, delayOn = false, reverbOn = false;
        double vowelAt = 0.0, vowelClock = 0.0, vowelPerSample = 0.0;
        float gateLevel = 1.0f;
        bool hostPlaying = false;
        double hostPpq = 0.0;
        std::vector<float> spare;                        // the right side, when the output is mono
        void runEffects (juce::AudioBuffer<float>&);
        void effects (float* left, float* right, int count) noexcept;
    };
}
