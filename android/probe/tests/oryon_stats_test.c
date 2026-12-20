#include "oryon_stats.h"
#include <assert.h>
#include <math.h>
int main(void) {
    OryonStats s=oryon_stats(NULL,0);
    assert(s.mean_ms==0 && s.max_ms==0);
    uint64_t one[]={16666667};
    s=oryon_stats(one,1);
    assert(s.p50_ms==s.max_ms && s.over_16ms==0);
    uint64_t samples[100];
    for (size_t i=0;i<100;i++) samples[i]=(100-i)*1000000ull;
    s=oryon_stats(samples,100);
    assert(fabs(s.mean_ms-50.5)<1e-9);
    assert(s.p50_ms==50 && s.p95_ms==95 && s.p99_ms==99 && s.max_ms==100);
    assert(s.over_16ms==84 && s.over_25ms==75 && s.over_50ms==50);
    uint64_t edge[]={16666668,25000000,25000001,50000000,50000001};
    s=oryon_stats(edge,5);
    assert(s.over_16ms==5 && s.over_25ms==3 && s.over_50ms==1);
    return 0;
}
