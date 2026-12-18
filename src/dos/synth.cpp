// SPDX-License-Identifier: GPL-3.0-or-later
// The Roland synthesizers behind the MPU-401.
//   MT-32 / CM-32L: Munt's mt32emu (LGPL-2.1-or-later), https://github.com/munt/munt
//   Sound Canvas (SC-55, SC-55mk2 and others): Nuked-SC55 by nukeykt, in J.C. Moyer's library form (GPL-2.0-or-later),
//   https://github.com/jcmoyer/Nuked-SC55
// Both recognise ROMs by their hashes, so the files may have any names, in any folder below the one given.
#include "synth.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "mt32emu.h"

#include "common/rom_loader.h"
#include "emu.h"

namespace fs = std::filesystem;

namespace {

int out_rate = 48000;
int used = SYNTH_NONE;
FILE *record;                                    // the test: bytes with the frame they came at
unsigned long long frames_made;

/* ---- MT-32 -------------------------------------------------------------------------------------------- */
struct Mt32 {
    std::vector<uint8_t> control, pcm;
    std::string name = "MT-32: no ROMs found";
    bool found = false;
    mt32emu_context ctx = nullptr;

    void find(const fs::path &dir)
    {
        // the machines in the order they are preferred; a game of 1995 wrote for any of them
        static const char *const machines[] = { "mt32_1_07", "mt32_1_06", "mt32_1_05", "mt32_1_04", "mt32_bluer", "mt32_2_07",
                                                "mt32_2_06", "mt32_2_04", "mt32_2_03", "cm32l_1_02", "cm32l_1_00", "cm32ln_1_00" };
        std::vector<std::vector<uint8_t>> files;
        std::error_code e;
        for (fs::recursive_directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) {
            if (!it->is_regular_file(e)) continue;
            const auto size = it->file_size(e);
            if (size != 32768 && size != 65536 && size != 131072 && size != 262144 && size != 524288 && size != 1048576) continue;
            std::ifstream f(it->path(), std::ios::binary);
            std::vector<uint8_t> d((size_t)size);
            if (f.read((char *)d.data(), (std::streamsize)size)) files.push_back(std::move(d));
        }
        for (const char *m : machines) {
            const std::vector<uint8_t> *c = nullptr, *p = nullptr;
            const char *what = nullptr;
            for (const auto &d : files) {
                mt32emu_rom_info i;
                if (mt32emu_identify_rom_data(&i, d.data(), d.size(), m) != MT32EMU_RC_OK) continue;
                if (i.control_rom_id && !c) { c = &d; what = i.control_rom_description; }
                if (i.pcm_rom_id && !p) p = &d;
            }
            if (c && p) {
                control = *c; pcm = *p; found = true;
                name = std::string(std::strncmp(m, "cm32", 4) ? "MT-32" : "CM-32L") + " (" + (what ? what : m) + ")";
                return;
            }
        }
    }
    bool open()
    {
        if (ctx) return true;
        if (!found) return false;
        ctx = mt32emu_create_context(mt32emu_report_handler_i{ nullptr }, nullptr);
        mt32emu_add_rom_data(ctx, control.data(), control.size(), nullptr);
        mt32emu_add_rom_data(ctx, pcm.data(), pcm.size(), nullptr);
        mt32emu_set_stereo_output_samplerate(ctx, out_rate);
        mt32emu_set_samplerate_conversion_quality(ctx, MT32EMU_SRCQ_GOOD);
        if (mt32emu_open_synth(ctx) != MT32EMU_RC_OK) { mt32emu_free_context(ctx); ctx = nullptr; found = false; name = "MT-32: the ROMs do not work"; return false; }
        return true;
    }
    void byte(uint8_t b) { if (ctx) mt32emu_parse_stream(ctx, &b, 1); }
    void render(int16_t *lr, int n) { mt32emu_render_bit16s(ctx, lr, (mt32emu_bit32u)n); }
};

/* ---- Sound Canvas ------------------------------------------------------------------------------------- */
struct Sc55 {
    common::LoadRomsetResult roms;
    std::string name = "Sound Canvas: no ROMs found";
    bool found = false, open_ = false;
    std::unique_ptr<Emulator> emu;
    // the emulator's own rate (about 32 kHz) to ours: cubic interpolation over its last four frames
    double step = 0, pos = 0;
    float hist[4][2] = {};
    std::vector<float> fresh;                    // frames the emulator made that are not used yet, interleaved
    size_t used_ = 0;

