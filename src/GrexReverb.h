#pragma once
//==============================================================================
// GrexReverb.h - Grex's reverb, as Grex has it now (SoundsFx.h, namespace Betel):
//   algorithm 0 = Hall / Room (diffuser + Householder FDN), 1 = Plate (Dattorro tank).
// Copied unchanged except for the namespace (GrexVerb), so it sits beside GrexFx.h's older one.
//==============================================================================

#include <JuceHeader.h>
#include <cmath>
#include <algorithm>
#include <vector>
#include <array>

namespace GrexVerb
{
    static constexpr float kTwoPi = 6.283185307179586f;

    // Linear-interpolated read `delaySamples` back from write index `w` in a
    // ring buffer of length `len` (kept for any external callers).
    inline float fracDelayRead (const float* buf, int len, int w, float delaySamples)
    {
        float rp = (float) w - delaySamples;
        while (rp < 0.0f)        rp += (float) len;
        while (rp >= (float) len) rp -= (float) len;
        const int   i0 = (int) rp;
        const int   i1 = (i0 + 1) % len;
        const float f  = rp - (float) i0;
        return buf[i0] + (buf[i1] - buf[i0]) * f;
    }

    //==========================================================================
    //  Shared DSP building blocks (ported from Bambino LabFxDsp.h)
    //==========================================================================

    // Power-of-two ring buffer with fractional (linear-interp) read.
    struct DelayLine
    {
        std::vector<float> buffer;
        int mask = 0, writeIdx = 0;

        void prepare (int maxDelaySamples)
        {
            int n = 1; while (n < maxDelaySamples + 4) n <<= 1;
            buffer.assign ((size_t) n, 0.0f); mask = n - 1; writeIdx = 0;
        }
        void reset() { std::fill (buffer.begin(), buffer.end(), 0.0f); writeIdx = 0; }
        void write (float x) { buffer[(size_t) writeIdx] = x; writeIdx = (writeIdx + 1) & mask; }

        //----------------------------------------------------------------------
        // FRACTIONAL READ — 4-POINT CUBIC HERMITE, NOT LINEAR.
        //
        // THIS IS WHERE THE REVERB'S TREMOLO CAME FROM, and it is worth writing
        // down because nothing about it looks like a modulation bug.
        //
        // Linear interpolation between two samples is a LOW-PASS FILTER whose
        // cutoff depends on the fractional part: at frac = 0 or 1 it is a
        // passthrough, at frac = 0.5 it is at its dullest.  So any delay line
        // with a MOVING read pointer has its high end attenuated by an amount
        // that rises and falls as the pointer sweeps - a brightness wobble at
        // twice the modulation rate.  One line of that is a slight shimmer.
        // Eight recirculating lines, each compounding the ripple on every pass
        // around the feedback loop, is a tail that breathes: heard as tremolo.
        //
        // Shrinking the modulation only shrinks the symptom, and shrinking it
        // far enough lets the FDN modes lock back into an audible ring, which is
        // the metallic sound the modulation exists to prevent.  Cubic Hermite
        // fixes the cause instead: its magnitude response is far flatter across
        // frac, so the sweep stops changing the tone and the tail just decays.
        //
        // Stateless, so unlike an allpass interpolator there is no filter state
        // to glitch when the delay jumps, and no stability edge as frac nears 0.
        // prepare() already reserves +4 samples, which is what the extra two
        // taps need.
        //----------------------------------------------------------------------
        float read (float delaySamples) const
        {
            const float fIdx = (float) writeIdx - delaySamples;
            const int   i1   = ((int) std::floor (fIdx)) & mask;
            const float frac = fIdx - std::floor (fIdx);

            const float y0 = buffer[(size_t) ((i1 - 1) & mask)];
            const float y1 = buffer[(size_t) i1];
            const float y2 = buffer[(size_t) ((i1 + 1) & mask)];
            const float y3 = buffer[(size_t) ((i1 + 2) & mask)];

            const float c0 = y1;
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);

