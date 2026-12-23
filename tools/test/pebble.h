// Minimal stand-in for <pebble.h> so the pure-logic modules (settings, stats,
// insights) can be compiled and exercised on the host. Only the SDK surface
// those three files actually touch is stubbed — no graphics, no windows.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define APP_LOG(...) do { } while (0)
#define APP_LOG_LEVEL_WARNING 1
#define APP_LOG_LEVEL_ERROR 2

// --- persist storage: a tiny in-memory key/value store -----------------------
#define TEST_PERSIST_KEYS 64
#define TEST_PERSIST_BYTES 256

typedef struct {
  bool used;
  int32_t as_int;
  uint8_t data[TEST_PERSIST_BYTES];
  int data_len;
} TestPersistSlot;

extern TestPersistSlot g_persist[TEST_PERSIST_KEYS];

void test_persist_clear(void);

bool persist_exists(uint32_t key);
int32_t persist_read_int(uint32_t key);
bool persist_read_bool(uint32_t key);
int persist_read_data(uint32_t key, void *buffer, size_t size);
void persist_write_int(uint32_t key, int32_t value);
void persist_write_bool(uint32_t key, bool value);
int persist_write_data(uint32_t key, const void *data, size_t size);

// --- touch (settings.h declares the window's handler) -------------------------
typedef struct TouchEvent TouchEvent;

// --- i18n --------------------------------------------------------------------
const char *i18n_get_system_locale(void);

// --- trig (only used by art.c, kept so config.h consumers still compile) -----
#define TRIG_MAX_ANGLE 0x10000
#define TRIG_MAX_RATIO 0xffff
int32_t sin_lookup(int32_t angle);
int32_t cos_lookup(int32_t angle);

#ifndef ARRAY_LENGTH
#define ARRAY_LENGTH(a) (sizeof(a) / sizeof((a)[0]))
#endif
