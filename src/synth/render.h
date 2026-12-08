// render.h - one sub-block (at most 256 samples) on the audio thread: global modulation, each voice's
// pitch, spectral settings, noise and pan per control frame (32 samples), the dispatch of the partial
// jobs to the worker pool, the voice mix with the amplitude envelopes and the Sub sine, the noise
// layer, then FX and Volume. The modulation sources themselves are in synth/motion.h.
// Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_RENDER_H
#define NOCTO_SYNTH_RENDER_H

#include "synth/plugin.h"

namespace ncs {

// =========================================================================================
// Rendering
// =========================================================================================
inline void NoctoSynth::renderSub(float* outL, float* outR, int len)
{
    subLen_ = len;
    nFrames_ = (len + kCtrl - 1) / kCtrl;
    waveDirty_ = waveChanged_;
    waveChanged_ = false;
    patStepSource(len);                                   // the Step source follows the pattern

    // Global per-frame values: smoothed parameters, synced LFO phases, Sweep.
    for (int f = 0; f < nFrames_; ++f)
    {
        const int flen = frameLen(f);
        for (int i = 0; i < kNumSmoothed; ++i)
        {
            float& s = smooth_[i];
            const float t = smoothT_[i];
            if (s != t)
            {
                s += (t - s) * smoothCoef_;
                if (std::fabs(t - s) < 1e-5f * (1.0f + std::fabs(t))) s = t;
            }
            fsm_[f][i] = s;
        }
        globalLfos(f, flen);
        globalOrbit(f, flen);
        sweepPh_ += sweepRate_ * (float)flen / fs_;
        sweepPh_ -= std::floor(sweepPh_);
        fSweepPos_[f] = 3.5f + 3.0f * std::sin(2.0f * kPi * sweepPh_);
    }
    gLfoOut_[0] = fLfoG_[nFrames_ - 1][0];
    gLfoOut_[1] = fLfoG_[nFrames_ - 1][1];
    // Swirl: where the partial classes stand on their circle at the end of this sub-block.
    swirlPh_ += swirlRate_ * (float)len / fs_;
    swirlPh_ -= std::floor(swirlPh_);
    for (int k = 0; k < 8; ++k) swirlSin_[k] = std::sin(2.0f * kPi * (swirlPh_ + kSwirlTurn[k]));

    trackChordRoot();
    int numJobs = 0;
    int newest = -1;
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        Voice& v = voices_[vi];
        if (!v.active) continue;
        prepareVoice(vi);
        const VoiceCtrl& c = ctrl_[vi];
        v.firstJob = numJobs;
        v.numJobs = (c.count / 4) / c.chunkGroups;
        for (int j = 0; j < v.numJobs; ++j)
            jobs_[numJobs++] = Job{vi, j * c.chunkGroups, (j + 1) * c.chunkGroups};
        if (!v.bench && (newest < 0 || v.order > voices_[newest].order)) newest = vi;
    }
    if (newest >= 0)
    {
        std::memcpy(lastSrc_, voices_[newest].src, sizeof(lastSrc_));
        lfoShow_[0] = voices_[newest].lfoOut[0];
        lfoShow_[1] = voices_[newest].lfoOut[1];
        lfoShowValid_ = true;
        const Spec& s = ctrl_[newest].spec[nFrames_ - 1];   // Morph Now / Bright Now: as modulated
        morphShow_ = s.morphF;
        brightShow_ = s.bright;
        morphYShow_ = s.morphY;
        scanShow_ = s.scan;
        cloudShow_ = s.cloud;
        ascShow_ = voices_[newest].ascPh;
    }
    else lfoShowValid_ = false;
    // The partial jobs: on the shared worker pool, or right here when another instance is using it.
    if (pool_) pool_->run(&NoctoSynth::jobEntry, this, numJobs);
    else for (int j = 0; j < numJobs; ++j) runJob(j);

