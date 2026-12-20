// Generic benchmark statistics. No platform/runtime dependencies.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct {
    double mean_ms, p50_ms, p95_ms, p99_ms, max_ms;
    size_t over_16ms, over_25ms, over_50ms;
} OryonStats;

static inline int oryon_ns_cmp(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

// Sorts the input in place. Percentiles use nearest rank, ceil(p*n).
static inline OryonStats oryon_stats(uint64_t *ns, size_t n) {
    OryonStats s = {0};
    if (!n) return s;
    double sum = 0;
    for (size_t i = 0; i < n; ++i) {
        sum += ns[i];
        s.over_16ms += ns[i] > 16666667ull;
        s.over_25ms += ns[i] > 25000000ull;
        s.over_50ms += ns[i] > 50000000ull;
    }
    qsort(ns, n, sizeof *ns, oryon_ns_cmp);
    s.mean_ms = sum / (double)n / 1e6;
    s.p50_ms = ns[(50*n+99)/100-1] / 1e6;
    s.p95_ms = ns[(95*n+99)/100-1] / 1e6;
    s.p99_ms = ns[(99*n+99)/100-1] / 1e6;
    s.max_ms = ns[n-1] / 1e6;
    return s;
}
