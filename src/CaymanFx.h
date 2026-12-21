// Jay - two of Cayman's effects, copied from its synth (D:\workspace\SONIFY PLUGINS cayman\src\TestSynth.cpp)
// unchanged but for this namespace: the vowel filter (Zodiak's) and the first My Plugin's ping-pong delay.
#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <vector>

namespace jay::cayfx
{

    /** The SUPER chorus: a supersaw made out of any sound. A chorus wobbles one copy up and down;
        a supersaw holds several copies at FIXED detunings that beat against each other and never
        come back into tune - the shimmer of a JP-8000. So each voice here is a small pitch shifter
        (two taps sliding through a 25 ms window, cross-faded), held a few cents off, the voices
        spread JP-style from the flattest to the sharpest and panned left and right in turn. RATE
        adds a slow drift to each voice (so it breathes), DEPTH is the detune (up to 40 cents),
        VOICES how many copies (2..8), SPREAD how wide. The lows (under ~140 Hz) stay out of the wet
        and in the middle, so the bass does not swirl. */
    class SuperChorus
    {
    public:
        static constexpr int maxVoices = 8;

        void prepare (double sr)
        {
            sampleRate = (float) juce::jmax (8000.0, sr);
            size = juce::nextPowerOfTwo ((int) (sampleRate * 0.06f) + 4);
            line.assign ((size_t) size, 0.0f);
            reset();
        }
        void reset()
        {
            std::fill (line.begin(), line.end(), 0.0f);
            write = 0; hp = lp[0] = lp[1] = 0.0f;
            for (int v = 0; v < maxVoices; ++v)
            {
                phase[v] = (float) v / (float) maxVoices;          // the windows never all turn over at once
                drift[v] = 0.37 * v;
            }
        }

        void process (float* L, float* R, int n, float rate01, float depth01, float voices, float spread01, float mix01)
        {
            if (line.empty()) return;                                  // not prepared yet
            const int nv = juce::jlimit (2, maxVoices, juce::roundToInt (voices));
            const float cents = 3.0f + 37.0f * juce::jlimit (0.0f, 1.0f, depth01);
            const float driftHz = 0.08f + 1.2f * juce::jlimit (0.0f, 1.0f, rate01);
            const float window = 0.025f * sampleRate, minDelay = 0.004f * sampleRate;
            const float mix = juce::jlimit (0.0f, 1.0f, mix01), spread = juce::jlimit (0.0f, 1.0f, spread01);
            const float dryAmt = 1.0f - 0.35f * mix, wetAmt = mix * 1.15f / std::sqrt ((float) nv);
            const float gHp = std::tan (juce::MathConstants<float>::pi * 140.0f / sampleRate), Ghp = gHp / (1.0f + gHp);
            const float gLp = std::tan (juce::MathConstants<float>::pi * juce::jmin (11000.0f, 0.45f * sampleRate) / sampleRate),
                        Glp = gLp / (1.0f + gLp);

            // each voice's detune (JP-style: tighter in the middle, wider at the edges) and pan
            float off[maxVoices], gl[maxVoices], gr[maxVoices];
            for (int v = 0; v < nv; ++v)
            {
                const float pos = -1.0f + 2.0f * (float) v / (float) (nv - 1);
                off[v] = (pos < 0 ? -1.0f : 1.0f) * (0.12f + 0.88f * std::pow (std::abs (pos), 1.4f));
                const float side = (v % 2 == 0 ? -1.0f : 1.0f) * spread * (0.45f + 0.55f * std::abs (pos));
                const float a = (side + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                gl[v] = std::cos (a) * juce::MathConstants<float>::sqrt2;
                gr[v] = std::sin (a) * juce::MathConstants<float>::sqrt2;
            }
            const double driftInc = driftHz / (double) sampleRate;

            for (int i = 0; i < n; ++i)
            {
                const float x = 0.5f * (L[i] + R[i]);
                const float vh = (x - hp) * Ghp, low = vh + hp;  hp = low + vh;
                line[(size_t) write] = x - low;                       // the lows stay dry

                float wl = 0.0f, wr = 0.0f;
                for (int v = 0; v < nv; ++v)
                {
                    drift[v] += driftInc * (0.71 + 0.13 * v);
                    if (drift[v] >= 1.0) drift[v] -= 1.0;
                    const float c = cents * (off[v] + 0.12f * std::sin (juce::MathConstants<float>::twoPi * (float) drift[v]));
                    const float ratio = std::exp2 (c / 1200.0f);
                    // the delay grows for a flat voice, shrinks for a sharp one, through the window
                    phase[v] += (1.0f - ratio) / window;
                    phase[v] -= std::floor (phase[v]);
                    const float pB = phase[v] + 0.5f - (phase[v] >= 0.5f ? 1.0f : 0.0f);
                    const float sA = std::sin (juce::MathConstants<float>::pi * phase[v]), sB = std::sin (juce::MathConstants<float>::pi * pB);
                    const float y = tap (minDelay + phase[v] * window) * sA * sA + tap (minDelay + pB * window) * sB * sB;
                    wl += y * gl[v];
                    wr += y * gr[v];
                }
                lp[0] += Glp * (wl - lp[0]);
                lp[1] += Glp * (wr - lp[1]);
                write = (write + 1) & (size - 1);

                L[i] = L[i] * dryAmt + lp[0] * wetAmt;
                R[i] = R[i] * dryAmt + lp[1] * wetAmt;
            }
        }

    private:
        float tap (float delay) const noexcept
        {
            const float pos = (float) write - delay;
            const int i0 = (int) std::floor (pos);
            const float f = pos - (float) i0;
            const float a = line[(size_t) (i0 & (size - 1))], b = line[(size_t) ((i0 + 1) & (size - 1))];
            return a + f * (b - a);
        }

        std::vector<float> line;
        int size = 0, write = 0;
        float sampleRate = 48000.0f, hp = 0.0f, lp[2] {};
        float phase[maxVoices] {};
        double drift[maxVoices] {};
    };

