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

### First device result — Probe 0.2, OnePlus 15
User-reported test: Android 17 API 37, SM8850, Adreno 840, Qualcomm driver 1c927b3c50 (Vulkan 1.4.295), 4 KiB pages, 120 Hz, RAM 11142 MiB total / 3101 MiB available before the test and 3025 MiB after. Android thermal status 0 before/after. Both fixed and dynamic VA reservation succeeded. The driver lacks uniformAndStorageBuffer8BitAccess but the optional-feature device creation succeeded, consistent with the runtime's existing fallback.
- CPU submit p50 0.025, p95 0.102, p99 1.304 ms.
- CPU submit-to-fence p50 0.289, p95 3.234, p99 3.970, max 4.689 ms.
- GPU transfer p50 0.135, p95 0.136, p99 0.151 ms.
- No samples above 16.67 ms (180 samples each). This is not a game benchmark.
- No VK_EXT_external_memory_host; VK_EXT_map_memory_placed, VK_KHR_map_memory2, external memory FD/dma-buf and device addresses are reported. Extension enumeration alone does not establish that placed heap mappings work.

### Probe 0.3
Validate the candidate placed-memory path using a separate minimal logical device. Query actual placed-map feature bits/alignment, allocate a 16 MiB runtime-style buffer in a coherent host-visible type (prefer cached), map at an aligned self-owned reservation and test 8 changing CPU-to-GPU-to-CPU copies plus GPU fills. Report actual address match and optional nonzero device address. Bounds/cleanup stop safely on unknown fence completion. No game files involved; a pass confirms this small allocation and transfer coherence only, not a multi-GB heap or shader behavior. Use the result before changing actual runtime memory policy.
