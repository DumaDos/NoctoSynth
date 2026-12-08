// browse.h - Category / Patch browsing of the built-in programs.
// Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_BROWSE_H
#define NOCTO_SYNTH_BROWSE_H

#include "synth/plugin.h"

namespace ncs {

// =========================================================================================
// BROWSE (DESIGN.md 7)
//
// Category filters the built-in programs; Patch (0..1023) picks one of the matching programs,
// spread evenly over its range, so a full turn of the knob always covers the whole list. When the
// user changes Patch (or Category, which jumps to the first match), the helper thread waits until
// the value has been still for kBrowseSettleMs, then loads that program exactly like the MPC's own
// program change: the sound parameters 0..217 are set, the host is asked to re-read names and
// values (so the screen redraws) and the voices are reset. It never runs on the audio thread.
//
// Project loads must restore the saved sound, not the browsed program: a load writes 218..223 along
// with everything else, and is recognised (CPU Test / Anim Rate written after them, or
// loadExtraState()) and only remembered, never applied.
// =========================================================================================

// A program's category is the code its name starts with ("PAD Night Tide" -> Pads). Category 0 is
// "All"; the numbers are the positions in the Category choice list (params.h).
inline int NoctoSynth::programCategory(const char* name)
{
    static const char* const kCodes[] = {"INI", "PAD", "SCP", "BAS", "LED", "KEY", "PLK", "BRS", "STR", "FX",
                                         "ARP", "SEQ", "RHY", "PRC"};
    if (!name) return 0;
    for (int c = 0; c < (int)(sizeof(kCodes) / sizeof(kCodes[0])); ++c)
    {
        const size_t len = std::strlen(kCodes[c]);
        if (std::strncmp(name, kCodes[c], len) == 0 && name[len] == ' ') return c + 1;
    }
    return 0;
}

inline bool NoctoSynth::browseMatch(int prog, int cat) const
{
    if (prog < 0 || prog >= numPrograms()) return false;
    return cat == 0 || programCategory(programName(prog)) == cat;
}

inline int NoctoSynth::browseCount(int cat) const
{
    int c = 0;
    for (int p = 0; p < numPrograms(); ++p) c += browseMatch(p, cat) ? 1 : 0;
    return c;
}

// Program at position k of the filtered list, or -1.
inline int NoctoSynth::browseProgramAt(int cat, int k) const
{
    for (int p = 0; p < numPrograms(); ++p)
        if (browseMatch(p, cat) && k-- == 0) return p;
    return -1;
}

// Program that Patch value pv selects under the current filter, or -1 when the list is empty.
inline int NoctoSynth::browseResolve(int cat, int pv) const
{
    const int n = browseCount(cat);
    if (n <= 0) return -1;
    const int k = mpc::clamp((int)(((long)mpc::clamp(pv, 0, kPatchSteps - 1) * n) / kPatchSteps), 0, n - 1);
    return browseProgramAt(cat, k);
}

inline std::string NoctoSynth::browseName(int pv) const
{
    const int prog = browseResolve(getInt(kCategory), pv);
    return prog < 0 ? std::string("(none yet)") : std::string(programName(prog));
}

// Helper thread, every tick (about 60 Hz, 50 Hz with Anim Rate Off).
inline void NoctoSynth::browseTick()
{
    uint64_t touch = browseTouchNs_.load(std::memory_order_acquire);
    if (touch == 0) return;
    const uint64_t now = ncs::nowNs();
    if (now < touch || now - touch < (uint64_t)kBrowseSettleMs * 1000000ull) return;
    if (!browseTouchNs_.compare_exchange_strong(touch, 0, std::memory_order_acq_rel)) return;   // touched again

    const int cat = getInt(kCategory), pv = getInt(kPatch);
    const bool load = setupTouchNs_.load(std::memory_order_acquire) >= touch ||
                      loadNs_.load(std::memory_order_acquire) >= touch;
    if (load)
    {   // a project / preset load: the parameters already hold the saved sound. Remember only.
        knownCat_ = cat; knownPv_ = pv;
        browseKnownProg_.store(browseResolve(cat, pv), std::memory_order_relaxed);
        return;
    }
    if (cat == knownCat_ && pv == knownPv_) return;      // same values written again

    int prog;
    int newPv = pv;
    if (cat != knownCat_)
    {   // the filter changed: jump to its first patch. Patch 0 and 1 both select it; picking the one
        // that differs from the current value makes the MPC redraw the patch name.
        prog = browseProgramAt(cat, 0);
        newPv = pv == 0 ? 1 : 0;
    }
    else
        prog = browseResolve(cat, pv);

    knownCat_ = cat; knownPv_ = newPv;               // before writing Patch: our own write is a no-op
    if (newPv != pv)
    {
        set(kPatch, (float)newPv);
        notifyHostParameterChanged(kPatch);
    }
    if (prog >= 0 && prog != browseKnownProg_.load(std::memory_order_relaxed))
    {
        browseKnownProg_.store(prog, std::memory_order_relaxed);
        applyProgram(prog);
    }
}

// Loads a built-in program the way the MPC's program change does (framework setProgram), then asks
// the host to re-read every name and value so the controls on screen follow. Helper thread only.
inline void NoctoSynth::applyProgram(int prog)
{
    if (prog < 0 || prog >= (int)programs_.size()) return;
    // First let the audio thread fade the current sound out (settings frozen) and hold silence,
    // so the switch never clicks and no block plays with half of the new settings. Skipped when
    // the audio thread is not running; it gives up after kSilentTimeoutSec on its own.
    const uint64_t last = lastProcessNs_.load(std::memory_order_acquire), now = ncs::nowNs();
    if (last != 0 && now - last < 200000000ull)
    {
        fadeDone_.store(false, std::memory_order_release);
        fadeReq_.store(true, std::memory_order_release);
        for (int i = 0; i < 100 && !fadeDone_.load(std::memory_order_acquire); ++i) ncs::sleepMs(1);
    }
    const mpc::Program& p = programs_[(size_t)prog];
    const int count = (int)p.plainValues.size() < kNumProgramParams ? (int)p.plainValues.size() : kNumProgramParams;
    for (int k = 0; k < count; ++k) set(k, p.plainValues[(size_t)k]);
    currentProgram_ = prog;
    applyMacroNames(prog);                           // before the MPC re-reads the names
    stateLoadPending_.store(true, std::memory_order_release);   // audio thread: reset() before the next block
    if (kReportLoadedParams)
        for (int k = 0; k < count; ++k) notifyHostParameterChanged(k);
    requestDisplayUpdate();                          // the MPC re-reads names and values (PRESET field too)
}

// =========================================================================================
// Macro names (DESIGN.md 5.1). The Macro 1..4 parameters are named after the current program's
// macros ("M1 Bloom"), so the MAIN page and the Q-Link sidebar both show them. The current program
// changes through the MPC's PRESET field (framework setProgram), a BROWSE load (applyProgram) or a
// project load (loadExtraState restores it), so the helper thread watches it and renames.
// The names live in std::strings reserved to 31 characters in the constructor: renaming never
// reallocates, so a host reading a name at that moment gets the old or the new text, never freed
// memory. The parameter ids never change; projects store parameters by id.
// =========================================================================================
inline NoctoSynth::MacroNames NoctoSynth::parseMacroNames(const char* list)
{
    MacroNames m;
    for (int i = 0; i < kMacros; ++i) std::snprintf(m.n[i], sizeof(m.n[i]), "Macro %d", i + 1);
    for (int i = 0; i < kMacros && list && *list; ++i)
    {
        const char* end = std::strchr(list, '/');
        const size_t len = end ? (size_t)(end - list) : std::strlen(list);
        if (len > 0) std::snprintf(m.n[i], sizeof(m.n[i]), "M%d %.*s", i + 1, (int)(len < 9 ? len : 9), list);
        list = end ? end + 1 : nullptr;
    }
    return m;
}

inline void NoctoSynth::applyMacroNames(int prog)
{
    namedProg_ = prog;
    MacroNames fallback = parseMacroNames(nullptr);
    const MacroNames& m = prog >= 0 && prog < (int)progMacros_.size() ? progMacros_[(size_t)prog] : fallback;
    for (int i = 0; i < kMacros; ++i)
        if (params_[(size_t)(kMacro1 + i)].name != m.n[i]) params_[(size_t)(kMacro1 + i)].name.assign(m.n[i]);
}

// Helper thread, every tick: the PRESET field or a project load changed the program. After the
// PRESET field (not a project load, which restores its own Category and Patch), BROWSE follows.
inline void NoctoSynth::macroNamesTick()
{
    const int prog = racyLoad(currentProgram_);
    if (prog == namedProg_) return;
    const uint64_t loaded = loadNs_.load(std::memory_order_acquire), now = ncs::nowNs();
    const bool fromLoad = loaded != 0 && now >= loaded && now - loaded < 1000000000ull;   // within 1 s of a load
    applyMacroNames(prog);
    if (!fromLoad) browseFollow(prog);
    requestDisplayUpdate();
}

// Points Category / Patch at the program the PRESET field chose, so the Patch knob and the program
// name in the screen's top bar show what is playing. Nothing is written when Patch already selects
// it (a new instance, or the same program again). Category goes to All when the program is outside
// the filter. Patch takes the middle of the program's slice of the knob. Our own writes are
// remembered first (knownCat_, knownPv_), so browseTick() sees nothing new and loads nothing.
inline void NoctoSynth::browseFollow(int prog)
{
    int cat = getInt(kCategory);
    if (browseResolve(cat, getInt(kPatch)) == prog) { browseKnownProg_.store(prog, std::memory_order_relaxed); return; }
    if (!browseMatch(prog, cat)) cat = 0;
    const int n = browseCount(cat);
    int k = 0;
    while (k < n && browseProgramAt(cat, k) != prog) ++k;
    if (n <= 0 || k >= n) return;
    const int pv = mpc::clamp((int)(((2L * k + 1) * kPatchSteps) / (2L * n)), 0, kPatchSteps - 1);
    knownCat_ = cat; knownPv_ = pv;
    browseKnownProg_.store(prog, std::memory_order_relaxed);
    if (cat != getInt(kCategory)) { set(kCategory, (float)cat); notifyHostParameterChanged(kCategory); }
    if (pv != getInt(kPatch)) { set(kPatch, (float)pv); notifyHostParameterChanged(kPatch); }
}

} // namespace ncs

#endif // NOCTO_SYNTH_BROWSE_H