    /** The wah, Jay's own: a wah pedal is not a band-pass. The whole sound goes through; what moves
        is a resonant BELL swept across the spectrum (by the sound's own level, the LFO and FREQ),
        with a gentle low cut under it and a high cut above it that follow the sweep - dark and full
        with the pedal back, bright and thinner with it forward. Q raises the bell and narrows it.
        All three are TPT filters (Zavalishin / Cytomic), so a fast sweep never zips or blows up. */
    class WahFx
    {
    public:
        void prepare (double sr) { sampleRate = (float) juce::jmax (8000.0, sr); reset(); }
        void reset()
        {
            for (auto& c : ch) c = {};
            env = 0.0f; phase = 0.0; logFc = -1.0f; countdown = 0;
        }

        // sensitivity 0..1, rateHz the LFO, lfoDepth 0..1, baseHz 80..1500 (FREQ), q 0..1, mix 0..1
        void process (float* L, float* R, int n, float sensitivity, float rateHz, float lfoDepth,
                      float baseHz, float q, float mix, double sr)
        {
            if (std::abs ((float) sr - sampleRate) > 1.0f) prepare (sr);
            const float fs = sampleRate;
            const float atk = std::exp (-1.0f / (0.004f * fs)), rel = std::exp (-1.0f / (0.150f * fs));
            const double inc = (double) rateHz / (double) fs;
            const float qq = juce::jlimit (0.0f, 1.0f, q);
            const float bellDb = 6.0f + 14.0f * qq;                       // the bell: +6 dB .. +20 dB
            const float A = std::pow (10.0f, bellDb / 40.0f);
            const float bellQ = 0.9f + 5.1f * qq;                         // and narrower as Q rises
            const float kBell = 1.0f / (bellQ * A), boost = kBell * (A * A - 1.0f);
            const float makeup = juce::Decibels::decibelsToGain (-0.20f * bellDb);   // a little back for the bell, not the whole sound
            const float w = juce::jlimit (0.0f, 1.0f, mix);
            const float wet = std::sin (w * juce::MathConstants<float>::halfPi),
                        dry = std::cos (w * juce::MathConstants<float>::halfPi);
            const float base = std::log2 (juce::jlimit (60.0f, 4000.0f, baseHz));
            const float smooth = 1.0f - std::exp (-1.0f / (0.003f * fs)); // the sweep glides over 3 ms

            for (int i = 0; i < n; ++i)
            {
                const float rect = 0.5f * (std::abs (L[i]) + std::abs (R[i]));
                env = rect + (rect > env ? atk : rel) * (env - rect);
                const float lfo = 0.5f + 0.5f * std::sin (kTwoPi * (float) phase);
                phase += inc; if (phase >= 1.0) phase -= 1.0;

                // the pedal's position, in octaves above FREQ: up to 3 from the level, 3 from the LFO
                const float target = base + 3.0f * sensitivity * juce::jmin (1.0f, env * 4.0f) + 3.0f * lfoDepth * lfo;
                logFc = logFc < 0.0f ? target : logFc + smooth * (target - logFc);

                if (--countdown <= 0)       // coefficients every 8 samples: the glide makes it smooth
                {
                    countdown = 8;
                    const float fc = juce::jlimit (40.0f, 0.42f * fs, std::exp2 (logFc));
                    gBell = std::tan (juce::MathConstants<float>::pi * fc / fs);
                    gHp = std::tan (juce::MathConstants<float>::pi * juce::jmax (25.0f, fc * 0.15f) / fs);
                    gLp = std::tan (juce::MathConstants<float>::pi * juce::jmin (0.45f * fs, fc * 5.0f) / fs);
                }

                float* io[2] = { L + i, R + i };
                for (int c = 0; c < 2; ++c)
                {
                    auto& s = ch[c];
                    const float x = *io[c];
                    // low cut: one pole, 6 dB/oct - it thins the lows, never removes them
                    const float vh = (x - s.hp) * gHp / (1.0f + gHp);
                    const float lowPart = vh + s.hp;  s.hp = lowPart + vh;
                    float y = x - lowPart;
                    // the bell
                    y = svf (s.b1, s.b2, y, gBell, kBell, boost);
                    // high cut: 12 dB/oct, no resonance
                    y = svfLow (s.l1, s.l2, y, gLp);
                    *io[c] = x * dry + y * makeup * wet;
                }
            }
        }

