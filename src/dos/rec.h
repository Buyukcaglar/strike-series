/* SPDX-License-Identifier: GPL-3.0-or-later
 * The table of recompiled blocks (tools/x86/gen.py writes it). */
#pragma once
#include "x86.h"
typedef struct { void (*run)(void); uint16_t seg, off; uint16_t size; } RecBlock;   /* seg from the start of the image */
extern const RecBlock rec_blocks[];
extern const int rec_count;
bool rec_original(uint32_t a);              /* the 8 bytes at this address are as they were loaded */
void rec_init(uint16_t load_seg);           /* call it with the program just loaded */