    void find(const fs::path &dir)
    {
        if (common::LoadRomset(dir, "", common::RomLoader::Hashing, common::RomOverrides{}, roms) != common::LoadRomsetError{}) return;
        found = true;
        name = "Sound Canvas (" + roms.picked_name + ")";
    }
    static void on_sample(void *self, const AudioFrame<int32_t> &f)
    {
        auto &s = *(Sc55 *)self;
        s.fresh.push_back((float)f.left / 2147483648.0f);
        s.fresh.push_back((float)f.right / 2147483648.0f);
    }
    bool open()
    {
        if (open_) return true;
        if (!found) return false;
        emu = std::make_unique<Emulator>();
        if (!emu->Init({}) || !emu->LoadRoms(roms.romset, roms.romset_info)) { emu.reset(); found = false; name = "Sound Canvas: the ROMs do not work"; return false; }
        roms.Purge();
        emu->Reset();
        emu->GetPCM().enable_oversampling = false;
        emu->SetSampleCallback(on_sample, this);
        step = (double)PCM_GetOutputFrequency(emu->GetPCM()) / out_rate;
        // it starts as the real one does: about a second before it listens
        while (fresh.size() < 2u * PCM_GetOutputFrequency(emu->GetPCM())) emu->Step();
        fresh.clear();
        open_ = true;
        return true;
    }
    void byte(uint8_t b) { if (open_) emu->PostMIDI(b); }
    bool next(float *l, float *r)
    {
        while (used_ * 2 >= fresh.size()) {
            if (used_) { fresh.clear(); used_ = 0; }
            emu->Step();
        }
        *l = fresh[used_ * 2]; *r = fresh[used_ * 2 + 1]; used_++;
        return true;
    }
    void render(int16_t *lr, int n)
    {
        for (int i = 0; i < n; i++) {
            pos += step;
            while (pos >= 1.0) {
                memmove(hist[0], hist[1], sizeof hist[0] * 3);
                next(&hist[3][0], &hist[3][1]);
                pos -= 1.0;
            }
            const float t = (float)pos;
            for (int c = 0; c < 2; c++) {                    // Catmull-Rom between hist[1] and hist[2]
                const float a = hist[0][c], b = hist[1][c], d = hist[2][c], e = hist[3][c];
                float v = b + 0.5f * t * (d - a + t * (2 * a - 5 * b + 4 * d - e + t * (3 * (b - d) + e - a)));
                v *= 32767.0f;
                lr[i * 2 + c] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
        }
    }
};

Mt32 mt32;
Sc55 sc55;

/* the test's synthesizer: a square wave while any note sounds */
struct Toy {
    int notes = 0, status = 0, got = 0, key = 0;
    unsigned phase = 0;
    void byte(uint8_t b)
    {
        if (b >= 0xF8) return;
        if (b & 0x80) { status = b; got = 0; return; }
        if ((status & 0xE0) != 0x80 || ++got < 2) { key = b; return; }  // note on, note off: two data bytes
        got = 0;
        if ((status & 0xF0) == 0x90 && b) notes++;
        else if (notes) notes--;
        (void)key;
    }
    void render(int16_t *lr, int n)
    {
        for (int i = 0; i < n; i++, phase++) lr[i * 2] = lr[i * 2 + 1] = (int16_t)(notes ? (phase / 54 & 1 ? 4000 : -4000) : 0);
    }
};
Toy toy;
constexpr int SYNTH_TOY = 99;

void engine_byte(int kind, uint8_t b) { if (kind == SYNTH_MT32) mt32.byte(b); else if (kind == SYNTH_SC55) sc55.byte(b); else toy.byte(b); }
void engine_render(int kind, int16_t *lr, int n)
{
    if (kind == SYNTH_MT32) mt32.render(lr, n); else if (kind == SYNTH_SC55) sc55.render(lr, n); else toy.render(lr, n);
}

/* ---- its own thread ------------------------------------------------------------------------------------
 * The game posts each byte with the frame it came at; the thread makes the frames up to where the game is, those
 * bytes at their frames, while the game goes on.  The mix takes them LAG frames late, so that both run at once. */
constexpr unsigned LAG = 2048, RING = 1u << 15;            // 43 ms at 48 kHz
struct Worker {
    std::thread t;
    std::mutex m;
    std::condition_variable wake, made_more;
    std::vector<std::pair<uint64_t, uint8_t>> events;       // (frame, byte), in order
    uint64_t target = 0, done = 0, taken = 0;               // frames: asked for, made, mixed
    std::vector<int16_t> ring = std::vector<int16_t>(RING * 2);
    bool stop = false;
    int kind = SYNTH_NONE;