    private:
        static constexpr float kTwoPi = juce::MathConstants<float>::twoPi;
        struct Channel { float hp = 0, b1 = 0, b2 = 0, l1 = 0, l2 = 0; };

        static float svf (float& ic1, float& ic2, float v0, float g, float k, float boost) noexcept
        {
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float v3 = v0 - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
            return v0 + boost * v1;
        }
        static float svfLow (float& ic1, float& ic2, float v0, float g) noexcept
        {
            constexpr float k = 1.41421356f;
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float v3 = v0 - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
            return v2;
        }

        Channel ch[2];
        float sampleRate = 48000.0f, env = 0.0f, logFc = -1.0f, gBell = 0.05f, gHp = 0.01f, gLp = 0.3f;
        double phase = 0.0;
        int countdown = 0;
    };


    /** The vowel filter, borrowed from Zodiak's (zodiak/ZodiakFx.h): three formants, each two
        band-passes in a row so it stands apart, morphing along A E O U I. Zodiak steps through a
        pattern at the song's tempo; here a knob picks the vowel and the filter's own LFO sweeps
        round it. A vowel is held, then moves quickly to the next, as speech does. */
    class VowelFilter
    {
    public:
        void prepare (double rate) noexcept   { sampleRate = rate; reset(); }

        void reset() noexcept
        {
            for (auto& channel : bands)
                for (auto& band : channel)
                    band = {};

            mixNow = 0.0f;
            countdown = 0;
        }

        /** Where the marker is, `at` columns from the start: UP runs the columns 1..8 over and over,
            UP-DOWN 1..8 and back down (8 and 1 once each a lap: 14 columns). */
        struct Place { int column, previous, next; float into; bool down; };
        static Place place (double at, bool upDown) noexcept
        {
            const int len = upDown ? 14 : 8;
            const double lap = at - len * std::floor (at / len);
            const int s = juce::jlimit (0, len - 1, static_cast<int> (std::floor (lap)));
            auto col = [upDown, len] (int step) { step = ((step % len) + len) % len; return upDown && step >= 8 ? 14 - step : step; };
            return { col (s), col (s - 1), col (s + 1), static_cast<float> (lap - s), upDown && s >= 8 };
        }

