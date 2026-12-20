# Oryon performance target

Target device: OnePlus 15, Snapdragon 8 Elite Gen 5, Adreno 840, 12 GB RAM. Game baseline: 1.4.3. Native 60 FPS, no generated frames, normal game speed. These are goals, not measured results.

## Acceptance targets
- 60 FPS cap, 16.67 ms frame budget.
- 1% low >= 58 FPS; 0.1% low >= 55 FPS (inverse mean of slowest frame-time samples in each percentile).
- Report frame-time p50/p95/p99/p99.9, frames exceeding 25/33.3/50 ms, and longest hitch. Include cold shader cache runs separately; do not hide traversal hitches.
- Test 60 minutes without external cooling first, including populated settlements, traversal, combat, sky and depths. Record ambient temperature, thermal status, driver version, resolution, clocks where available, memory pressure and game speed.
- No crashes, visual corruption or save corruption. Dynamic resolution may be evaluated but report actual render resolution and quality tradeoffs.

## Order of work
1. Build unchanged runtime baseline with LSFG disabled.
2. Compare Qualcomm and compatible Turnip drivers with identical saves, settings, routes and cache states.
3. Profile CPU, GPU, shader/pipeline compilation, synchronization, memory and thermal limits before modifying code.
4. Address measured bottlenecks individually, preserving correctness and comparing before/after traces.
5. Re-test cold and warm caches, sustained thermal performance and low-memory behavior.

Keep game assets and proprietary binaries out of the repository. Preserve upstream licenses and notices.
