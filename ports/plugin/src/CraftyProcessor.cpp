// SPDX-License-Identifier: GPL-3.0-only
// Crafty Synth as an AU / VST3 plugin (CraftyProcessor.h). Copyright (C) 2026 Jamie (TwistedGenetics).
#include "CraftyProcessor.h"
#include <cstring>
#include "cr_keys.h"
#include "cr_plib.h"

static_assert(sizeof CR_KEY / sizeof CR_KEY[0] == CR_NP, "cr_keys.h is stale: tools/gen_presets.py --keys");

#ifndef CRAFTY_VERSION
#define CRAFTY_VERSION "DEV"
#endif

// ------------------------------------------------------------------------------------------- the user area ---
CraftyUserArea::CraftyUserArea() : st(std::make_unique<cr_store_t>())
{
    cr_store_init(st.get(), "Crafty Synth plugin " CRAFTY_VERSION);
    juce::MemoryBlock mb;
    if (file().existsAsFile() && file().loadFileAsData(mb) && mb.getSize() == CR_USER_BYTES)
        std::memcpy(st->user, mb.getData(), CR_USER_BYTES);
}
CraftyUserArea::~CraftyUserArea()
{
    stopTimer();
    if (st->user_dirty)
        save();
}
juce::File CraftyUserArea::file()
{
#if JUCE_MAC
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Application Support");
#else
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#endif
    return dir.getChildFile("Twisted Genetics").getChildFile("Crafty Synth").getChildFile("Crafty Synth.user");
}
void CraftyUserArea::changed()
{
    for (auto *p : procs)
        p->userAreaChanged();
    startTimer(500);                                // a burst of commands (a wavetable's chunks) is one save
}
void CraftyUserArea::timerCallback()
{
    stopTimer();
    save();
}
void CraftyUserArea::save()
{
    if (!st->user_dirty)
        return;
    auto f = file();
    f.getParentDirectory().createDirectory();
    auto tmp = f.getSiblingFile("Crafty Synth.user.new");
    if (tmp.replaceWithData(st->user, CR_USER_BYTES) && tmp.moveFileTo(f))
        st->user_dirty = 0;
}

// ------------------------------------------------------------------------------------ the wavetable files ---
CraftyTableFiles::CraftyTableFiles() : t(std::make_unique<cr_tables_t>()) { cr_tables_init(t.get()); }
juce::File CraftyTableFiles::folder() { return CraftyUserArea::file().getSiblingFile("Wavetables"); }
void CraftyTableFiles::scan(bool force)
{
    const auto now = juce::Time::getMillisecondCounter();
    if (loaded && !force && now - lastScan < 2000)
        return;
    lastScan = now;
    auto dir = folder();
    dir.createDirectory();
    auto index = dir.getSiblingFile("TableIndex.txt");
    if (!loaded) {
        juce::MemoryBlock mb;
        if (index.existsAsFile() && index.loadFileAsData(mb))
            cr_tables_load(t.get(), static_cast<const char *>(mb.getData()), (uint32_t)mb.getSize());
        loaded = true;
    }
    cr_tables_begin(t.get());
    for (const auto &e : juce::RangedDirectoryIterator(dir, true, "*.wav;*.WAV", juce::File::findFiles)) {
        auto f = e.getFile();
        if (f.getFileName().startsWithChar('.') || f.isHidden())
            continue;
        auto rel = f.getRelativePathFrom(dir).replaceCharacter('\\', '/');
        cr_tables_seen(t.get(), rel.toRawUTF8());
    }
    cr_tables_done(t.get());
    char buf[4096];
    uint32_t n;
    while ((n = cr_tables_new_lines(t.get(), buf, sizeof buf)) > 0)
        index.appendData(buf, n);
}
juce::var CraftyTableFiles::list()
{
    juce::Array<juce::var> a;
    for (uint32_t i = 0; i < t->nsorted; i++)
        a.add(juce::String::fromUTF8(cr_tables_path(t.get(), cr_tables_at(t.get(), i))));
    return a;
}

