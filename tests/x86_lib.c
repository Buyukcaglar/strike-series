/* SPDX-License-Identifier: GPL-3.0-or-later
 * The 386 core as a library for tests/x86_unicorn.py. */
#include "../src/dos/x86.h"
uint8_t pc_mem[PAGES << 14];
#define mem pc_mem
static int bad;
uint32_t vga_read(uint32_t a, int w) { (void)a; (void)w; return 0; }
void vga_write(uint32_t a, int w, uint32_t v) { (void)a; (void)w; (void)v; }
uint32_t pc_in(uint16_t p, int w) { (void)p; (void)w; return 0; }
void pc_out(uint16_t p, int w, uint32_t v) { (void)p; (void)w; (void)v; }
void pc_events(void) { C.next = ~0ull; }
void pc_rom(void) { }
bool x86_rec_run(uint64_t when) { (void)when; return false; }
void x86_bad(const char *what) { (void)what; bad = 1; }
__declspec(dllexport) uint8_t *t_mem(void) { int i; for (i = 0; i < PAGES; i++) x86_page[i] = mem + (i << 14); return mem; }
/* r: 8 registers, 6 segments, ip, flags */
__declspec(dllexport) int t_run(uint32_t *r, int count)
{
    int i;
    for (i = 0; i < 8; i++) E(i) = r[i];
    for (i = 0; i < 6; i++) C.s[i] = (uint16_t)r[8 + i];
    C.ip = (uint16_t)r[14]; C.high = 0; flags_set(r[15], 2);
    bad = 0; C.now = 0;
    extern void x86_one(void);
    for (i = 0; i < count; i++) x86_one();
    for (i = 0; i < 8; i++) r[i] = E(i);
    for (i = 0; i < 6; i++) r[8 + i] = C.s[i];
    r[14] = C.ip; r[15] = flags_get();
    return bad;
}