    std::memset(mixL_, 0, sizeof(float) * (size_t)len);
    std::memset(mixR_, 0, sizeof(float) * (size_t)len);
    std::memset(noiseAcc_, 0, sizeof(noiseAcc_));
    bool anyNoise = false;
    int noiseVoices = 0;
    float active = 0.0f;
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        Voice& v = voices_[vi];
        if (!v.active) continue;
        const VoiceCtrl& c = ctrl_[vi];
        const float* first = &jobOut_[(size_t)v.firstJob * kMaxSub * 2];
        std::memcpy(voiceL_, first, sizeof(float) * (size_t)len);
        std::memcpy(voiceR_, first + kMaxSub, sizeof(float) * (size_t)len);
        for (int j = 1; j < v.numJobs; ++j)
        {
            const float* src = &jobOut_[(size_t)(v.firstJob + j) * kMaxSub * 2];
            for (int i = 0; i < len; ++i) { voiceL_[i] += src[i]; voiceR_[i] += src[kMaxSub + i]; }
        }
        for (int j = 0; j < v.numJobs; ++j) active += jobActive_[v.firstJob + j];
        for (int f = 0, i = 0; f < nFrames_; ++f)
        {
            const int end = i + kCtrl < len ? i + kCtrl : len;
            const int flen = end - i;
            // loudness compensation for Brightness / Odd/Even / Formant: sqrt(power before / after)
            // It moves to a refresh's new value over the frames the partials take to reach theirs.
            if (!c.norm) { v.normCur = v.normTarget = 1.0f; v.normLeft = 0; }
            else
            {
                if (c.dirty[f] == VoiceCtrl::kFull)
                {
                    float sb = 0.0f, sa = 0.0f;
                    for (int j = 0; j < v.numJobs; ++j) { sb += jobNorm_[v.firstJob + j][f][0]; sa += jobNorm_[v.firstJob + j][f][1]; }
                    v.normTarget = sa > 1e-20f ? clampf(std::sqrt(sb / sa), 0.0625f, 16.0f) : 1.0f;
                    v.normLeft = c.span[f];
                }
                if (v.normLeft > 0) { v.normCur += (v.normTarget - v.normCur) / (float)v.normLeft; --v.normLeft; }
            }
            const float gEnd = v.normCur * c.vol[f] * v.velGain;
            const float gStep = (gEnd - v.gainPrev) / (float)flen;
            float g = v.gainPrev;
            float e = 0.0f;
            const bool own = c.ownEnv;                    // Strum: the copies carry their own amp envelopes
            // Sub: one sine under the note, centred, after the loudness compensation (so Brightness
            // and the filters never change its level). Level ramps per frame like the partials.
            const float sEnd = c.subAmp[f] * c.vol[f] * v.velGain;
            if (sEnd > 0.0f || v.subPrev > 0.0f)
            {
                const float sStep = (sEnd - v.subPrev) / (float)flen, cr = c.subCr[f], ci = c.subCi[f];
                float sa = v.subPrev, re = v.subRe, im = v.subIm;
                for (; i < end; ++i)
                {
                    e = v.env.process();
                    g += gStep;
                    sa += sStep;
                    const float t = re * cr - im * ci;
                    im = re * ci + im * cr;
                    re = t;
                    const float s = own ? g : e * g, sub = e * sa * im;
                    mixL_[i] += voiceL_[i] * s + sub;
                    mixR_[i] += voiceR_[i] * s + sub;
                }
                const float nrm = 1.5f - 0.5f * (re * re + im * im);   // keep |phasor| = 1
                v.subRe = re * nrm;
                v.subIm = im * nrm;
            }
            else
                for (; i < end; ++i)
                {
                    e = v.env.process();
                    g += gStep;
                    const float s = own ? g : e * g;
                    mixL_[i] += voiceL_[i] * s;
                    mixR_[i] += voiceR_[i] * s;
                }
            v.subPrev = sEnd;
            v.gainPrev = gEnd;
            v.level = e * gEnd;
            if (c.hasNoise && c.noiseEnv[f] > 0.0f)      // noise power: (Noise Env x amp envelope x velocity x volume)^2
            {
                const float a = (c.noiseAmp ? e : 1.0f) * c.noiseEnv[f] * v.velGain * c.vol[f];
                const float side = a * a * c.noiseSide[f], mid = a * a - side;
                const float* p = c.noiseP[f];
                for (int b = 0; b < kBands; ++b) noiseAcc_[0][f][b] += p[b] * mid;
                if (side > 0.0f) for (int b = 0; b < kBands; ++b) noiseAcc_[1][f][b] += p[b] * side;
                anyNoise = true;
            }
        }
        if (c.hasNoise) ++noiseVoices;
        if (v.count > quality_) v.count = quality_;
        if (v.copies > copies_) v.copies = copies_;
        v.needTargets = false;
        // A voice ends with its amp envelope. With Noise Env on Env 2 or Clap its noise has its own
        // envelope, so it stays until that has ended too; a strummed voice until its last copy has.
        if (!v.env.isActive() && !(c.hasNoise && !c.noiseAmp && v.env2.isActive()) && !copiesAlive(v)) freeVoice(v);
    }
    noiseVoices_ = noiseVoices;
    renderNoise(len, anyNoise);
    // Per-instance matrix destinations (the Halo's and the FX's): they follow the instance-wide sources
    // as they are now (wheel, aftertouch, bend, CC74, the macros) and, for per-voice sources, the newest
    // voice (or the last one).
    instanceSources(lastSrc_, smooth_);
    std::memset(instMod_, 0, sizeof(instMod_));
    matrix(lastSrc_, instMod_);
    patGate(mixL_, mixR_, len);                           // Pattern Gate: chops the voices and the noise, not the Halo or the FX
    renderHalo(mixL_, mixR_, len);                        // adds the noise layer too

    fxStage(mixL_, mixR_, len);

    float peak = blockPeak_;
    for (int i = 0; i < len; ++i)
    {
        gain_ += (gainTarget_ - gain_) * gainCoef_;
        const float g = gain_ * kHeadroom;
        const float l = mixL_[i] * g, r = mixR_[i] * g;
        outL[i] += l;
        if (outR) outR[i] += r;
        const float a = std::fabs(l) > std::fabs(r) ? std::fabs(l) : std::fabs(r);
        if (a > peak) peak = a;
    }
    blockPeak_ = peak;
    partialAccum_ += (double)active * len;
    partialSamples_ += len;
    ctrlFrame_ += (uint32_t)nFrames_;
}

