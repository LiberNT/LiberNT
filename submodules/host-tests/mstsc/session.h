/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scripted server for the Remote Desktop client protocol tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostcrt.h>
#include "base/applications/mstsc/precomp.h"
#include "base/applications/mstsc/bsops.h"
#include "base/applications/mstsc/orders.h"

#define CHECK(condition) check(!!(condition), __FILE__, __LINE__, #condition)

void check(int passed, const char *file, int line, const char *text);
void run_case(const char *name, void (*test)(void));
int finish(const char *name);

void put8(unsigned int value);
void put16(unsigned int value);
void put32(unsigned int value);
void put_fill(unsigned int value, unsigned int count);
void put_name(const char *text);
void send_packet(int version);

void begin_pdu(unsigned int type);
void end_pdu(void);
void begin_update(unsigned int type);
void end_update(void);
void begin_orders(unsigned int count);
void begin_secondary(unsigned int type, unsigned int flags);
void end_secondary(void);

typedef struct { int left, top, right, bottom; } CLIP;

void put_order(unsigned int type, unsigned int present, unsigned int size, const CLIP *clip);
void put_rect(int x, int y, int cx, int cy, unsigned int colour, const CLIP *clip);
void put_screenblt(int x, int y, int cx, int cy, int srcx, int srcy, const CLIP *clip);
void put_memblt(unsigned int index, int x, int y, int cx, int cy, int srcx, int srcy, const CLIP *clip);
void put_cached_bitmap(unsigned int index, unsigned int width, unsigned int height, unsigned int bytes, unsigned int first);
void put_bitmap(int x, int y, unsigned int width, unsigned int height, unsigned int depth, unsigned int flags,
                unsigned int size);

void send_licence(void);
void send_demand_active(unsigned int width, unsigned int height, unsigned int depth);
void start_session(unsigned int width, unsigned int height, unsigned int depth);
void run_session(void);

extern RD_BOOL session_encryption;
extern int session_result;
extern int session_windows;
extern int session_ended;
extern int session_unread;
extern int session_cursors;
extern unsigned int session_painted;
