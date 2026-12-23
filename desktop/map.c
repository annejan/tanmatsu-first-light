// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
// The map from above with the shots' ways, for the director: map out.raw (1024x1024 rgb565le)
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include "../src/demo.h"
void demo_map(uint16_t* m);
void* plat_big(size_t n) { return calloc(1, n); }
void* plat_fast(size_t n) { return calloc(1, n); }
int64_t plat_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ll + t.tv_nsec / 1000; }
static void* other(void* f) { ((void (*)(int))f)(1); return NULL; }
void plat_both(void (*f)(int)) { pthread_t p; pthread_create(&p, NULL, other, (void*)f); f(0); pthread_join(p, NULL); }
int main(int n, char** a) { if (n < 2 || !demo_init()) return 1; static uint16_t m[1024 * 1024]; demo_map(m); FILE* f = fopen(a[1], "wb"); fwrite(m, 2, 1024 * 1024, f); return fclose(f); }
