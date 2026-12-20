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

## Oryon Probe 0.2 (independent of game data)
The separate `oryon-probe-apk` artifact records the device/SoC, Android thermal status and available RAM before/after, Vulkan device/driver/extensions and the existing memory compatibility probes. It runs a synthetic 4 MiB GPU-buffer fill with 16 warmups and 180 serial fence-completed samples. Reports include CPU submit time, submit-to-fence time, optional GPU timestamps, nearest-rank p50/p95/p99, max and slow-sample counts. A minimal device fallback allows the synthetic test to run even when runtime device creation fails. Copy or share the report from the app. No game inputs or network permissions are needed.

Run first on the system driver at normal temperature; compare verified, compatible custom drivers only if necessary. This measures a narrow transfer/synchronization workload, not game FPS, shader compilation, surface/presentation, or sustained thermal behavior. A successful result does not establish game compatibility. A timed-out fence terminates the native probe rather than destroying pending resources; close the app before repeating. The actual runtime traces remain the next step once it can start from the user's prepared dump.