inline int NoctoSynth::frameLen(int f) const { return subLen_ - f * kCtrl < kCtrl ? subLen_ - f * kCtrl : kCtrl; }

inline float NoctoSynth::globalRand()
{
    rng_ = rng_ * 1664525u + 1013904223u;
    return (float)(int32_t)rng_ * 4.656612873e-10f;
}

// -----------------------------------------------------------------------------------------
// Audio thread, before a dispatch: modulation, pitch and the spectral settings (Spec) of every
// control frame of one voice, the copies and their gains, pan gains, and which frames are refreshed.
// -----------------------------------------------------------------------------------------
inline void NoctoSynth::prepareVoice(int vi)
{
    Voice& v = voices_[vi];
    VoiceCtrl& c = ctrl_[vi];
    bool force = v.needTargets;

    // Partial and unison-copy bookkeeping: new partials / copies start silent (their phasors at
    // fixed or scattered start phases), extra ones fade out during this sub-block.
    const int q = quality_, nu = copies_;
    if (v.count < q || v.copies < nu)
    {
        const int newCount = v.count > q ? v.count : q;
        const int newCopies = v.copies > nu ? v.copies : nu;
        // Copy 0 starts as if the wave were already r of a period in (r random per note): the
        // waveform is the same, but voices of a chord do not all peak together at note on.
        const double ang = 2.0 * 3.14159265358979 * (double)v.phaseR;
        const double zr = std::cos(ang), zi = std::sin(ang);
        for (int u = 0; u < newCopies; ++u)
        {
            const int from = u < v.copies ? v.count / 4 : 0;  // a new copy needs every group
            PartialBank& pb = banks_[vi * kMaxUnison + u];
            double kr = 1.0, ki = 0.0;                    // (zr + i zi)^k
            for (int k = 0; k < from * 4 && u == 0; ++k) { const double t = kr * zr - ki * zi; ki = kr * zi + ki * zr; kr = t; }
            for (int g = from; g < newCount / 4; ++g)
            {
                if (u == 0)
                    for (int k = 0; k < 4; ++k)
                    {
                        const double t = kr * zr - ki * zi;
                        ki = kr * zi + ki * zr;
                        kr = t;
                        pb.re[g][k] = (float)kr;
                        pb.im[g][k] = (float)ki;
                    }
                else
                    for (int k = 0; k < 4; ++k)
                    {
                        const int p = ((g * 4 + k) * 5 + u * 23) & 63;
                        pb.re[g][k] = phaseRe_[p];
                        pb.im[g][k] = phaseIm_[p];
                    }
                pb.cr[g] = splat(1.0f); pb.ci[g] = vzero();
                pb.amp[g] = vzero(); pb.tgt[g] = vzero();
            }
        }
        for (int g = v.count / 4; g < newCount / 4; ++g)  // new partials fade in through Blur
        {
            aux_[vi].bAmp[g] = vzero();
            aux_[vi].bRat[g] = aux_[vi].rEff[g] = harmonicRatio(g);
            aux_[vi].gph[g] = aux_[vi].gsc[g] = aux_[vi].lr[g] = vzero();
            aux_[vi].glen[g] = splat(1.0f);
        }
        v.count = newCount;
        v.copies = newCopies;
        v.lastF0 = -1.0f;                                 // new partials need their rotations
        force = true;
    }
    if (v.count > q || v.copies > nu) force = true;       // the extra ones fade out this sub-block
    c.count = v.count;
    c.countTarget = q;
    c.copies = v.copies;
    c.copiesTarget = nu;
    c.chunkGroups = c.copies == 1 ? 16 : (c.copies == 2 ? 8 : kMinChunkGroups);
    for (int u = 0; u < kMaxUnison; ++u) c.cg0[u] = v.cgPrev[u];

    const float pitchOffset = v.bench ? 0.0f : transpose_ + bendRaw_ * bendRange_;
    const float note = v.targetNote + (v.bench ? 0.0f : transpose_);
    bool shapeAny = false, noiseAny = false;
    uint8_t noisy[kMaxFrames] = {};
    float lastMod[kNumModDst] = {};
    for (int f = 0; f < nFrames_; ++f)
    {
        const int flen = frameLen(f);
        const float* sm = fsm_[f];
        const float dt = (float)flen / fs_;
        // --- glide ---
        if (v.curNote != v.targetNote)
        {
            const float k = v.glideCoef >= 1.0f ? 1.0f : v.glideCoef * (float)flen / (float)kCtrl;
            v.curNote += (v.targetNote - v.curNote) * k;
            if (std::fabs(v.targetNote - v.curNote) < 1e-3f) v.curNote = v.targetNote;
        }
        const float tOn = (float)v.tOn;
        // --- modulation sources ---
        float e2 = 0.0f;
        for (int i = 0; i < flen; ++i) e2 = v.env2.process();
        float* S = v.src;
        S[kMsOff] = 0.0f;
        S[kMsVel] = v.vel01;
        instanceSources(S, sm);                           // wheel, aftertouch, bend, CC74, the macros, Step
        if (v.patVoice) S[kMsStep] = v.stepLvl;           // a pattern's note keeps its own step's level
        S[kMsKey] = (note - 60.0f) * (1.0f / 64.0f);
        S[kMsEnv2] = e2 * ((1.0f - env2Vel_) + env2Vel_ * v.vel01);
        S[kMsRand] = v.rnd;
        S[kMsPolyAT] = v.polyAT;
        S[kMsAmpEnv] = v.env.level();
        voiceOrbit(v, f, dt);                             // the Orbit: a source too (0 while Orbit Shape is Off)
        S[kMsOrbitX] = v.orb.x;
        S[kMsOrbitY] = v.orb.y;
        float M[kNumModDst] = {};
        for (int l = 0; l < 2; ++l)                       // LFOs: per voice, or shared when tempo-synced
        {
            float out = 0.0f;
            {                                             // always run: the screen shows them
                if (lfoSync_[l]) out = fLfoG_[f][l];
                else
                {
                    const float rate = lfoRate_[l] * (anyMatrix_ ? std::exp2(4.0f * clampf(v.mod[kMdLfo1Rate + l], -1.0f, 1.0f)) : 1.0f);
                    out = voiceLfo(v, l, rate * dt);
                }
                if (lfoFade_[l] > 0.5f) out *= clampf(tOn * 1000.0f / lfoFade_[l], 0.0f, 1.0f);
            }
            v.lfoOut[l] = out;
            S[kMsLfo1 + l] = out;
        }
        if (anyMatrix_) matrix(S, M);
        std::memcpy(v.mod, M, sizeof(M));

        // --- pitch ---
        float pitch = v.curNote + pitchOffset + M[kMdPitch] * 12.0f;
        if (pitchEnvAmt_ != 0.0f && !v.bench)
            pitch += pitchEnvAmt_ * v.pitchEnvScale * std::exp(-tOn * 4.6f / (pitchEnvDecay_ * 0.001f));
        const float vibCents = vibDepth_ + M[kMdVibDepth] * 100.0f;
        if (vibCents > 0.0f && !v.bench)
        {
            v.vibPh += vibRate_ * dt;
            v.vibPh -= std::floor(v.vibPh);
            pitch += vibCents * 0.01f * std::sin(2.0f * kPi * v.vibPh);
        }
        const float f0 = 440.0f * std::exp2((pitch - 69.0f) * (1.0f / 12.0f));

        // --- spectral settings for this frame ---
        Spec s = Spec();
        s.f0 = f0;
        s.lf0 = std::log2(f0);
        // Morph and Morph Y, with the Orbit travelling round that point
        const float orbit = orbitShape_ != kOrbOff ? 0.5f * clampf(sm[smOrbitSize] + M[kMdOrbitSize], 0.0f, 1.0f) : 0.0f;
        s.morphF = clampf(sm[smMorph] + M[kMdMorph] + orbit * v.orb.x, 0.0f, 1.0f);
        s.morphY = clampf(sm[smMorphY] + M[kMdMorphY] + orbit * v.orb.y, 0.0f, 1.0f);
        s.scan = clampf(sm[smScan] + M[kMdScan], 0.0f, 1.0f);
        const float bal = clampf(sm[smBalance] + M[kMdBalance], -1.0f, 1.0f);
        s.morphA = bal >= 0.0f ? s.morphF + (1.0f - s.morphF) * bal : s.morphF * (1.0f + bal);
        s.bright = clampf(sm[smBright] + M[kMdBright] - velBright_ * (1.0f - v.vel01), -1.0f, 1.0f);
        const float oe = clampf(sm[smOddEven] + M[kMdOddEven], -1.0f, 1.0f);
        s.oddG = oe > 0.0f ? 1.0f - oe : 1.0f;
        s.evenG = oe < 0.0f ? 1.0f + oe : 1.0f;
        const float st = clampf(sm[smStretch] + M[kMdStretch], -1.0f, 1.0f);
        s.stretch = 0.3f * st * std::fabs(st);
        s.shift = clampf(sm[smShift] + M[kMdShift] * 500.0f, -500.0f, 500.0f);
        const float fmt = clampf(sm[smFormant] + M[kMdFormant] * 24.0f, -24.0f, 24.0f);
        s.fmtInv = std::exp2(-fmt * (1.0f / 12.0f));
        s.warp = (fmt != 0.0f || follow_ > 0.0f) ? 1 : 0;
        s.fmtFac = 1.0f;
        if (s.warp)
        {
            const float fol = follow_ > 0.0f ? std::exp2(follow_ * (s.lf0 - std::log2(kGenRefHz))) : 1.0f;
            s.fmtFac = s.fmtInv * fol;
        }
        const float blur = clampf(blur_ + M[kMdBlur], 0.0f, 1.0f);
        if (blur > 0.0f) s.blurK = 1.0f - std::exp(-frameSec_ / (0.002f + 2.0f * blur * blur));
        s.init = v.blurInit ? 1 : 0;
        s.shimmer = clampf(shimmer_ + M[kMdShimmer], 0.0f, 1.0f) * 0.8f;
        s.drift = clampf(drift_ + M[kMdDrift], 0.0f, 1.0f) * (25.0f / 1200.0f);
        float tilt = 0.0f;
        const float tStep = 4.0f * frameSec_;              // Decay / Release Tilt move in ~3 ms steps
        if (decayTilt_ != 0.0f && !v.bench) tilt -= std::floor(tOn / tStep) * tStep * decayTilt_ * 1.5f;
        if (releaseTilt_ != 0.0f && v.tRel >= 0.0) tilt -= std::floor((float)v.tRel / tStep) * tStep * releaseTilt_ * 3.0f;
        s.tiltG = tilt;
        // Bloom: the partials arrive one octave after another. At +-100 the last ones (8 octaves up)
        // are there after 4 s; the time grows with the square of the knob, so small values stay fine.
        // The clock moves in steps (1 to 8 control frames, longer for long blooms) so that a blooming
        // note is not recomputed on every frame.
        const float bl = v.bench ? 0.0f : clampf(bloom_ * v.bloomScale, -1.0f, 1.0f);
        if (bl != 0.0f)
        {
            const float tMax = kBloomMaxSec * bl * bl;
            if (tOn < tMax)
            {
                const float step = frameSec_ * clampf(std::floor(tMax / (200.0f * frameSec_)), 1.0f, 8.0f);
                s.atkK = (bl > 0.0f ? tMax : -tMax) * 0.125f;
                s.tOn = (std::floor(tOn / step) + 1.0f) * step;
            }
        }
        s.filter = filterMode_;
        if (filterMode_ != kFiltOff)
        {
            s.lfc = clampf(sm[smCutoff] + sm[smKeyTrack] * (note - 60.0f) * (1.0f / 12.0f) + M[kMdCutoff] * 6.0f,
                           3.3f, 14.9f);
            s.reso = clampf(sm[smReso] + M[kMdReso], 0.0f, 1.0f);
            s.combInv = std::exp2(-s.lfc);
            if (filterMode_ == kFiltVowel) vowelFormants(s);
        }
        const float sweep = clampf(sm[smSweep], 0.0f, 1.0f);
        if (sweep > 0.0f) { s.sweepD = sweep; s.sweepPos = fSweepPos_[f]; }
        // Chord Lock and Cloud (worked out per partial in partials.h)
        const float lock = clampf(sm[smLock] + M[kMdChordLock], 0.0f, 1.0f);
        if (lock > 0.0f)
        {
            s.lock = lock;
            s.chord = chord_;
            s.lockRoot = chordRootMode_ == kRootFollow ? -1.0f : rootOct_;
        }
        const float cloud = clampf(sm[smCloud] + M[kMdCloud], 0.0f, 1.0f);
        if (cloud > 0.0f)
        {
            const float sc = clampf(sm[smScatter] + M[kMdScatter], 0.0f, 1.0f);
            s.cloud = cloud;
            s.cloudTilt = clampf(sm[smCloudTilt], -1.0f, 1.0f);
            s.scatter = sc * sc;                          // squared: a soft shimmer low down, an octave at the top
        }
        copyFrame(vi, f, s, sm, M, flen);                 // the copies: Detune, Stack, Strum, Ascend
        shapeAny = shapeAny || s.bright != 0.0f || s.oddG != 1.0f || s.evenG != 1.0f || s.warp || s.filter >= kFiltComb;
        c.spec[f] = s;
        v.blurInit = false;
        c.vol[f] = clampf(1.0f + M[kMdVolume], 0.0f, 2.0f);
        // Sub: 1 or 2 octaves below the note; fades out below 20 Hz
        {
            const float fsub = f0 * subRatio_;
            const float lvl = v.bench ? 0.0f : clampf(sm[smSub] + M[kMdSub], 0.0f, 1.0f);
            c.subAmp[f] = lvl * kSubAmp * clampf((fsub - 10.0f) * 0.1f, 0.0f, 1.0f);
            if (c.subAmp[f] > 0.0f || v.subPrev > 0.0f)
            {
                const float w = twoPiOverFs_ * fsub;
                c.subCr[f] = std::cos(w);
                c.subCi[f] = std::sin(w);
            }
            else { c.subCr[f] = 1.0f; c.subCi[f] = 0.0f; }
        }
        // Noise layer: what this voice asks of the noise bank in this frame
        noisy[f] = (uint8_t)noiseFrame(vi, f, s, M, (note - 60.0f) * (1.0f / 12.0f), dt, tOn + dt);
        noiseAny = noiseAny || noisy[f];
        std::memcpy(lastMod, M, sizeof(M));

        v.tOn += dt;
        if (v.tRel >= 0.0) v.tRel += dt;
    }
    c.norm = shapeAny;
    c.ownEnv = v.strum;
    c.copyGains = v.strum || ascend_ != kAscOff;
    for (int u = 0; u < c.copies && !c.copyGains; ++u) c.copyGains = c.cg0[u] != 1.0f || v.cgPrev[u] != 1.0f;
    c.hasNoise = noiseAny;
    c.noiseAmp = noiseEnv_ != kNeEnv2 && noiseEnv_ != kNeClap;
    if (noiseAny)
        for (int f = 0; f < nFrames_; ++f) if (!noisy[f]) c.noiseEnv[f] = 0.0f;
    v.noisePrev = noiseAny;

    // Pan gains (Spread x partial class, Uni Spread x copy), ramped across the sub-block.
    // Swirl turns the classes round the centre: each one swings between the left and right position
    // Spread gives it. The classes are summed before panning (partials.h), so a turning picture costs
    // 8 positions per voice and sub-block, not one per partial.
    const float spread = clampf(fsm_[nFrames_ - 1][smSpread] + lastMod[kMdSpread], 0.0f, 1.0f);
    const float uniSpread = c.copies > 1 ? fsm_[nFrames_ - 1][smUniSpread] : 0.0f;
    const float swirl = spread > 0.0f ? clampf(fsm_[nFrames_ - 1][smSwirl] + lastMod[kMdSwirl], 0.0f, 1.0f) : 0.0f;
    const float swirlPh = swirl > 0.0f ? swirlPh_ : 0.0f;
    for (int u = 0; u < kMaxUnison; ++u) c.pan0[u] = v.pan[u];
    c.panMoving = false;
    if (spread != v.panKey[0] || uniSpread != v.panKey[1] || (float)c.copies != v.panKey[2] || swirl != v.panKey[3] ||
        swirlPh != v.panKey[4])
    {
        const bool fresh = v.panKey[0] < -1.0f;
        v.panKey[0] = spread; v.panKey[1] = uniSpread; v.panKey[2] = (float)c.copies; v.panKey[3] = swirl; v.panKey[4] = swirlPh;
        static const float kUniPan[kMaxUnison + 1][kMaxUnison] = {
            {0, 0, 0, 0}, {0, 0, 0, 0}, {-1, 1, 0, 0}, {-1, 0, 1, 0}, {-1, -0.3333f, 0.3333f, 1}};
        float cls[8];
        for (int k = 0; k < 8; ++k)
            cls[k] = spread * (kClassPan[k] + swirl * (std::fabs(kClassPan[k]) * swirlSin_[k] - kClassPan[k]));
        for (int u = 0; u < kMaxUnison; ++u)
        {
            const float up = uniSpread * kUniPan[c.copies][u];
            float gl[8], gr[8];
            for (int k = 0; k < 8; ++k)
            {
                const float p = clampf(cls[k] + up, -1.0f, 1.0f);
                gl[k] = std::sqrt(1.0f - p);             // equal power, 1 at the centre
                gr[k] = std::sqrt(1.0f + p);
            }
            PanW& w = v.pan[u];
            for (int k = 0; k < 4; ++k) { w.lE[k] = gl[k]; w.lO[k] = gl[k + 4]; w.rE[k] = gr[k]; w.rO[k] = gr[k + 4]; }
        }
        if (fresh) for (int u = 0; u < kMaxUnison; ++u) c.pan0[u] = v.pan[u];
        else c.panMoving = true;                          // the jobs ramp the gains sample by sample
    }
    for (int u = 0; u < kMaxUnison; ++u) c.pan1[u] = v.pan[u];

    scheduleVoice(vi, force);                             // which frames are refreshed (layers.h)
}

