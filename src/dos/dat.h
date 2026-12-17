/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include <stdint.h>
uint8_t *dat_unpack(const uint8_t *dat, size_t size, const char *name, size_t *out_size);   /* malloc'ed, or NULL */
