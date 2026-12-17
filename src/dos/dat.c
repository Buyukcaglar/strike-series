/* SPDX-License-Identifier: GPL-3.0-or-later
 * Unpacks an entry of DESERT.DAT or JUNGLE.DAT (as tools/x86/strike_dat.py, which describes the format). */
#include "pc.h"
#include "dat.h"
#include <stdlib.h>

typedef struct { const uint8_t *d; size_t at, end; uint8_t pair[256][2], more[256][2], has[256], esc; int n; uint8_t todo[512], exp[512]; int depth; bool table; } In;
static int get(In *s)                       /* the next byte after the pairs are replaced; -1 at the end */
{
#define NEXT (s->at < s->end ? s->d[s->at++] : (s->at = s->end + 1, 0))
    uint8_t b, more;
    if (s->at > s->end) return -1;
    if (s->table && !s->depth) {
        int i;
        s->table = false;
        memset(s->has, 0, sizeof s->has);
        s->n = NEXT; s->esc = NEXT;
        for (i = 0; i < s->n; i++) {
            uint8_t k = NEXT, x = NEXT, y = NEXT;
            s->pair[k][0] = x; s->pair[k][1] = y; s->more[k][0] = s->has[x]; s->more[k][1] = s->has[y]; s->has[k] = 1;
        }
    }
    if (s->depth) { b = s->todo[--s->depth]; more = s->exp[s->depth]; }
    else {
        b = NEXT;
        if (s->n && b == s->esc) return NEXT;
        more = s->has[b];
    }
    while (more) {
        if (s->depth > 500) return -1;
        s->todo[s->depth] = s->pair[b][1]; s->exp[s->depth++] = s->more[b][1];
        more = s->more[b][0]; b = s->pair[b][0];
    }
    return b;
}
uint8_t *dat_unpack(const uint8_t *d, size_t size, const char *name, size_t *out_size)
{
    In s;
    uint8_t *out = NULL;
    size_t n = 0, room = 0;
    int i, k, b;
    char want[9];
    memset(want, ' ', 8); memcpy(want, name, strlen(name) < 8 ? strlen(name) : 8);
    if (size < 32) return NULL;
    k = d[0] | d[1] << 8;
    for (i = 0; i < k && 32 + (size_t)i * 16 <= size; i++) if (!memcmp(d + 16 + i * 16, want, 8)) break;
    if (i == k || 32 + (size_t)i * 16 > size) return NULL;
    d += 16; d += i * 16; size -= 16 + (size_t)i * 16;
    memset(&s, 0, sizeof s);
    s.at = d[8] | (size_t)d[9] << 8 | (size_t)d[10] << 16 | (size_t)d[11] << 24;
    s.d = d - 16 - i * 16; s.end = size + 16 + (size_t)i * 16; s.table = true;
    for (;;) {
        int c;
        b = get(&s);
        if (b <= 0) break;
        if (b == 0x80) { s.table = true; continue; }
        c = b & 0x3f;
        if (b & 0x40) c = c << 8 | (get(&s) & 0xff);
        if (n + (size_t)c > room) {
            uint8_t *p = realloc(out, room = (n + (size_t)c) * 2 + 65536);
            if (!p || room > 1u << 26) { free(p ? p : out); return NULL; }
            out = p;
        }
        if (b & 0x80) { memset(out + n, get(&s), (size_t)c); n += (size_t)c; }
        else while (c--) out[n++] = (uint8_t)get(&s);
    }
    if (b < 0) { free(out); return NULL; }
    *out_size = n;
    return out;
}