        /** The marker runs from `from` (in columns) by `perSample` a sample over the eight `columns`
            (each a vowel, 0..4: A E O U I), up or up and down. MORPH glides from a column's vowel to
            the next one's across the whole column; JUMP changes as the marker enters one (in 12 ms,
            so it doesn't click). */
        void process (float* left, float* right, int numSamples, double from, double perSample, const std::array<int, 8>& columns,
                      bool jump, bool upDown, float res, float mix) noexcept
        {
            const auto smooth = 1.0f - std::exp (-1.0f / (0.02f * static_cast<float> (sampleRate)));

            for (int i = 0; i < numSamples; ++i)
            {
                if (--countdown <= 0)
                {
                    countdown = updateEvery;
                    const auto p = place (from + i * perSample, upDown);
                    const auto into = p.into;

                    if (jump)
                    {
                        const auto seconds = into / juce::jmax (1.0e-9, perSample * sampleRate);
                        setFormants (columns[static_cast<size_t> (p.previous)], columns[static_cast<size_t> (p.column)],
                                     juce::jmin (1.0f, static_cast<float> (seconds / 0.012)), res);
                    }
                    else
                    {
                        setFormants (columns[static_cast<size_t> (p.column)], columns[static_cast<size_t> (p.next)], into, res);
                    }
                }

                mixNow += (mix - mixNow) * smooth;
                float wetLeft = 0.0f, wetRight = 0.0f;

                for (int f = 0; f < formants; ++f)
                {
                    wetLeft += gains[f] * bands[0][static_cast<size_t> (formants + f)].tick (bands[0][static_cast<size_t> (f)].tick (left[i]));
                    wetRight += gains[f] * bands[1][static_cast<size_t> (formants + f)].tick (bands[1][static_cast<size_t> (f)].tick (right[i]));
                }

                left[i] += (softClip (wetLeft * makeUp) - left[i]) * mixNow;
                right[i] += (softClip (wetRight * makeUp) - right[i]) * mixNow;
            }
        }

    private:
        static constexpr int formants = 3, updateEvery = 16;
        static constexpr float makeUp = 3.4f;      // about the dry level on a full sound

        /** A zero-delay state-variable band-pass, unity at its centre. */
        struct BandPass
        {
            float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f, ic1 = 0.0f, ic2 = 0.0f;

            void set (float hz, float q, float rate) noexcept
            {
                const auto g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (20.0f, rate * 0.45f, hz) / rate);
                k = 1.0f / juce::jmax (0.3f, q);
                a1 = 1.0f / (1.0f + g * (g + k));
                a2 = g * a1;
                a3 = g * a2;
            }

            float tick (float x) noexcept
            {
                const auto v3 = x - ic2;
                const auto v1 = a1 * ic1 + a2 * v3;
                const auto v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                return k * v1;
            }
        };

        static float softClip (float x) noexcept
        {
            x = juce::jlimit (-3.0f, 3.0f, x);
            return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
        }

        /** The formants `t` of the way from vowel `from` to vowel `to`. */
        void setFormants (int from, int to, float t, float res) noexcept
        {
            // Each vowel's formants: frequency (Hz), level (dB), bandwidth (Hz). A talking synth's:
            // the spoken formants with the upper two strong, which is what tells the vowels apart.
            struct Formant { float hz, db, bw; };
            static constexpr Formant table[5][formants] =
            {
                { { 730.0f, 0.0f, 90.0f }, { 1090.0f, -2.0f, 100.0f }, { 2440.0f,  -8.0f, 130.0f } },   // A
                { { 530.0f, 0.0f, 70.0f }, { 1840.0f, -3.0f, 110.0f }, { 2480.0f,  -7.0f, 130.0f } },   // E
                { { 570.0f, 0.0f, 70.0f }, {  840.0f, -3.0f,  90.0f }, { 2410.0f, -11.0f, 120.0f } },   // O
                { { 300.0f, 0.0f, 60.0f }, {  870.0f, -5.0f,  80.0f }, { 2240.0f, -13.0f, 140.0f } },   // U
                { { 270.0f, 0.0f, 60.0f }, { 2290.0f, -2.0f, 110.0f }, { 3010.0f,  -5.0f, 130.0f } }    // I
            };

            from = juce::jlimit (0, 4, from);
            to = juce::jlimit (0, 4, to);
            t = juce::jlimit (0.0f, 1.0f, t);
            const auto widen = 2.2f - 1.8f * juce::jlimit (0.0f, 1.0f, res);       // wide .. narrow (screaming)
            float firstHz = 500.0f;

            for (int f = 0; f < formants; ++f)
            {
                const auto& a = table[from][f];
                const auto& b = table[to][f];
                const auto hz = a.hz * std::pow (b.hz / a.hz, t);
                const auto bw = (a.bw + (b.bw - a.bw) * t) * widen;
                const auto db = a.db + (b.db - a.db) * t;

                if (f == 0)
                    firstHz = hz;

                // A synth's harmonics fall away upward: the upper formants get half of that back.
                gains[f] = std::pow (10.0f, db / 20.0f) * std::sqrt (hz / firstHz);

                for (auto& channel : bands)
                {
                    channel[static_cast<size_t> (f)].set (hz, 0.7f * hz / bw, static_cast<float> (sampleRate));
                    channel[static_cast<size_t> (formants + f)].set (hz, 0.7f * hz / bw, static_cast<float> (sampleRate));
                }
            }
        }