static uint32_t memRead(void *ctx, uint32_t off, void *buf, uint32_t n)
{
    auto *mb = static_cast<juce::MemoryBlock *>(ctx);
    if (off >= mb->getSize())
        return 0;
    n = (uint32_t)juce::jmin<size_t>(n, mb->getSize() - off);
    std::memcpy(buf, static_cast<const uint8_t *>(mb->getData()) + off, n);
    return n;
}

bool CraftyProcessor::setTableFile(int k, const juce::String &path)
{
    k &= 1;
    bool ok = false;
    if (path.isNotEmpty()) {
        juce::MemoryBlock mb;
        auto f = CraftyTableFiles::folder().getChildFile(path);
        cr_wav_t w;
        auto work = std::make_unique<cr_wav_work_t>();
        int16_t waves[5][CR_WT_N];
        if (f.existsAsFile() && f.loadFileAsData(mb) && cr_wav_open(&w, memRead, &mb, (uint32_t)mb.getSize()) &&
            cr_wav_bank(&w, nullptr, waves, work.get())) {
            const juce::ScopedLock sl(lock);
            std::memcpy(tableWaves[(size_t)k].data(), waves, sizeof waves);
            cr_inst_file_table(inst.get(), (uint32_t)k, (const int16_t (*)[CR_WT_N])tableWaves[(size_t)k].data());
            ok = true;
        }
    }
    if (!ok) {
        const juce::ScopedLock sl(lock);
        cr_inst_file_table(inst.get(), (uint32_t)k, nullptr);
    }
    tablePath[(size_t)k] = path;                    // kept even when missing: the project finds it once it's back
    return ok;
}
void CraftyProcessor::sendTables()
{
    if (!toEditorTables)
        return;
    auto *o = new juce::DynamicObject();
    o->setProperty("files", tableFiles->list());
    juce::Array<juce::var> sel;
    for (int k = 0; k < 2; k++)
        sel.add(tablePath[(size_t)k]);
    o->setProperty("sel", sel);
    juce::Array<juce::var> waves;                   // the files' waves, for the editor's 3D views
    {
        const juce::ScopedLock sl(lock);
        for (int k = 0; k < 2; k++) {
            juce::Array<juce::var> w;
            if (inst->tb[k] == 0xFEu)
                for (auto v : tableWaves[(size_t)k])
                    w.add((int)v);
            waves.add(w);
        }
    }
    o->setProperty("waves", waves);
    o->setProperty("folder", CraftyTableFiles::folder().getFullPathName());
    toEditorTables(juce::var(o));
}
void CraftyProcessor::tablesFromEditor(const juce::var &v)
{
    auto *o = v.getDynamicObject();
    if (!o)
        return;
    if (o->hasProperty("set")) {                    // {set: k, path: "Basses/Growl.wav"} ("" = the bank)
        const int k = (int)o->getProperty("set");
        setTableFile(k, o->getProperty("path").toString());
    } else
        tableFiles->scan(o->hasProperty("rescan"));  // {get: 1} or {rescan: 1}
    sendTables();
}

// --------------------------------------------------------------------------------------------- parameters ---
static juce::String valueText(int id, int v)
{
    cr_patch_t p;
    cr_patch_init(&p, "");
    p.p[id] = (uint8_t)juce::jlimit(0, 127, v);
    char b[48];
    cr_param_text(&p, (uint32_t)id, b, 1, nullptr, nullptr);
    return juce::String(b);
}

static juce::String paramName(int id)
{
    // the screen's label, with the page it sits on where the label alone is ambiguous (ATTACK x3, RATE x3 ...)
    juce::String n(CR_P[id].name);
    juce::String pg(cr_param_page((uint32_t)id));
    if (pg.isNotEmpty() && !n.startsWithIgnoreCase(pg))
        n = pg + " " + n;
    return n;
}

CraftyProcessor::CraftyProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      inst(std::make_unique<cr_inst_t>())
{
    cr_inst_init(inst.get());
    cr_inst_set_user(inst.get(), userArea->store().user);
    (void)cr_inst_take_patch_changed(inst.get());   // the first patch: the parameters below start from it
    userArea->add(this);
    for (int i = 0; i < CR_NP; i++) {
        const juce::String key(CR_KEY[i]);       // CR_W1POS -> "W1POS": stable across versions (append only)
        auto attrs = juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [i](int v, int) { return valueText(i, v); });
        params[(size_t)i] = new juce::AudioParameterInt(juce::ParameterID{key, 1}, paramName(i), 0, 127,
                                                        inst->p.p[i], attrs);
        addParameter(params[(size_t)i]);
        lastHost[(size_t)i] = inst->p.p[i];
    }
    startTimerHz(30);
}