    void run()
    {
        std::vector<std::pair<uint64_t, uint8_t>> now;
        std::unique_lock<std::mutex> l(m);
        for (;;) {
            // the ring keeps the LAG frames before the mix's place, which it has not taken yet
            wake.wait(l, [&] { return stop || (done < target && done < taken + RING - LAG); });
            if (stop) return;
            uint64_t to = std::min(target, taken + RING - LAG), at = done;
            now.swap(events);
            events.clear();
            l.unlock();
            size_t e = 0;
            while (at < to) {
                while (e < now.size() && now[e].first <= at) engine_byte(kind, now[e++].second);
                uint64_t end = e < now.size() && now[e].first < to ? now[e].first : to;
                while (at < end) {                          // into the ring, in pieces that do not wrap
                    const unsigned pos = (unsigned)(at % RING), n = (unsigned)std::min<uint64_t>(end - at, RING - pos);
                    engine_render(kind, &ring[pos * 2], (int)n);
                    at += n;
                }
            }
            l.lock();
            events.insert(events.begin(), now.begin() + (ptrdiff_t)e, now.end());   // later than what was asked for
            done = at;
            made_more.notify_all();
        }
    }
    void start(int k)
    {
        kind = k; target = done = taken = 0; stop = false; events.clear();
        std::fill(ring.begin(), ring.end(), 0);
        t = std::thread([this] { run(); });
    }
    ~Worker() { end(); }
    void end()
    {
        if (!t.joinable()) return;
        { std::lock_guard<std::mutex> g(m); stop = true; }
        wake.notify_all();
        t.join();
    }
    void byte(uint8_t b) { std::lock_guard<std::mutex> g(m); events.emplace_back(target, b); }
    void render(int16_t *lr, int n)
    {
        std::unique_lock<std::mutex> l(m);
        target += (unsigned)n;
        wake.notify_all();
        for (int i = 0; i < n; i++) {
            const uint64_t f = taken;                       // this frame of the mix is frame f - LAG of the synthesizer
            if (f < LAG) { lr[i * 2] = lr[i * 2 + 1] = 0; taken++; continue; }
            made_more.wait(l, [&] { return done > f - LAG || stop; });
            const unsigned pos = (unsigned)((f - LAG) % RING);
            lr[i * 2] = ring[pos * 2]; lr[i * 2 + 1] = ring[pos * 2 + 1];
            taken++;
        }
    }
};
Worker worker;

} // namespace

extern "C" {

void synth_find(const char *dir, int rate)
{
    out_rate = rate;
    if (!dir) return;
    const fs::path d((const char8_t *)dir);             // UTF-8
    std::error_code e;
    if (!fs::is_directory(d, e)) return;
    mt32.find(d);
    sc55.find(d);
}
bool synth_has(int kind) { return record ? kind != SYNTH_NONE : kind == SYNTH_MT32 ? mt32.found : kind == SYNTH_SC55 ? sc55.found : false; }
const char *synth_name(int kind) { return kind == SYNTH_MT32 ? mt32.name.c_str() : kind == SYNTH_SC55 ? sc55.name.c_str() : "none"; }
bool synth_use(int kind)
{
    if (record) std::fprintf(record, "%llu use %s\n", frames_made, kind == SYNTH_MT32 ? "MT-32" : kind == SYNTH_SC55 ? "Sound Canvas" : "none");
    if (kind == used) return used != SYNTH_NONE;
    worker.end();
    used = SYNTH_NONE;
    if (!(record ? kind != SYNTH_NONE : kind == SYNTH_MT32 ? mt32.open() : kind == SYNTH_SC55 ? sc55.open() : false)) return false;
    used = kind;
    worker.start(record ? SYNTH_TOY : kind);
    return true;
}
int synth_used(void) { return used; }
void synth_byte(uint8_t b)
{
    if (record) std::fprintf(record, "%llu %02x\n", frames_made, b);
    if (used) worker.byte(b);
}
void synth_render(int16_t *lr, int frames)
{
    frames_made += (unsigned)frames;
    if (used) worker.render(lr, frames);
    else memset(lr, 0, sizeof *lr * 2 * (size_t)frames);
}

void synth_record(const char *path) { record = std::fopen(path, "w"); }

} // extern "C"