        double sampleRate = 48000.0;
        std::array<std::array<BandPass, 2 * formants>, 2> bands;   // per channel: each formant's first pass, then its second
        float gains[formants] { 1.0f, 1.0f, 1.0f };
        float mixNow = 0.0f;
        int countdown = 0;
    };


    /** The first My Plugin's ping-pong delay: what comes in goes into the left line, each side's
        echo (darkened by a one-pole, rounded by a tanh) feeds the other's, and the echoes are added
        to the sound (it isn't turned down). A new time glides there (150 ms), as a tape's would. */
    class PingPongDelay
    {
    public:
        void prepare (double rate)
        {
            sampleRate = static_cast<float> (rate);
            for (auto& line : lines)
                line.assign (static_cast<size_t> (4.1 * rate), 0.0f);
            glide = 1.0f - std::exp (-1.0f / (0.150f * sampleRate));
            first = true;
            reset();
        }

        void reset() noexcept
        {
            for (auto& line : lines)
                std::fill (line.begin(), line.end(), 0.0f);
            pos = 0;
            tone[0] = tone[1] = 0.0f;
        }

        /** samples: the time; feedback 0..0.95; mix 0..1 (the echoes' level); toneHz: the darkening. */
        void process (float* left, float* right, int count, float samples, float feedback, float mix, float toneHz) noexcept
        {
            const auto size = static_cast<int> (lines[0].size());
            if (size < 4)
                return;

            const auto target = juce::jlimit (1.0f, static_cast<float> (size - 2), samples);
            if (first) { time = target; first = false; }
            const auto toneCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * toneHz / sampleRate);

            for (int i = 0; i < count; ++i)
            {
                time += (target - time) * glide;
                const auto l = tap (0, time), r = tap (1, time);
                tone[0] += (r - tone[0]) * toneCoef;
                tone[1] += (l - tone[1]) * toneCoef;
                if (std::abs (tone[0]) < 1.0e-20f) tone[0] = 0.0f;
                if (std::abs (tone[1]) < 1.0e-20f) tone[1] = 0.0f;

                const auto mono = 0.5f * (left[i] + right[i]);
                lines[0][static_cast<size_t> (pos)] = mono + std::tanh (tone[0] * feedback);
                lines[1][static_cast<size_t> (pos)] = std::tanh (tone[1] * feedback);
                if (++pos >= size) pos = 0;

                left[i] += l * mix;
                right[i] += r * mix;
            }
        }

    private:
        float tap (int side, float delay) const noexcept
        {
            const auto& line = lines[static_cast<size_t> (side)];
            const auto size = static_cast<int> (line.size());
            auto r = static_cast<float> (pos) - delay;
            if (r < 0.0f) r += static_cast<float> (size);
            const auto i0 = juce::jlimit (0, size - 1, static_cast<int> (r));
            const auto i1 = i0 + 1 >= size ? 0 : i0 + 1;
            const auto frac = r - static_cast<float> (i0);
            return line[static_cast<size_t> (i0)] + (line[static_cast<size_t> (i1)] - line[static_cast<size_t> (i0)]) * frac;
        }

        std::array<std::vector<float>, 2> lines;
        int pos = 0;
        float sampleRate = 48000.0f, glide = 0.0f, time = 1.0f, tone[2] {};
        bool first = true;
    };

}
