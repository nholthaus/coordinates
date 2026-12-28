# Terrain CPU benchmark

Build this directory against a Release installation of coordinates with DTED enabled. Supply the same tile and use the same compiler, library configuration and machine for both revisions.

```sh
cmake -S benchmarks -B bench-build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<install-prefix>
cmake --build bench-build --config Release
bench-build/terrain test/resources/w115_n37.dt2
```

Multi-configuration generators put the executable under Release. Use separate build directories for different installations. Reuse this driver with the previous revision to isolate library changes. Run one executable at a time. The first measurement is process CPU time over an idle second after a warm-up. It can exceed one second on a multicore machine. The remaining rows give sample count, median and nearest-rank p95 in microseconds, and a byte checksum. With fewer than 20 samples the reported p95 is the maximum. Compare repeated runs and treat small differences as noise.

Each operation gets one untimed warm-up. Timing covers computation and output construction. Hashing and destruction are outside the timed interval. The Mercator case samples a prebuilt 301 by 301 hillshade at two screen sizes. It excludes file I/O and vector drawing. The image and hillshade cases include sampling the loaded tile. An unstable checksum fails the run. Compare checksums across revisions before interpreting speedups.

## Execution

Terrain operations are synchronous. The former global ThreadPool and its async submission API have been removed. Applications needing independent asynchronous jobs should schedule whole operations through their own runtime. Nested row traversals run inline. Entries in a batch must be independent. The implementation finishes the batch before propagating the lowest-index exception observed. A failing operation may leave some indices unvisited.

With the Microsoft standard library the implementation uses std::execution::par. Other builds use scoped std::jthread workers. Define COORDINATES_USE_JTHREADS consistently across the build to exercise that fallback on Windows. Scoped workers are per operation, so budget for simultaneous calls. Callers must keep tile inputs stable and safe for concurrent reads. Ensure lazy initialization finishes before sharing a tile between independent callers. The line-of-sight thread count limits the visibility phase.

The raster benchmark benefits from two independent changes. Work is split into contiguous row groups. For Mercator, Web Mercator and equirectangular maps the inverse separates by axis, so a table of column sources and one latitude calculation per row replace an inverse calculation per pixel. Other projections use the full inverse inside the row traversal.
