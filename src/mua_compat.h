/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2026 Ultimate Alliance Controller Patch contributors */
/* Case-insensitive comparison that works with both the MinGW/Windows CRT and
 * a POSIX build host (used by the unit tests). */
#ifndef MUA_COMPAT_H
#define MUA_COMPAT_H

#include <string.h>

#ifdef _WIN32
#  define strcasecmp  _stricmp
#  define strncasecmp _strnicmp
#else
#  include <strings.h>
#endif

#endif /* MUA_COMPAT_H */
