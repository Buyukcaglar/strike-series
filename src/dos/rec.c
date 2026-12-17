/* SPDX-License-Identifier: GPL-3.0-or-later
 * Runs recompiled blocks.  A block is used only while the bytes it was made from are in memory. */
#include "rec.h"
#include <stdlib.h>

typedef struct { void (*run)(void); uint64_t last, mask; uint16_t seg, size; int hook; } Block;
static Block *block;
static uint16_t at[1 << 20];                /* linear address: number of its block + 1 */
static uint8_t image[(1 << 20) + 16];
static uint16_t load;

static inline uint64_t get8(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
void rec_init(uint16_t load_seg)
{
    int i;
    uint32_t a;
    load = load_seg;
    memset(at, 0, sizeof at);
    if (!block) block = calloc((size_t)rec_count + 1, sizeof *block);
    for (a = 0; a < 1 << 20; a++) image[a] = x86_page[a >> 14] ? x86_page[a >> 14][a & 0x3fff] : 0;
    for (i = 0; i < rec_count && i < 0xfffe; i++) {
        const RecBlock *b = &rec_blocks[i];
        uint32_t n = b->size & 7u;
        a = ((uint32_t)(load + b->seg) << 4) + b->off;
        at[a] = (uint16_t)(i + 1);
        block[i + 1] = (Block){ b->run, 0, n ? ~0ull >> (64 - 8 * n) : 0, (uint16_t)(load + b->seg), b->size, 0 };
        block[i + 1].last = get8(image + a + (b->size & ~7u)) & block[i + 1].mask;
    }
}
void rec_hook(void)
{
    int i;
    for (i = 1; i <= rec_count && i < 0xffff; i++) block[i].hook = 0;
    for (i = 0; i < 6; i++) if (at[x86_hook[i] & 0xfffff]) block[at[x86_hook[i] & 0xfffff]].hook = i + 1;
}
bool x86_rec_run(uint64_t when)                      /* runs blocks until an event is due or there is none */
{
    bool any = false;
    do {
        const uint32_t a = LIN(CS, C.ip);
        const Block *b;
        const uint8_t *p, *q;
        uint32_t n, i;
        if (a >= 0xa0000 || !at[a]) return any;
        b = &block[at[a]];
        if (C.s[CS] != b->seg) return any;
        n = b->size;
        p = pc_flat(a); q = image + a;      /* conventional memory is one piece: no EMS below A0000h */
        for (i = 0; i + 8 <= n; i += 8) if (get8(p + i) != get8(q + i)) return any;
        if (((get8(p + i) & b->mask) != b->last)) return any;
        if (b->hook && x86_on_hook) x86_on_hook(b->hook - 1);
        b->run();
        any = true;
    } while (C.now < when && !x86_due() && !C.halted);
    return true;
}
bool rec_original(uint32_t a)
{
    uint32_t i;
    if (a < (uint32_t)load << 4 || a >= 0xa0000) return false;
    if (memcmp(pc_flat(a), image + a, 8)) return false;
    for (i = 0; i < 8 && !image[a + i]; i++) { }
    return i < 8;
}