            return ((c3 * frac + c2) * frac + c1) * frac + c0;
        }
    };

    // One-pole low-pass (HF damping for reverb/delay feedback paths).
    struct OnePoleLP
    {
        double sampleRate = 44100.0;
        float coeffA = 0.0f, coeffB = 1.0f, y1L = 0.0f, y1R = 0.0f;

        void prepare (double sr) { sampleRate = sr; reset(); }
        void reset() { y1L = y1R = 0.0f; }
        void setCutoff (float hz)
        {
            const float a = std::exp (-kTwoPi * hz / (float) sampleRate);
            coeffA = a; coeffB = 1.0f - a;
        }
        float processL (float x) { y1L = coeffB * x + coeffA * y1L; return y1L; }
        float processR (float x) { y1R = coeffB * x + coeffA * y1R; return y1R; }
    };

    // Free-running sine LFO.
    struct LfoSine
    {
        double sampleRate = 44100.0;
        float phase = 0.0f, phaseInc = 0.0f;

        void prepare (double sr) { sampleRate = sr; phase = 0.0f; }
        void reset() { phase = 0.0f; }
        void setRateHz (float hz) { phaseInc = (float) (kTwoPi * (double) hz / sampleRate); }
        float next()
        {
            const float y = std::sin (phase);
            phase += phaseInc;
            if (phase > kTwoPi) phase -= kTwoPi;
            return y;
        }
    };

    // First-order all-pass biquad (Phaser stage).
    struct AllpassBQ
    {
        float b0c = 1.0f, b1c = 0.0f, b2c = 0.0f, a1c = 0.0f, a2c = 0.0f;
        float x1L = 0, x2L = 0, y1L = 0, y2L = 0;
        float x1R = 0, x2R = 0, y1R = 0, y2R = 0;

        void reset() { x1L = x2L = y1L = y2L = 0; x1R = x2R = y1R = y2R = 0; }
        void setAllpass1 (double sr, float fc)
        {
            const float w0 = kTwoPi * fc / (float) sr;
            const float t  = std::tan (w0 * 0.5f);
            const float a  = (t - 1.0f) / (t + 1.0f);
            b0c = a; b1c = 1.0f; b2c = 0.0f; a1c = a; a2c = 0.0f;
        }
        float processL (float x)
        {
            const float y = b0c * x + b1c * x1L + b2c * x2L - a1c * y1L - a2c * y2L;
            x2L = x1L; x1L = x; y2L = y1L; y1L = y; return y;
        }
        float processR (float x)
        {
            const float y = b0c * x + b1c * x1R + b2c * x2R - a1c * y1R - a2c * y2R;
            x2R = x1R; x1R = x; y2R = y1R; y1R = y; return y;
        }
    };



    //==========================================================================
    //  EarlyReflectionsFx — THE ROOM, WITHOUT THE TAIL.
    //
    //  A fixed pattern of delay taps in the first ~30 ms, no feedback, no
    //  recirculation.  That is the whole thing.
    //
    //  ── WHY AN ARRANGER WANTS THIS AND NOT MORE REVERB ───────────────────────
    //
    //  The FDN starts its tail immediately and has no early structure, so the
    //  only way to make the band sound like it is IN a room is to turn the tail
    //  up — and sixteen simultaneous parts through a rising tail is mud.  That
    //  is why arranger reverbs tend to sound either dry or soupy with nothing
    //  useful in between.
    //
    //  Early reflections are the part of "room" that carries the spatial
    //  impression, and they cost no decay time at all.  Dial ER up with the tail
    //  low and the kit is placed in a space rather than washed in one.
    //
    //  ── WHY IT IS NOT A CHEAP AMBIENT-DRUMS SUBSTITUTE, AND WHY IT IS STILL
    //     THE RIGHT ANSWER HERE ───────────────────────────────────────────────
    //
    //  Yamaha's Ambient Drums are not reverb: the kits are sampled twice, close
    //  and room, and the control blends two RECORDINGS.  No tap pattern
    //  reconstructs the bleed between drums or the way a room answers a kick
    //  differently from a hi-hat, because that information is not in a close-mic
    //  sample.  Re-sampling is off the table, so this models the part that CAN
    //  be modelled — the first 20-40 ms — and leaves the rest alone.
    //
    //  ── THE THREE THINGS THAT DECIDE WHETHER IT SOUNDS LIKE A ROOM ───────────
    //
    //  1. NON-UNIFORM SPACING.  Evenly spaced taps are a comb filter and sound
    //     metallic.  The gaps below shrink from ~1.5 ms to ~0.8 ms across the
    //     pattern, which is also what a real room does: reflections arrive
    //     sparsely at first and get denser as later-order paths pile in.
    //
    //  2. POLARITY FLIPS.  Real boundaries invert some reflections.  Without the
    //     sign pattern the taps sum coherently at low frequencies and the result
    //     is a boxy resonance rather than a room.
    //
    //  3. DIFFERENT TAPS LEFT AND RIGHT.  The asymmetry IS the width — the two
    //     patterns below never share a tap time.  A symmetric pattern is a mono
    //     room played through two speakers.
    //
    //  ── LINEAR INTERPOLATION HERE, CUBIC IN DelayLine, AND THAT IS DELIBERATE
    //
    //  DelayLine::read uses 4-point Hermite because its own comment explains
    //  what linear interpolation costs in a RECIRCULATING line: the frac-
    //  dependent HF droop compounds on every pass around the FDN loop and is
    //  heard as tremolo.  Nothing recirculates here — every tap is read exactly
    //  once — so nothing compounds.  What is left is a fixed, mild HF loss on
    //  each reflection, which is what an absorbing wall does anyway.  Forty
    //  cubic reads per sample per section would be real CPU spent to avoid an
    //  artefact that is physically correct.
    //==========================================================================
    struct EarlyReflectionsFx
    {
        static constexpr int kTaps = 20;

        // Tap times in ms at ER SIZE = 50, scaled by kSizeMin..(kSizeMin+kSizeSpan).
        static constexpr float kTapMsL[kTaps] = {
             3.7f,  5.2f,  7.1f,  8.6f, 10.4f, 11.9f, 13.3f, 14.9f, 16.2f, 17.5f,
            18.9f, 20.1f, 21.4f, 22.5f, 23.6f, 24.6f, 25.6f, 26.5f, 27.4f, 28.2f };

        static constexpr float kTapMsR[kTaps] = {
             4.4f,  6.3f,  8.2f,  9.9f, 11.5f, 12.9f, 14.4f, 15.8f, 17.1f, 18.4f,
            19.6f, 20.8f, 21.9f, 23.0f, 24.0f, 25.0f, 25.9f, 26.8f, 27.6f, 28.4f };

        static constexpr float kSignL[kTaps] = {
             1.0f,  1.0f, -1.0f,  1.0f, -1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f,
            -1.0f,  1.0f, -1.0f, -1.0f,  1.0f, -1.0f,  1.0f, -1.0f, -1.0f,  1.0f };

        static constexpr float kSignR[kTaps] = {
             1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f, -1.0f, -1.0f,  1.0f, -1.0f,
             1.0f,  1.0f, -1.0f,  1.0f, -1.0f, -1.0f,  1.0f, -1.0f,  1.0f, -1.0f };

        static constexpr float kDecayMs   = 14.0f;   // tap amplitude envelope
        static constexpr float kSizeMin   = 0.35f;   // ER SIZE 0   -> 1.3 .. 10 ms
        static constexpr float kSizeSpan  = 1.15f;   // ER SIZE 100 -> 5.5 .. 43 ms
        static constexpr float kMaxTapMs  = 45.0f;   // buffer must cover the longest
        static constexpr float kHpHz      = 120.0f;  // stops the pattern going boxy
        static constexpr float kDampMinHz = 3000.0f;
        static constexpr float kDampMaxHz = 18000.0f;
        static constexpr float kSlewMs    = 60.0f;   // ER SIZE moves, never jumps
        static constexpr float kGain      = 1.0f;    // THE calibration constant

        void prepare (double sr)
        {
            sampleRate = (sr > 0.0) ? sr : 44100.0;

            const int need = (int) (kMaxTapMs * 0.001 * sampleRate) + 8;
            int n = 1; while (n < need + 4) n <<= 1;
            bufL.assign ((size_t) n, 0.0f);
            bufR.assign ((size_t) n, 0.0f);
            mask = n - 1;

            // Amplitudes from one exponential, then NORMALISED TO UNIT ENERGY so
            // the pattern can be retuned by ear without the level moving under
            // it.  kGain is the only thing that sets how loud ER is against the
            // tail, which is what makes it the one number worth touching.
            float eL = 0.0f, eR = 0.0f;
            for (int k = 0; k < kTaps; ++k)
            {
                gainL[k] = kSignL[k] * std::exp (-kTapMsL[k] / kDecayMs);
                gainR[k] = kSignR[k] * std::exp (-kTapMsR[k] / kDecayMs);
                eL += gainL[k] * gainL[k];
                eR += gainR[k] * gainR[k];
                sampL[k] = kTapMsL[k] * 0.001f * (float) sampleRate;
                sampR[k] = kTapMsR[k] * 0.001f * (float) sampleRate;
            }
            const float nrmL = (eL > 0.0f) ? (kGain / std::sqrt (eL)) : 0.0f;
            const float nrmR = (eR > 0.0f) ? (kGain / std::sqrt (eR)) : 0.0f;
            for (int k = 0; k < kTaps; ++k) { gainL[k] *= nrmL; gainR[k] *= nrmR; }

            slewCoef = 1.0f - std::exp (-1.0f / juce::jmax (1.0f,
                                        (float) (sampleRate * kSlewMs * 0.001)));
            hpCoef   = std::exp (-kTwoPi * kHpHz / (float) sampleRate);

            reset();
        }

        void reset()
        {
            clearLines();
            idleRun     = true;
            scaleTarget = 1.0f;
            lpCoef      = 0.0f;
        }

        /** Block-rate setup.  Call ONLY on blocks where tick() will run.

            A first block after idling clears the lines rather than resuming
            them: the taps are fed from the send, so an ER switched off for a
            minute and back on again would otherwise replay a burst of whatever
            was playing when it stopped. */
        void beginBlock (float size01, float damp01) noexcept
        {
            if (idleRun)
            {
                clearLines();
                scaleCur = -1.0f;      // jump to the wanted size, do not slew to it
                idleRun  = false;
            }

            scaleTarget = kSizeMin + kSizeSpan * juce::jlimit (0.0f, 1.0f, size01);
            if (scaleCur < 0.0f) scaleCur = scaleTarget;

            // Wall absorption rides the reverb's own DAMP, so a dark hall gets a
            // dark room in front of it without a second control asking the same
            // question twice.
            const float d  = juce::jlimit (0.0f, 1.0f, damp01);
            const float hz = kDampMinHz + (kDampMaxHz - kDampMinHz) * (1.0f - d) * (1.0f - d);
            lpCoef = std::exp (-kTwoPi * juce::jlimit (200.0f, 20000.0f, hz)
                               / (float) sampleRate);
        }

        /** Not running this block. */
        void goIdle() noexcept { idleRun = true; }

        void tick (float inL, float inR, float& outL, float& outR) noexcept
        {
            if (mask == 0) { outL = outR = 0.0f; return; }

            bufL[(size_t) w] = inL;
            bufR[(size_t) w] = inR;
            w = (w + 1) & mask;

            scaleCur += (scaleTarget - scaleCur) * slewCoef;

            float aL = 0.0f, aR = 0.0f;
            for (int k = 0; k < kTaps; ++k)
            {
                aL += gainL[k] * readLin (bufL.data(), sampL[k] * scaleCur);
                aR += gainR[k] * readLin (bufR.data(), sampR[k] * scaleCur);
            }

            lpL = (1.0f - lpCoef) * aL  + lpCoef * lpL;
            lpR = (1.0f - lpCoef) * aR  + lpCoef * lpR;
            hpL = (1.0f - hpCoef) * lpL + hpCoef * hpL;
            hpR = (1.0f - hpCoef) * lpR + hpCoef * hpR;

            // FLUSH, NOT A DC OFFSET.  Four one-poles left running on silence
            // decay into denormals and stay there, and a denormal multiply costs
            // real cycles on x86 unless the host happens to have set FTZ.  The
            // FDN answers this by adding kAntiDenorm on its delay writes, which
            // works there because a delay line has no DC path; doing the same to
            // a one-pole would park a constant offset in its state instead.  A
            // compare against a threshold far below anything audible is exact.
            constexpr float kFlush = 1.0e-25f;
            if (std::fabs (lpL) < kFlush) lpL = 0.0f;
            if (std::fabs (lpR) < kFlush) lpR = 0.0f;
            if (std::fabs (hpL) < kFlush) hpL = 0.0f;
            if (std::fabs (hpR) < kFlush) hpR = 0.0f;

            outL = lpL - hpL;
            outR = lpR - hpR;
        }

        // ── state ────────────────────────────────────────────────────────────
        std::vector<float> bufL, bufR;
        int    mask = 0, w = 0;
        double sampleRate = 44100.0;

        float gainL[kTaps] {}, gainR[kTaps] {};
        float sampL[kTaps] {}, sampR[kTaps] {};

        float scaleCur = -1.0f, scaleTarget = 1.0f, slewCoef = 0.0f;
        float lpCoef = 0.0f, hpCoef = 0.0f;
        float lpL = 0.0f, lpR = 0.0f, hpL = 0.0f, hpR = 0.0f;
        bool  idleRun = true;

    private:
        void clearLines() noexcept
        {
            std::fill (bufL.begin(), bufL.end(), 0.0f);
            std::fill (bufR.begin(), bufR.end(), 0.0f);
            w   = 0;
            lpL = lpR = hpL = hpR = 0.0f;
        }

        float readLin (const float* buf, float delaySamples) const noexcept
        {
            const float fIdx = (float) w - delaySamples;
            const int   i0   = ((int) std::floor (fIdx)) & mask;
            const float frac = fIdx - std::floor (fIdx);
            const float y0   = buf[(size_t) i0];
            const float y1   = buf[(size_t) ((i0 + 1) & mask)];
            return y0 + (y1 - y0) * frac;
        }
    };

    //==========================================================================
    //  ReverbFx — two serious algorithms behind one drop-in API.
    //
    //    ALGO 0 — HALL / ROOM   (Feedback Delay Network)
    //      A 4-stage multichannel diffuser (8 channels, Hadamard mixing +
    //      polarity flips) feeding an 8-line FDN with a HOUSEHOLDER feedback
    //      matrix.  Householder is used in the loop deliberately: it is cheap
    //      and it does NOT over-mix, so the eigentones stay spread apart and
    //      long tails don't colour.  Diffusion and decay are handled by two
    //      SEPARATE stages, so the feedback loop never has to build up echo
    //      density by itself — that's what makes an FDN easy to tune.
    //
    //      Every FDN line carries:
    //        * a one-pole HF damper   — highs die before lows, like a real room
    //        * a one-pole LOW-CUT     — so bass can never pile up in the loop
    //        * a slow, mutually-ASYNCHRONOUS LFO on its read position
    //      That last one is the whole ball game.  The old Schroeder reverb had
    //      NO modulation at all, which is precisely why its tail rang metallic:
    //      fixed comb lengths = fixed resonances = a pitched, ringing decay.
    //
    //      Feedback is calibrated to a real RT60  (g = 10^(-3·t/RT60)), and
    //      size01 scales the delay lengths AND the RT60 together — so this one
    //      algorithm is a tight ROOM at 0 and a big HALL at 1.
    //
    //    ALGO 1 — PLATE   (Dattorro figure-of-eight tank, JAES 1997)
    //      pre-delay → bandwidth LPF → 4 series input allpasses → two
    //      cross-coupled halves, each: modulated allpass → delay → damper →
    //      allpass → delay.  Seven output taps per side, per the paper.
    //      Dense from the first millisecond, bright, no discrete early
    //      reflections — the sound a comb/allpass network simply cannot make.
    //
    //  Plain scalar C++: no SIMD, no intrinsics, no #ifdefs — behaves the same
    //  on x86 and Apple Silicon.  No allocation in process(); every buffer is
    //  sized once in prepare().
    //
    //  DROP-IN: prepare/reset/process signatures and the meanings of
    //  size01 / damp01 / mix01 / predelay01 are unchanged, so
    //  Channel::applyReverbInPlace() needs no edit at all.
    //  setAlgorithm(0|1) chooses Hall/Room vs Plate (default 0 = Hall/Room).
    //  process: size01, damp01, mix01, predelay01.
    //==========================================================================
    struct ReverbFx
    {
        enum Algo { AlgoHallRoom = 0, AlgoPlate = 1 };

        static constexpr int   kN          = 8;      // FDN + diffuser channels
        static constexpr int   kDiffStages = 4;
        static constexpr float kDiffBaseMs = 6.0f;   // stage lengths: 6/12/24/48 ms
        static constexpr float kFdnMaxMs   = 110.0f; // longest FDN line (big hall)
        static constexpr float kLowCutHz   = 110.0f; // in-loop low-cut

        //----------------------------------------------------------------------
        // BIG-HALL VOICING (AlgoHallRoom only — the Plate is untouched).
        //
        // The target is the 480L / M7 "large hall": the DRY IS NOT COLOURED, and
        // a long, wide tail blooms behind it.  Four things stood between the FDN
        // and that sound; the architecture itself was already right.
        //
        //  kHallPreDelayFloorMs — a hall's first returning energy arrives tens of
        //      ms after the direct sound.  Pre-delay was a knob starting at ZERO,
        //      so at low settings the tail began instantly and smeared the
        //      attack — which IS "the dry being touched".  A floor guarantees the
        //      source stays clear wherever the knob sits; the knob adds on top.
        //
        //  kHallRt60Max — the old 0.5 * 10^size reached ~5 s nominal but measured
        //      ~3.1 s once in-loop damping was applied.  A large hall is 5..8 s;
        //      it simply could not get there.
        //
        //  kHallSendHpHz — a high-pass on what ENTERS the tank, separate from the
        //      in-loop low-cut.  Low energy that never enters cannot accumulate,
        //      and that is what keeps a long reverb from swamping the low-mids.
        //
        //  kHallDampMinHz/MaxHz — the old 800 + 17000*(1-d)^2 curve slammed shut
        //      early, darkening the tail long before the knob looked extreme.
        //      Air absorption is gentler than that.
        //
        // The dry/wet law changes too — see the mix line at the end of
        // processFdn.  Same correction as the chorus: a hall SUMS.
        //----------------------------------------------------------------------
        static constexpr float kHallPreDelayFloorMs = 25.0f;
        static constexpr float kHallPreDelayKnobMs  = 175.0f;  // floor + knob = 200 ms, as before
        static constexpr float kHallRt60Min         = 0.45f;
        static constexpr float kHallRt60Max         = 8.0f;
        static constexpr float kHallSendHpHz        = 150.0f;
        static constexpr float kHallDampMinHz       = 2200.0f;
        static constexpr float kHallDampMaxHz       = 18000.0f;
        static constexpr float kAntiDenorm = 1.0e-20f;
        // Output trims: level-matched against the old Schroeder reverb so that a
        // given `mix` keeps meaning the same amount of reverb (measured, not guessed).
        static constexpr float kFdnWetGain   = 1.30f;
        static constexpr float kPlateWetGain = 1.50f;

        //----------------------------------------------------------------------
        // Records the wanted algorithm.  The actual swap (and the state clear
        // that goes with it) happens inside process(), i.e. on the audio thread
        // -- see the note there.  Safe to call from any thread.
        void setAlgorithm (int a) noexcept { pendingAlgo = (a == AlgoPlate) ? AlgoPlate : AlgoHallRoom; }
        int  getAlgorithm() const noexcept { return algo; }

        //----------------------------------------------------------------------
        // Deterministic hash -> [0,1).  No RNG at runtime: the "random" delay
        // jitter and polarity flips are identical on every run and every machine.
        static float hashToUnit (unsigned x) noexcept
        {
            x ^= x >> 16; x *= 0x7feb352dU;
            x ^= x >> 15; x *= 0x846ca68bU;
            x ^= x >> 16;
            return (float) (x & 0xFFFFFFu) * (1.0f / 16777216.0f);
        }

        // 8-point fast Walsh-Hadamard, normalised (orthogonal -> energy preserving).
        static void hadamard8 (float* x) noexcept
        {
            for (int s = 1; s < kN; s <<= 1)
                for (int i = 0; i < kN; i += (s << 1))
                    for (int j = i; j < i + s; ++j)
                    {
                        const float a = x[j], b = x[j + s];
                        x[j]     = a + b;
                        x[j + s] = a - b;
                    }
            constexpr float norm = 0.35355339f;   // 1/sqrt(8)
            for (int i = 0; i < kN; ++i) x[i] *= norm;
        }

        // Householder reflection  H = I - (2/N)·J   — orthogonal, O(N), gentle mixing.
        static void householder8 (float* x) noexcept
        {
            float s = 0.0f;
            for (int i = 0; i < kN; ++i) s += x[i];
            s *= (2.0f / (float) kN);
            for (int i = 0; i < kN; ++i) x[i] -= s;
        }

        // Schroeder allpass:  v[n] = x[n] + g·v[n-M];  y[n] = v[n-M] - g·v[n]
        static float allpass (DelayLine& dl, float x, float m, float g) noexcept
        {
            const float vD = dl.read (m);
            const float v  = x + g * vD;
            dl.write (v);
            return vD - g * v;
        }

        //======================================================================
        /** `withEarlyReflections` decides whether the ER stage gets its buffers.

            OFF BY DEFAULT, AND THAT IS THE POINT.  ReverbFx is held by value on
            every Channel and every drum FX bus - fifty-odd instances - and the
            ER lines are ~64 KB a pair at 96 kHz.  Only the two SECTION racks can
            ever reach a non-zero erMix, so only they ask for them; everywhere
            else the stage stays unallocated and tick() is unreachable anyway.

            An unprepared ER is inert rather than dangerous: mask stays 0 and
            tick() returns silence, so a future caller that passes an erMix
            without asking for the buffers gets no ER, not a crash. */
        void prepare (double sr, bool withEarlyReflections = false)
        {
            sampleRate = (sr > 0.0) ? sr : 44100.0;
            const float fs = (float) sampleRate;

            // ── shared pre-delay (0..200 ms) ────────────────────────────────
            const int maxPre = (int) (sampleRate * 0.200) + 8;
            preL.prepare (maxPre);
            preR.prepare (maxPre);

            // EARLY REFLECTIONS.  Deliberately NOT behind the pre-delay: the
            // hall gives the tail a 25 ms floor so the dry stays clear, and the
            // whole point of a reflection is that it is the FIRST thing back.
            if (withEarlyReflections) er.prepare (sampleRate);

            // ── HALL/ROOM: diffuser ─────────────────────────────────────────
            // Stage ranges double (6/12/24/48 ms).  Each channel owns its own
            // slice of its stage's range, jittered, so no two taps ever coincide.
            for (int s = 0; s < kDiffStages; ++s)
            {
                const float stageMs  = kDiffBaseMs * (float) (1 << s);
                const int   maxSamps = (int) (stageMs * 0.001f * fs) + 8;

                for (int c = 0; c < kN; ++c)
                {
                    const float lo   = (float) c       / (float) kN;
                    const float hi   = (float) (c + 1) / (float) kN;
                    const float jit  = hashToUnit ((unsigned) (s * 977 + c * 131 + 17));
                    const float frac = lo + (hi - lo) * (0.25f + 0.5f * jit);

                    diff[s][c].prepare (maxSamps);
                    diffDelay[s][c] = juce::jmax (1.0f, frac * stageMs * 0.001f * fs);
                    diffSign [s][c] = (hashToUnit ((unsigned) (s * 7919 + c * 613 + 3)) < 0.5f)
                                      ? -1.0f : 1.0f;
                }
            }

            // ── HALL/ROOM: FDN lines ────────────────────────────────────────
            const int maxFdn = (int) (kFdnMaxMs * 0.001f * fs) + 8;
            for (int c = 0; c < kN; ++c)
            {
                fdn[c].prepare (maxFdn);
                // Asynchronous, non-harmonic LFO rates.  If these ever locked to
                // a common period the modulation would itself become a resonance.
                lfoInc[c]   = (float) (kTwoPi * (0.09 + 0.043 * (double) c
                                                 + 0.011 * (double) ((c * c) % 5)) / sampleRate);
                lfoPhase[c] = hashToUnit ((unsigned) (c * 2654435761u)) * kTwoPi;
            }

            // ── PLATE: Dattorro (his constants are at a 29761 Hz reference) ──
            const float k = fs / 29761.0f;
            pApDelay[0] = 142.0f * k;  pApGain[0] = 0.750f;
            pApDelay[1] = 107.0f * k;  pApGain[1] = 0.750f;
            pApDelay[2] = 379.0f * k;  pApGain[2] = 0.625f;
            pApDelay[3] = 277.0f * k;  pApGain[3] = 0.625f;
            for (int i = 0; i < 4; ++i)
                pAp[i].prepare ((int) pApDelay[i] + 8);

            dApA1 = 672.0f  * k;   dDlA1 = 4453.0f * k;
            dApA2 = 1800.0f * k;   dDlA2 = 3720.0f * k;
            dApB1 = 908.0f  * k;   dDlB1 = 4217.0f * k;
            dApB2 = 2656.0f * k;   dDlB2 = 3163.0f * k;

            pExcursion = 16.0f * k;

            tApA1.prepare ((int) (dApA1 + pExcursion) + 8);
            tDlA1.prepare ((int) dDlA1 + 8);
            tApA2.prepare ((int) dApA2 + 8);
            tDlA2.prepare ((int) dDlA2 + 8);
            tApB1.prepare ((int) (dApB1 + pExcursion) + 8);
            tDlB1.prepare ((int) dDlB1 + 8);
            tApB2.prepare ((int) dApB2 + 8);
            tDlB2.prepare ((int) dDlB2 + 8);

            // Output taps, straight from the paper (7 per side).  Every tap is
            // shorter than the line it reads, so the buffers above cover them.
            const float tL[7] = { 266.0f, 2974.0f, 1913.0f, 1996.0f, 1990.0f, 187.0f, 1066.0f };
            const float tR[7] = { 353.0f, 3627.0f, 1228.0f, 2673.0f, 2111.0f, 335.0f,  121.0f };
            for (int i = 0; i < 7; ++i) { pTapL[i] = tL[i] * k; pTapR[i] = tR[i] * k; }

            pLfoInc = (float) (kTwoPi * 0.93 / sampleRate);

            xfadeStep = 1.0f / juce::jmax (1.0f, 0.020f * fs);   // 20 ms each way

            reset();
        }

        //======================================================================
        void reset()
        {
            preL.reset(); preR.reset();
            er.reset();
            preCur    = 0.0f;
            preXfade  = 1.0f;
            primed    = false;
            xfadeGain = 1.0f;
            xfadeDir  = 0;

            for (int s = 0; s < kDiffStages; ++s)
                for (int c = 0; c < kN; ++c)
                    diff[s][c].reset();

            for (int c = 0; c < kN; ++c)
            {
                fdn[c].reset();
                fdnLp[c] = fdnHp[c] = 0.0f;
                fdnCur[c] = 0.0f;
            }
            sendHpL = sendHpR = 0.0f;
            sendLpL = sendLpR = 0.0f;

            for (auto& a : pAp) a.reset();
            tApA1.reset(); tDlA1.reset(); tApA2.reset(); tDlA2.reset();
            tApB1.reset(); tDlB1.reset(); tApB2.reset(); tDlB2.reset();
            pBw = pDampA = pDampB = pTankFb = 0.0f;
            pLfoPhase = 0.0f;
        }

        //======================================================================
        /** dry01 defaults to 1.0 = the source untouched.

            A REVERB IS A SEND, NOT A CROSSFADE.  The plate used to fade the dry
            out as the wet came up, so raising the effect dimmed the instrument -
            the exact opposite of what a hall does, where the source stays put
            and the tail is added around it.  The FDN already summed; the plate
            did not, and the two disagreed silently depending on which algorithm
            the slot happened to be on.

            Both sum now, and DRY is its own control on top - which is also the
            shape a convolution engine would need, so nothing here has to change
            if this is ever swapped for an IR loader. */
        void process (float* L, float* R, int n,
                      float size01, float damp01, float mix01, float predelay01, double sr,
                      float dry01 = 1.0f, float tail01 = -1.0f,
                      float hp01 = -1.0f, float lp01 = 1.0f,
                      float erMix01 = 0.0f, float erSize01 = 0.5f)
        {
            juce::ignoreUnused (sr);
            if (n <= 0) return;

            // ── engine swap, click-free ─────────────────────────────────────
            // Only ONE engine is clocked at a time, so the idle one's delay lines
            // sit FROZEN -- they never decay, because they never run.  Swapping
            // straight over would resume that stale tail and pop; clearing the
            // state instead cuts the LIVE tail dead, which pops just as loudly.
            // So: fade the wet out (~20 ms), swap + clear while silent, fade back
            // in.  Neither tail can ever be heard discontinuously.
            if (pendingAlgo != algo)
            {
                if (! primed)
                {
                    // Nothing is running yet (fresh prepare/reset, or the host
                    // selected the algorithm before the first block).  There is
                    // no tail to protect, so swap instantly -- fading here would
                    // just throw away the first 20 ms of audio.
                    algo      = pendingAlgo;
                    xfadeGain = 1.0f;
                    xfadeDir  = 0;
                }
                else if (xfadeDir == 0)
                {
                    xfadeDir = -1;                   // live switch -> fade out first
                }
            }

            if (xfadeDir < 0 && xfadeGain <= 0.0f)   // fully faded -> swap now
            {
                algo = pendingAlgo;
                reset();                             // (also restores xfade to 1/idle)
                xfadeGain = 0.0f;                    // ...so force it back to silent
                xfadeDir  = +1;                      // and fade the new engine in
            }

            const float size = juce::jlimit (0.0f, 1.0f, size01);
            const float damp = juce::jlimit (0.0f, 1.0f, damp01);
            const float mix  = juce::jlimit (0.0f, 1.0f, mix01);

            // Slewed per sample, so moving the PRE-DELAY knob never clicks.
            // Hall gets a pre-delay FLOOR so the dry always stays clear; the
            // Plate keeps the original knob-from-zero behaviour.
            const float wantPre = (algo == AlgoPlate)
                ? juce::jlimit (0.0f, 1.0f, predelay01) * (float) (sampleRate * 0.200)
                : (float) (sampleRate * 0.001)
                    * (kHallPreDelayFloorMs
                       + juce::jlimit (0.0f, 1.0f, predelay01) * kHallPreDelayKnobMs);

            // Arm a crossfade only on a REAL move.  The threshold matters: a
            // knob delivers a stream of tiny changes, and restarting the fade on
            // every one of them would hold the reverb permanently between two
            // taps and never let it settle.  Half a millisecond is below the
            // point where two taps differ audibly.
            if (std::abs (wantPre - preTarget) > (float) (sampleRate * 0.0005))
            {
                if (preXfade < 1.0f) preCur = preTarget;   // a move mid-fade: the
                                                           // tap being faded in
                                                           // becomes the old one
                preTarget    = wantPre;
                preXfade     = 0.0f;
                preXfadeStep = 1.0f / juce::jmax (1.0f, (float) (sampleRate * 0.045));  // 45 ms
            }

            const float dry = juce::jlimit (0.0f, 2.0f, dry01);

            // JAY: both engines are live.  Grex runs the hall only (it has no selector);
            // Jay's reverb page has HALL / PLATE, so the plate is clocked when chosen.
            if (algo == AlgoPlate)
                processPlate (L, R, n, size, damp, mix, dry);
            else
                processFdn (L, R, n, size, damp, mix, dry, tail01, hp01, lp01,
                            erMix01, erSize01);
        }

    private:
        //======================================================================
        //  ALGO 0 — HALL / ROOM  (diffuser -> Householder FDN)
        //======================================================================
        void processFdn (float* L, float* R, int n, float size, float damp, float mix,
                         float dry = 1.0f, float tail = -1.0f,
                         float hp01 = -1.0f, float lp01 = 1.0f,
                         float erMix01 = 0.0f, float erSize01 = 0.5f)
        {
            // TAIL < 0 means "no tail control supplied" - fall back to the old
            // behaviour where SIZE drove the decay, so nothing that calls the
            // short form changes character.
            if (tail < 0.0f) tail = size;
            const float fs = (float) sampleRate;

            // ── EARLY REFLECTIONS: AN EQUAL-POWER BALANCE, NOT AN EXTRA SEND ──
            //
            // ER and TAIL share the one send.  At erMix 0 the balance is exactly
            // today's sound - erAmt 0, tailAmt 1, and tick() is never called -
            // which is what lets this ship without re-voicing a library that is
            // already tuned.  Sine/cosine rather than a linear pair so sweeping
            // the control does not dip through the middle.
            const float erB     = juce::jlimit (0.0f, 1.0f, erMix01);
            const bool  erOn    = (erB > 0.0005f);
            const float erAmt   = erOn ? std::sin (erB * 1.5707963f) : 0.0f;
            const float tailAmt = erOn ? std::cos (erB * 1.5707963f) : 1.0f;

            if (erOn) er.beginBlock (erSize01, damp);
            else      er.goIdle();

            // size scales the geometry AND the decay together.
            const float minMs = 13.0f + 32.0f * size;               // 13 -> 45 ms
            const float maxMs = 33.0f + 72.0f * size;               // 33 -> 105 ms

            // Computed here rather than below, because the per-line damping
            // coefficients are built inside the geometry loop.
            const float dampHzBase = kHallDampMinHz
                                   + (kHallDampMaxHz - kHallDampMinHz)
                                     * (1.0f - damp) * (1.0f - damp);
            // RT60 now reaches a genuine large hall.  Exponential so the knob
            // stays useful at the short end: 0.45 s -> 8.0 s nominal, which
            // measures roughly 0.4 -> 5.5 s once in-loop damping is applied.
            // ── SIZE AND TAIL ARE TWO DIFFERENT THINGS ──────────────────────
            //
            // SIZE used to drive both, which is why the hall could never be
            // made to sit still: asking for a longer tail also stretched the
            // geometry, and asking for a bigger room also made it ring.  In a
            // real space they are independent — a large hall full of drapes
            // decays fast, a small tiled room rings for seconds.  Geometry
            // (minMs / maxMs above) stays on SIZE; RT60 moves to TAIL.
            const float rt60  = kHallRt60Min
                              * std::pow (kHallRt60Max / kHallRt60Min,
                                          juce::jlimit (0.0f, 1.0f, tail));
            const float maxSamps = kFdnMaxMs * 0.001f * fs - 8.0f;

            for (int c = 0; c < kN; ++c)
            {
                // Log-spread, jittered lengths: deliberately NOT harmonically
                // related, so the modes never stack into an audible pitch.
                const float u  = (float) c / (float) (kN - 1);
                const float ji = 0.92f + 0.16f * hashToUnit ((unsigned) (c * 40503u + 7u));
                const float ms = minMs * std::pow (maxMs / minMs, u) * ji;

                fdnTarget[c] = juce::jlimit (4.0f, maxSamps, ms * 0.001f * fs);

                // ── DAMPING COMPENSATED FOR LINE LENGTH ─────────────────────
                //
                // One shared damping coefficient is applied ONCE PER PASS
                // through each line, and the lines differ in length by nearly
                // 3:1 — so the short ones were filtered nearly three times as
                // often per second as the long ones.  The result is a tail
                // whose high end dies unevenly across the modes: some die fast,
                // some hang on, and the survivors are heard as a metallic ring
                // rather than as air.  This is the harshness.
                //
                // Scaling each line's cutoff by its length relative to the mean
                // makes the damping per SECOND equal instead of per pass, which
                // is what a real room does — absorption is a property of the
                // surfaces, not of how often the wave happens to hit them.
                const float meanSamps = (minMs + maxMs) * 0.5f * 0.001f * fs;
                const float lenRatio  = juce::jlimit (0.35f, 3.0f,
                                            fdnTarget[c] / juce::jmax (1.0f, meanSamps));
                const float hz        = juce::jlimit (500.0f, 20000.0f,
                                            dampHzBase * lenRatio);
                fdnDampCoef[c] = std::exp (-kTwoPi * hz / fs);

                // RT60 -> per-line gain: exactly 60 dB of decay in rt60 seconds.
                const float tSec = fdnTarget[c] / fs;
                fdnGain[c] = juce::jlimit (0.0f, 0.995f,
                                 std::pow (10.0f, -3.0f * tSec / juce::jmax (0.05f, rt60)));
            }

            if (! primed)   // first block: jump to target instead of slewing from 0
            {
                for (int c = 0; c < kN; ++c) fdnCur[c] = fdnTarget[c];
                preCur   = preTarget;
                preXfade = 1.0f;
                primed   = true;
            }

            // Gentler than the old 800 + 17000*(1-d)^2: that reached its floor
            // far too early, so a moderate damp setting already sounded like a
            // heavily absorbent room rather than air.

            // ── THE BAND FILTER SHAPES THE SEND, SO ONLY THE WET IS TOUCHED ──
            //
            // Placed here, between the pre-delay and the tank, which is the
            // whole reason it works the way Rob asked: the DRY path further
            // down is `inL * dry` straight from the untouched input, so nothing
            // this does can reach it.  The tank never SEES the filtered-out
            // material at all.
            //
            // Send-side rather than return-side on purpose.  Filtering the
            // return would let low frequencies circulate through eight
            // recirculating lines first - intermodulating, eating headroom -
            // and only then be discarded: all of the mud's side effects, none
            // of the mud.  Filtering the send means it was never there.
            //
            // The left handle REPLACES kHallSendHpHz, which was a hard-coded
            // 150 Hz nobody could reach.  hp01 < 0 means "not supplied" and
            // falls back to exactly that, so a caller using the short form is
            // unchanged.
            const float hpHz = (hp01 < 0.0f)
                                 ? kHallSendHpHz
                                 : 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, hp01));
            const float lpHz = 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, lp01));

            const float sendHpCoef = std::exp (-kTwoPi * juce::jlimit (20.0f, 20000.0f, hpHz) / fs);
            const float sendLpCoef = std::exp (-kTwoPi * juce::jlimit (20.0f, 20000.0f, lpHz) / fs);
            const bool  doSendLp   = (lpHz < 19000.0f);

            const float lowCoef  = std::exp (-kTwoPi * kLowCutHz / fs);

            // ── TANK MODULATION: SHALLOWER AGAIN ────────────────────────────
            //
            // With the cubic interpolator above, a sweep no longer changes the
            // tone - so the remaining reason to keep the depth down is the
            // pitch side: each line's moving pointer detunes it slightly, and
            // eight detuned copies of the same energy beat against each other.
            // That beating IS the residual tremolo, and it scales with depth.
            //
            // Halved. Enough movement to stop the FDN modes locking into an
            // audible ring, little enough that the beating drops below the tail.
            //
            // I DID CHECK the LFO rates before touching this: they look like an
            // arithmetic series but the (c*c)%5 term breaks it up, and only 2 of
            // the 23 pairwise beat frequencies are integer multiples of a common
            // one. The rates are not the problem, so they are left alone.
            const float modDepth = 0.30f + 0.55f * size;                  // samples
            const float modSlow  = 0.55f;                                 // rate trim

            // ── GEOMETRY SLEW: 30 ms WAS THE OTHER "STRANGE NOISE" ──────────
            //
            // Same Doppler fault as the pre-delay, times eight.  Dragging SIZE
            // retunes every FDN line at once, and a 30 ms slew across tens of
            // milliseconds of delay is a pitch ratio big enough to hear as a
            // chirp on the whole tail.
            //
            // A crossfade per line would cost eight extra reads a sample.  A
            // room does not resize instantly anyway, so the honest fix is to let
            // it take the time a swell takes: at ~1.5 s the same move is a
            // fraction of a semitone spread over long enough to read as the
            // space opening up, which is what the knob is FOR.
            const float slew     = 1.0f - std::exp (-1.0f / (1.500f * fs));  // ~1.5 s

            for (int i = 0; i < n; ++i)
            {
                const float inL = L[i], inR = R[i];

                // ── PRE-DELAY: CROSSFADE, NEVER SLIDE ───────────────────────
                //
                // This used to slew preCur toward preTarget and read from the
                // moving position.  Moving a delay READ POINTER is a Doppler
                // shift -- the rate of change IS the pitch ratio -- so dragging
                // PRE from 25 ms to 200 ms swept every sample already in the line
                // through a huge downward glide.  That is the "strange noise":
                // not distortion, a pitch-shifted whoosh of the recent past.
                //
                // Reading two FIXED taps and crossfading between them has no
                // Doppler at all: each tap plays at its own speed, and the fade
                // is a level move.  Both taps carry the same material a few ms
                // apart, so the overlap is a brief flange rather than a glide.
                preL.write (inL); preR.write (inR);

                if (preXfade < 1.0f)
                {
                    preXfade = juce::jmin (1.0f, preXfade + preXfadeStep);
                    if (preXfade >= 1.0f) preCur = preTarget;   // arrived: retire the old tap
                }

                const auto tap = [] (DelayLine& dl, float pos, float dryIn) noexcept
                { return (pos > 0.5f) ? dl.read (pos) : dryIn; };

                float dL, dR;
                if (preXfade >= 1.0f)
                {
                    dL = tap (preL, preCur, inL);
                    dR = tap (preR, preCur, inR);
                }
                else
                {
                    const float a = preXfade, b = 1.0f - a;
                    dL = tap (preL, preCur, inL) * b + tap (preL, preTarget, inL) * a;
                    dR = tap (preR, preCur, inR) * b + tap (preR, preTarget, inR) * a;
                }

                // ── stereo -> 8 channels.  Keep the L/R difference alive: the
                //    old reverb mono-summed here, which is why it had no image.
                // Send high-pass: keep low energy OUT of the tank entirely.
                // Separate from the in-loop low-cut, which only stops what is
                // already circulating from building up.
                sendHpL = (1.0f - sendHpCoef) * dL + sendHpCoef * sendHpL;
                sendHpR = (1.0f - sendHpCoef) * dR + sendHpCoef * sendHpR;
                float sL = dL - sendHpL;
                float sR = dR - sendHpR;

                if (doSendLp)
                {
                    sendLpL = (1.0f - sendLpCoef) * sL + sendLpCoef * sendLpL;
                    sendLpR = (1.0f - sendLpCoef) * sR + sendLpCoef * sendLpR;
                    sL = sendLpL;
                    sR = sendLpR;
                }

                const float mid  = 0.5f * (sL + sR);
                const float side = 0.5f * (sL - sR);
                float ch[kN];
                for (int c = 0; c < kN; ++c)
                    ch[c] = mid + ((c & 1) ? -side : side);

                // ── diffuser: delay -> polarity flip -> Hadamard, x4 ────────
                for (int s = 0; s < kDiffStages; ++s)
                {
                    for (int c = 0; c < kN; ++c)
                    {
                        diff[s][c].write (ch[c]);
                        ch[c] = diff[s][c].read (diffDelay[s][c]) * diffSign[s][c];
                    }
                    hadamard8 (ch);
                }

                // ── FDN: read (modulated) ───────────────────────────────────
                float rd[kN];
                for (int c = 0; c < kN; ++c)
                {
                    fdnCur[c] += (fdnTarget[c] - fdnCur[c]) * slew;

                    const float lfo = std::sin (lfoPhase[c]);
                    lfoPhase[c] += lfoInc[c] * modSlow;
                    if (lfoPhase[c] > kTwoPi) lfoPhase[c] -= kTwoPi;

                    rd[c] = fdn[c].read (juce::jmax (2.0f, fdnCur[c] + lfo * modDepth));
                }

                // taps: even lines -> L, odd -> R
                float wetL = 0.0f, wetR = 0.0f;
                for (int c = 0; c < kN; c += 2) wetL += rd[c];
                for (int c = 1; c < kN; c += 2) wetR += rd[c];
                wetL *= 0.5f * kFdnWetGain;
                wetR *= 0.5f * kFdnWetGain;

                advanceXfade();
                wetL *= xfadeGain;
                wetR *= xfadeGain;

                // ── feedback: damp -> low-cut -> RT60 gain -> Householder ────
                float fb[kN];
                for (int c = 0; c < kN; ++c)
                {
                    const float dc = fdnDampCoef[c];
                    fdnLp[c] = (1.0f - dc) * rd[c] + dc * fdnLp[c];
                    float v  = fdnLp[c];

                    fdnHp[c] = (1.0f - lowCoef) * v + lowCoef * fdnHp[c];
                    v -= fdnHp[c];                       // one-pole high-pass

                    fb[c] = v * fdnGain[c];
                }
                householder8 (fb);

                for (int c = 0; c < kN; ++c)
                    fdn[c].write (ch[c] + fb[c] + kAntiDenorm);

                // DRY AT UNITY, wet summed on top.  The old crossfade meant that
                // reaching for a bigger tail necessarily removed the source —
                // the exact opposite of a hall, where the dry is untouched and
                // the space sits behind it.  MIX is now a send level.
                // ER IS FED FROM THE RAW SEND, not from dL/dR.  Those are
                // post-pre-delay and post the tank's own send filter; a
                // reflection that arrives after the 25 ms hall floor is not an
                // early reflection, and the send high-pass exists to stop low
                // energy ACCUMULATING in the loop - which is a problem ER,
                // having no feedback, does not have.  It carries its own fixed
                // low cut instead.
                float erL = 0.0f, erR = 0.0f;
                if (erOn) er.tick (inL, inR, erL, erR);

                L[i] = inL * dry + (wetL * tailAmt + erL * erAmt) * mix;
                R[i] = inR * dry + (wetR * tailAmt + erR * erAmt) * mix;
            }
        }

        //======================================================================
        //  ALGO 1 — PLATE  (Dattorro figure-of-eight tank)
        //======================================================================
        void processPlate (float* L, float* R, int n, float size, float damp, float mix,
                           float dry = 1.0f)
        {
            const float fs = (float) sampleRate;

            const float decay = juce::jlimit (0.10f, 0.78f, 0.30f + 0.48f * size);  // RT60 ~1.1 -> ~4.4 s
            const float dampC = juce::jlimit (0.0f,  0.95f, 0.05f + 0.80f * damp);
            const float bw    = juce::jlimit (0.10f, 0.9999f, 0.9995f - 0.35f * damp);
            const float dd1   = 0.70f;                                        // decay diffusion 1
            const float dd2   = juce::jlimit (0.25f, 0.50f, decay + 0.15f);   // decay diffusion 2
            // (the old pre-delay slew lived here; the crossfade below replaced it)

            if (! primed) { preCur = preTarget; preXfade = 1.0f; primed = true; }

            for (int i = 0; i < n; ++i)
            {
                const float inL = L[i], inR = R[i];

                // Same crossfade as the hall -- the Plate shares the pre-delay
                // lines, so it shared the Doppler glide too.
                if (preXfade < 1.0f)
                {
                    preXfade = juce::jmin (1.0f, preXfade + preXfadeStep);
                    if (preXfade >= 1.0f) preCur = preTarget;
                }
                preL.write (inL); preR.write (inR);

                const auto ptap = [] (DelayLine& dl, float pos, float dryIn) noexcept
                { return (pos > 0.5f) ? dl.read (pos) : dryIn; };

                float dL, dR;
                if (preXfade >= 1.0f)
                {
                    dL = ptap (preL, preCur, inL);
                    dR = ptap (preR, preCur, inR);
                }
                else
                {
                    const float a = preXfade, b = 1.0f - a;
                    dL = ptap (preL, preCur, inL) * b + ptap (preL, preTarget, inL) * a;
                    dR = ptap (preR, preCur, inR) * b + ptap (preR, preTarget, inR) * a;
                }
                float x = 0.5f * (dL + dR);

                // input bandwidth (a plate is bright — only roll off a little)
                pBw = bw * x + (1.0f - bw) * pBw;
                x   = pBw;

                // 4 series input allpasses
                for (int a = 0; a < 4; ++a)
                    x = allpass (pAp[a], x, pApDelay[a], pApGain[a]);

                // excursion: modulating the tank allpasses is what stops a plate
                // from ringing on a fixed set of modes.
                const float exA = pExcursion * std::sin (pLfoPhase);
                const float exB = pExcursion * std::sin (pLfoPhase + 1.61803f);
                pLfoPhase += pLfoInc;
                if (pLfoPhase > kTwoPi) pLfoPhase -= kTwoPi;

                // ── half A ──────────────────────────────────────────────────
                float a = x + pTankFb * decay;
                a = allpass (tApA1, a, juce::jmax (2.0f, dApA1 + exA), -dd1);
                tDlA1.write (a);
                a = tDlA1.read (dDlA1);
                pDampA = (1.0f - dampC) * a + dampC * pDampA;
                a = pDampA * decay;
                a = allpass (tApA2, a, dApA2, dd2);
                tDlA2.write (a);
                const float outA = tDlA2.read (dDlA2);

                // ── half B ──────────────────────────────────────────────────
                float b = x + outA * decay;
                b = allpass (tApB1, b, juce::jmax (2.0f, dApB1 + exB), -dd1);
                tDlB1.write (b);
                b = tDlB1.read (dDlB1);
                pDampB = (1.0f - dampC) * b + dampC * pDampB;
                b = pDampB * decay;
                b = allpass (tApB2, b, dApB2, dd2);
                tDlB2.write (b);
                pTankFb = tDlB2.read (dDlB2) + kAntiDenorm;

                // ── 7 taps per side ─────────────────────────────────────────
                const float wetL = 0.6f * kPlateWetGain * ( tDlB1.read (pTapL[0]) + tDlB1.read (pTapL[1])
                                          - tApB2.read (pTapL[2]) + tDlB2.read (pTapL[3])
                                          - tDlA1.read (pTapL[4]) - tApA2.read (pTapL[5])
                                          - tDlA2.read (pTapL[6]) );

                const float wetR = 0.6f * kPlateWetGain * ( tDlA1.read (pTapR[0]) + tDlA1.read (pTapR[1])
                                          - tApA2.read (pTapR[2]) + tDlA2.read (pTapR[3])
                                          - tDlB1.read (pTapR[4]) - tApB2.read (pTapR[5])
                                          - tDlB2.read (pTapR[6]) );

                advanceXfade();

                // SUMMED, NOT CROSSFADED - this line is the dimming.  It read
                // `inL * (1 - mix)`, so a plate at 50 % wet threw away half the
                // instrument.  The FDN twenty lines up never did that, which is
                // why the two algorithms felt like different effects.
                L[i] = inL * dry + wetL * xfadeGain * mix;
                R[i] = inR * dry + wetR * xfadeGain * mix;
            }
        }

        //----------------------------------------------------------------------
        // One step of the engine-swap fade.  Idle (dir 0) is the overwhelmingly
        // common case and costs a single compare.
        void advanceXfade() noexcept
        {
            if (xfadeDir == 0) return;
            xfadeGain += (float) xfadeDir * xfadeStep;
            if      (xfadeGain >= 1.0f) { xfadeGain = 1.0f; xfadeDir = 0; }
            else if (xfadeGain <= 0.0f) { xfadeGain = 0.0f; }   // hold; swap next block
        }

        //======================================================================
        //  State
        //======================================================================
        double sampleRate  = 44100.0;
        int    algo        = AlgoHallRoom;   // engine currently clocked
        float  fdnDampCoef[kN] {};           // per line — see processFdn
        int    pendingAlgo = AlgoHallRoom;   // engine requested via setAlgorithm()
        bool   primed      = false;

        // engine-swap crossfade
        float  xfadeGain = 1.0f;             // wet trim, 1 = normal
        int    xfadeDir  = 0;                // 0 idle, -1 fading out, +1 fading in
        float  xfadeStep = 0.0f;             // per-sample increment (20 ms)

        // shared pre-delay.  preCur is the tap currently sounding and preTarget
        // the one being faded in -- see the crossfade in processFdn.  They are
        // equal whenever preXfade has reached 1.
        DelayLine preL, preR;
        float     preTarget = 0.0f, preCur = 0.0f;
        float     preXfade = 1.0f, preXfadeStep = 0.0f;

        // HALL/ROOM
        DelayLine diff[kDiffStages][kN];
        float     diffDelay[kDiffStages][kN] {};
        float     diffSign [kDiffStages][kN] {};

        DelayLine fdn[kN];
        float     fdnTarget[kN] {}, fdnCur[kN] {}, fdnGain[kN] {};
        float     fdnLp[kN] {},     fdnHp[kN] {};
        // Hall send high-pass state (one per output channel) — keeps low
        // energy out of the tank.  See kHallSendHpHz.
        EarlyReflectionsFx er;

        float     sendHpL = 0.0f,   sendHpR = 0.0f;
        float     sendLpL = 0.0f,   sendLpR = 0.0f;
        float     lfoPhase[kN] {},  lfoInc[kN] {};

        // PLATE
        DelayLine pAp[4];
        float     pApDelay[4] {}, pApGain[4] {};
        DelayLine tApA1, tDlA1, tApA2, tDlA2;
        DelayLine tApB1, tDlB1, tApB2, tDlB2;
        float     dApA1 = 0.0f, dDlA1 = 0.0f, dApA2 = 0.0f, dDlA2 = 0.0f;
        float     dApB1 = 0.0f, dDlB1 = 0.0f, dApB2 = 0.0f, dDlB2 = 0.0f;
        float     pTapL[7] {}, pTapR[7] {};
        float     pBw = 0.0f, pDampA = 0.0f, pDampB = 0.0f, pTankFb = 0.0f;
        float     pExcursion = 0.0f, pLfoPhase = 0.0f, pLfoInc = 0.0f;
    };

    //==========================================================================
}