CraftyProcessor::~CraftyProcessor()
{
    stopTimer();
    userArea->remove(this);
}

bool CraftyProcessor::isBusesLayoutSupported(const BusesLayout &layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void CraftyProcessor::prepareToPlay(double sampleRate, int)
{
    const juce::ScopedLock sl(lock);
    hostRate = sampleRate > 0 ? sampleRate : 44100.0;
    cr_src_init(src.get(), hostRate);              // (0.24) its table for this rate; silence in its history
    setLatencySamples((int)std::lround(cr_src_latency(hostRate)));
    engPos = engLen = CR_INST_FRAMES;
}

// --------------------------------------------------------------------------------------------- the audio ---
// 0.23: the engine used to render 128 frames ahead every time, so a note changed nothing until the next chunk: it
// landed up to 128 frames (2.9 ms) late, a different amount each time. A chunk now stops at the next MIDI event (or
// the block's end: the next block's MIDI isn't known yet), rounded down to the engine's control step (CR_CTRL, 4
// frames: its envelopes and LFOs step a whole step per call, so a chunk is always whole steps and the sound is the
// same) - a note lands within 4 frames (91 us) of its place
void CraftyProcessor::renderEngineBlock()
{
    double ppq = blockPpq >= 0.0 ? blockPpq + (double)hostSampleInBlock / hostRate * blockBpm / 60.0 : -1.0;
    int len = (int)CR_INST_FRAMES;
    if (untilEvent < len)
        len = std::max((int)CR_CTRL, untilEvent / (int)CR_CTRL * (int)CR_CTRL);
    cr_inst_transport(inst.get(), ppq, (float)blockBpm, blockPlaying ? 1 : 0);
    cr_inst_render(inst.get(), eng, (uint32_t)len);
    engLen = len;
    engPos = 0;
}

void CraftyProcessor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi)
{
    juce::ScopedNoDenormals noDenormals;
    const juce::ScopedLock sl(lock);
    const int n = buffer.getNumSamples();
    float *outL = buffer.getWritePointer(0);
    float *outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;

    // the host's moves (automation, its own controls) into the engine
    for (int i = 0; i < CR_NP; i++) {
        const int v = params[(size_t)i]->get();
        if (v != lastHost[(size_t)i].load()) {
            lastHost[(size_t)i] = v;
            if (inst->p.p[i] != v) {
                cr_inst_param(inst.get(), (uint32_t)i, (uint32_t)v);
                toUi[(size_t)i >> 5] |= 1u << (i & 31);
            }
        }
    }
    // where the host is
    blockPpq = -1.0;
    blockBpm = 0.0;
    blockPlaying = false;
    if (auto *ph = getPlayHead())
        if (auto pos = ph->getPosition()) {
            if (auto b = pos->getBpm())
                blockBpm = *b;
            if (auto q = pos->getPpqPosition())
                blockPpq = *q;
            blockPlaying = pos->getIsPlaying();
        }

    auto it = midi.cbegin();
    for (int s = 0; s < n; s++) {
        for (; it != midi.cend() && (*it).samplePosition <= s; ++it) {
            const auto m = (*it).getMessage();
            if (!m.isSysEx())
                cr_inst_midi(inst.get(), m.getRawData(), (uint32_t)m.getRawDataSize());
        }
        hostSampleInBlock = s;
        {   // (0.23) the frames this sample and the ones up to the next event (or the block's end) will pull
            const int target = it != midi.cend() ? std::min(n, (*it).samplePosition) : n;
            untilEvent = (int)(src->pos + src->step * (double)(target - s));
        }
        // (0.24) the engine's frames into the band-limited converter (cr_src.c: it was a 4-point Hermite)
        for (uint32_t k = cr_src_begin(src.get()); k > 0; k--) {
            if (engPos >= engLen)
                renderEngineBlock();
            cr_src_push(src.get(), eng[engPos * 2], eng[engPos * 2 + 1]);
            engPos++;
            untilEvent--;
        }
        float yl, yr;
        cr_src_out(src.get(), &yl, &yr);
        outL[s] = yl;
        if (outR)
            outR[s] = yr;
    }
    for (; it != midi.cend(); ++it) {
        const auto m = (*it).getMessage();
        if (!m.isSysEx())
            cr_inst_midi(inst.get(), m.getRawData(), (uint32_t)m.getRawDataSize());
    }
    for (int c = 2; c < buffer.getNumChannels(); c++)
        buffer.clear(c, 0, n);

    // what MIDI changed from inside: the host and the editor are told on the message thread
    for (uint32_t id; (id = cr_inst_take_changed(inst.get())) != 0;) {
        lastHost[id - 1] = inst->p.p[id - 1];
        toUi[(id - 1) >> 5] |= 1u << ((id - 1) & 31);
        engineNews = true;
    }
    if (cr_inst_take_patch_changed(inst.get())) {
        for (int i = 0; i < CR_NP; i++)
            lastHost[(size_t)i] = inst->p.p[i];
        patchNews = true;
    }
}