// One-pole coefficient for n steps at once: 1 - (1 - k)^n.
inline float NoctoSynth::catchUp(float k, int n)
{
    if (n <= 1) return k;
    const float a = 1.0f - k;
    float p = a;
    if (n <= 8) { for (int i = 1; i < n; ++i) p *= a; }
    else p = std::pow(a, (float)n);
    return 1.0f - p;
}

// Vowel filter: the Cutoff position (about 100 Hz .. 10 kHz) moves through A - E - I - O - U.
inline void NoctoSynth::vowelFormants(Spec& s)
{
    static const float F[5][3] = {{730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410}, {300, 870, 2240}};
    static const float kHalfWidth[3] = {90.0f, 110.0f, 150.0f};
    const float pos = clampf((s.lfc - 6.6439f) / (13.2877f - 6.6439f) * 4.0f, 0.0f, 4.0f);
    const int i = pos >= 4.0f ? 3 : (int)pos;
    const float fr = pos - (float)i;
    const float bw = 1.6f - 1.3f * s.reso;
    for (int k = 0; k < 3; ++k)
    {
        s.vf[k] = F[i][k] + (F[i + 1][k] - F[i][k]) * fr;
        s.vw[k] = 1.0f / (kHalfWidth[k] * bw);
    }
}

} // namespace ncs

#endif // NOCTO_SYNTH_RENDER_H
