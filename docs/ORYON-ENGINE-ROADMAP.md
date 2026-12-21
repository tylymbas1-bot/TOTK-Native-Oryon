# Oryon engine reconstruction

Target: OnePlus 15, Snapdragon 8 Elite Gen 5, Adreno 840, 12 GB RAM. Sustained native 60 FPS without frame generation; preserve game logic, physics and rendering correctness.

Use TOTKDroid as a reference implementation. Establish a reproducible baseline before replacing subsystems. Use legally obtained user game data; do not distribute proprietary game assets or code.

## Stages
1. Build and validate baseline APK and supported game build ID.
2. Measure CPU/GPU frame times, shader compilation, synchronization, memory, I/O and thermal behavior. Follow ORYON-PERFORMANCE.md.
3. Replace measured bottlenecks incrementally: Vulkan pipeline/cache and synchronization, resource streaming and allocation, CPU job scheduling and SIMD where justified, frame pacing and thermal-aware quality control.
4. Preserve original game behavior with regression checks; compare each replacement against baseline on identical routes and settings. Keep fallback paths until validated.
5. Evaluate deeper subsystem reconstruction only where profiling demonstrates a benefit. Avoid speculative device-specific compiler flags or unsafe affinity changes.

No performance claim until on-device measurements. Native 60 FPS is a target, not a guarantee.