// --------------------------------------------------------------------------------- the message thread ---
void CraftyProcessor::syncParamsFromEngine()
{
    cr_patch_t p;
    {
        const juce::ScopedLock sl(lock);
        p = inst->p;
        (void)cr_inst_take_patch_changed(inst.get());
    }
    for (int i = 0; i < CR_NP; i++) {
        lastHost[(size_t)i] = p.p[i];
        if (params[(size_t)i]->get() != p.p[i])
            params[(size_t)i]->setValueNotifyingHost(params[(size_t)i]->convertTo0to1((float)p.p[i]));
    }
}

void CraftyProcessor::sendEvent(uint32_t kind)
{
    if (!toEditor)
        return;
    uint8_t ev[10];
    {
        const juce::ScopedLock sl(lock);
        cr_proto_event(inst.get(), kind, ev);
    }
    toEditor(std::vector<uint8_t>(ev, ev + 10));
}

void CraftyProcessor::timerCallback()
{
    if (patchNews.exchange(false)) {
        {
            const juce::ScopedLock sl(lock);
            if (!keepLib)
                libCur = -1;                        // a program change by MIDI, or a patch from the editor
            keepLib = false;
        }
        syncParamsFromEngine();
        tellProgram();
        sendEvent(1);
        updateHostDisplay(ChangeDetails().withProgramChanged(true));
        for (auto &w : toUi)
            w = 0;                                  // the editor reads the whole patch
        engineNews = false;
        return;
    }
    if (engineNews.exchange(false))
        syncParamsFromEngine();
    if (!toEditor)
        return;
    for (int w = 0; w < 4; w++) {
        uint32_t bits = toUi[(size_t)w].exchange(0);
        for (int b = 0; bits && b < 32; b++)
            if (bits & (1u << b)) {
                const int id = w * 32 + b;
                uint8_t v;
                {
                    const juce::ScopedLock sl(lock);
                    v = inst->p.p[id];
                }
                toEditor({0xB0, CR_P[id].cc, v});
                bits &= ~(1u << b);
            }
    }
}

void CraftyProcessor::fromEditor(const std::vector<uint8_t> &f)
{
    if (f.empty())
        return;
    if (f[0] == 0xF0) {
        if (f.size() < 6 || f[1] != 0x7D || f[2] != 0x46 || f[3] != 0x4C || f.back() != 0xF7)
            return;
        const uint32_t cmd = f[4];
        std::vector<uint8_t> reply{0xF0, 0x7D, 0x46, 0x4C, (uint8_t)cmd};
        int ok;
        bool userDirty;
        {
            const juce::ScopedLock sl(lock);
            auto &st = userArea->store();
            const uint8_t before = st.user_dirty;
            st.user_dirty = 0;
            ok = cr_proto_cmd(&st, inst.get(), cmd, f.data() + 5, (uint32_t)(f.size() - 6),
                              [](void *ctx, uint32_t b) { static_cast<std::vector<uint8_t> *>(ctx)->push_back((uint8_t)(b & 0x7F)); },
                              &reply);
            userDirty = st.user_dirty != 0;
            st.user_dirty = (uint8_t)(before | st.user_dirty);
        }
        if (!ok)
            return;
        reply.push_back(0xF7);
        if (toEditor)
            toEditor(reply);
        if (userDirty)
            userArea->changed();
        if (cmd == CR_ED_PPUT || cmd == CR_ED_SELECT) {
            syncParamsFromEngine();
            if (cmd == CR_ED_SELECT)
                updateHostDisplay(ChangeDetails().withProgramChanged(true));
        }
        return;
    }
    {
        const juce::ScopedLock sl(lock);
        cr_inst_midi(inst.get(), f.data(), (uint32_t)f.size());
    }
    if ((f[0] & 0xF0) == 0xB0)
        syncParamsFromEngine();
}

void CraftyProcessor::userAreaChanged()
{
    const juce::ScopedLock sl(lock);
    cr_inst_user_changed(inst.get());
}

// ------------------------------------------------------------------------------------------- programs ---
int CraftyProcessor::getNumPrograms() { return (int)(CR_NPRESET + CR_PLIB_N); }
int CraftyProcessor::getCurrentProgram()
{
    const juce::ScopedLock sl(lock);
    return libCur >= 0 ? (int)CR_NPRESET + libCur : inst->cur;
}
void CraftyProcessor::setCurrentProgram(int index)
{
    if (index < 0 || index >= getNumPrograms())
        return;
    {
        const juce::ScopedLock sl(lock);
        cr_inst_all_off(inst.get());
        if (index >= (int)CR_NPRESET) {             /* 0.28: a library preset */
            cr_patch_t p;
            std::memcpy(&p, CR_PLIB[index - (int)CR_NPRESET], CR_PATCH_BYTES);
            if (cr_patch_check(&p) != 0)
                return;
            cr_inst_use(inst.get(), &p);
            inst->dirty = 0;
            libCur = index - (int)CR_NPRESET;
        } else {
            cr_inst_load(inst.get(), (uint32_t)index);
            libCur = -1;
        }
        (void)cr_inst_take_patch_changed(inst.get());   // (not a change from inside: libCur stands)
    }
    syncParamsFromEngine();
    tellProgram();
    sendEvent(1);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}
void CraftyProcessor::tellProgram()
{
    if (toEditorProgram)
        toEditorProgram(getCurrentProgram());
}
const juce::String CraftyProcessor::getProgramName(int index)
{
    if (index >= (int)CR_NPRESET && index < getNumPrograms()) {   /* "L0001 VOID REESE" */
        const int k = index - (int)CR_NPRESET;
        return juce::String("L") + juce::String(k + 1).paddedLeft('0', 4) + " " + CR_PLIB_NAME[k];
    }
    if (index < 0 || index >= CR_NPRESET)
        return {};
    char label[8];
    cr_preset_label((uint32_t)index, label);
    cr_patch_t p;
    const int real = cr_preset_get(userArea->store().user, (uint32_t)index, &p);
    return juce::String(label) + " " + (real ? juce::String(p.name) : juce::String("(empty)"));
}

// --------------------------------------------------------------------------------------------- state ---
// "CRS1", the preset it came from (2 bytes), dirty, 0, then the patch (128 bytes), the globals (16) and the window:
// "UI", its width and height (2 bytes each, little-endian) and the layout's aspect x 1000 (2 bytes)
void CraftyProcessor::getStateInformation(juce::MemoryBlock &dest)
{
    const juce::ScopedLock sl(lock);
    const int cur = libCur >= 0 ? (int)CR_NPRESET + libCur : inst->cur;   /* 0.28: 192.. a library preset */
    uint8_t h[8] = {'C', 'R', 'S', '1', (uint8_t)(cur & 0xFF), (uint8_t)(cur >> 8), inst->dirty, 0};
    dest.append(h, sizeof h);
    dest.append(&inst->p, CR_PATCH_BYTES);
    dest.append(&inst->g, sizeof inst->g);
    const uint8_t ui[6] = {'U', 'I', (uint8_t)(editorW & 0xFF), (uint8_t)(editorW >> 8), (uint8_t)(editorH & 0xFF),
                           (uint8_t)(editorH >> 8)};
    dest.append(ui, sizeof ui);
    const int asp = juce::roundToInt(layoutAspect * 1000.0);
    const uint8_t a2[2] = {(uint8_t)(asp & 0xFF), (uint8_t)(asp >> 8)};
    dest.append(a2, sizeof a2);
    // 0.13: the wavetable files ("TF", then each wave's path: 2 bytes of length, UTF-8)
    dest.append("TF", 2);
    for (int k = 0; k < 2; k++) {
        const auto *u = tablePath[(size_t)k].toRawUTF8();
        const auto n = (uint16_t)juce::jmin<size_t>(std::strlen(u), 1024);
        const uint8_t l[2] = {(uint8_t)(n & 0xFF), (uint8_t)(n >> 8)};
        dest.append(l, 2);
        dest.append(u, n);
    }
}
void CraftyProcessor::setStateInformation(const void *data, int size)
{
    const auto *d = static_cast<const uint8_t *>(data);
    if (size < 8 + (int)CR_PATCH_BYTES || std::memcmp(d, "CRS1", 4) != 0)
        return;
    cr_patch_t p;
    std::memcpy(&p, d + 8, CR_PATCH_BYTES);
    if (cr_patch_check(&p) != 0)
        return;
    {
        const juce::ScopedLock sl(lock);
        cr_inst_all_off(inst.get());
        cr_inst_use(inst.get(), &p);
        const int cur = d[4] | d[5] << 8;
        libCur = cur >= (int)CR_NPRESET && cur < (int)(CR_NPRESET + CR_PLIB_N) ? cur - (int)CR_NPRESET : -1;
        inst->cur = (uint16_t)(libCur >= 0 ? 0 : cur % CR_NPRESET);
        keepLib = libCur >= 0;                      // the patch news this makes is the project's, not a change
        inst->dirty = d[6];
        const int gat = 8 + (int)CR_PATCH_BYTES, uat = gat + (int)sizeof(cr_globals_t);
        if (size >= uat) {
            cr_globals_t g;
            std::memcpy(&g, d + gat, sizeof g);
            if (cr_globals_check(&g) == 0)
                inst->g = g;
        }
        if (size >= uat + 8 && d[uat] == 'U' && d[uat + 1] == 'I') {   /* the window (0.8 on) */
            editorW = juce::jlimit(600, 4000, d[uat + 2] | d[uat + 3] << 8);
            editorH = juce::jlimit(240, 3000, d[uat + 4] | d[uat + 5] << 8);
            const int asp = d[uat + 6] | d[uat + 7] << 8;
            if (asp >= 500 && asp <= 4000)          /* (0.8's own state had a text here: ignored) */
                layoutAspect = asp / 1000.0;
        }
    }
    juce::String files[2];
    int at = 8 + (int)CR_PATCH_BYTES + (int)sizeof(cr_globals_t) + 8;
    if (size >= at + 2 && d[at] == 'T' && d[at + 1] == 'F') {   /* 0.13: the wavetable files */
        at += 2;
        for (int k = 0; k < 2 && at + 2 <= size; k++) {
            const int n = d[at] | d[at + 1] << 8;
            at += 2;
            if (at + n > size)
                break;
            files[k] = juce::String::fromUTF8((const char *)d + at, n);
            at += n;
        }
    }
    for (int k = 0; k < 2; k++)
        if (files[k] != tablePath[(size_t)k])
            setTableFile(k, files[k]);
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        syncParamsFromEngine();
    else
        patchNews = true;                           // the timer tells the host and the editor
}

#if !CRAFTY_NO_EDITOR
#include "CraftyEditor.h"
juce::AudioProcessorEditor *CraftyProcessor::createEditor() { return new CraftyEditor(*this); }
bool CraftyProcessor::hasEditor() const { return true; }
#else
juce::AudioProcessorEditor *CraftyProcessor::createEditor() { return new juce::GenericAudioProcessorEditor(*this); }
bool CraftyProcessor::hasEditor() const { return true; }
#endif

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new CraftyProcessor(); }
