# Coordinates integration roadmap

[Pull request #6](https://github.com/nholthaus/coordinates/pull/6) brings C++23 and units 3.6.1 to `main` through `integration/2.0.0`.
This page tracks the code on that branch. For the original phases and design rationale see the
[archived plan](https://github.com/nholthaus/coordinates/blob/e58011754e8e1cdf01a1ae5d4a8eccaa102d1ab3/docs/ROADMAP-modernization.md).
The [changelog](../CHANGELOG.md) records changes for consumers.

## What works together

- Five [position aliases](ROADMAP-coordinate-collapse.md) share a `Coordinate` implementation. Free vectors rotate without translation. [Geodetic quantities](ROADMAP-strong-typed-kinds.md) distinguish heights, bearings and surface distances at the public interface.
- [Rotation](../lib/rotation.h), [fixed mounts](../src/bodyFrame.h), [poses](../src/pose.h) and [entities](../src/entity.h) cover fixed and moving assemblies. The rotation and body tests include constant-evaluation checks.
- [Station motion](../src/stationMotion.h), [prediction](../src/motionPrediction.h) and [survey reconciliation](../src/reconciliation.h) use explicit dates and supplied data. [Quadratic grids](../src/shiftGrid.h) reject extrapolation.
- [Terrain](../src/terrain.h) supports selected sources. The checked path distinguishes missing coverage from measured zero. [Visibility](../src/lineOfSight.h) samples through the range limit. [Maps](maps.md) combine projected data, terrain and overlays.
- [CI](../.github/workflows/ci.yaml) exercises MSVC, Clang, GCC, sanitizers, Eigen, disabled data features and an installed consumer. [Baseline results](https://github.com/nholthaus/coordinates/actions/runs/52636189248) cover the [reviewed revision](https://github.com/nholthaus/coordinates/tree/e58011754e8e1cdf01a1ae5d4a8eccaa102d1ab3).

## Requests

Each issue owns its acceptance criteria. Check an item when the public operation and its tests are both present. Preserve working callers or document the migration.

| Request | Available | Remaining work |
| --- | --- | --- |
| [#7 Vectors](https://github.com/nholthaus/coordinates/issues/7) | Typed algebra, optional Eigen and [migration from all three legacy vector types](vectors.md) | Complete through migration. Existing names and point arithmetic remain available. |
| [#8 Rates](https://github.com/nholthaus/coordinates/issues/8) | [Relative velocity, Earth and transport rates, Coriolis and centrifugal terms](../README.md#motion-and-routes), typed pose rotation and lever arms | Complete for Earth-fixed and inertial observers and local velocity components. Arbitrary trajectories stay separate. |
| [#9 Fields](https://github.com/nholthaus/coordinates/issues/9) | [WGS84 normal gravity, dated NED gravity and lower standard atmosphere](fields.md) | Higher-order EGM96 gravity needs field coefficients and independent controls. The geoid grid alone gives heights. |
| [#10 Inertial frame](https://github.com/nholthaus/coordinates/issues/10) | [Spin-only ECI and Earth rotation](../README.md#earth-rotation), with explicit UT1 and reference tests | Complete for the mean-rotation model. Full Earth orientation and trajectories are separate. |
| [#11 Navigation](https://github.com/nholthaus/coordinates/issues/11) | [Rhumb lines, signed distances, interpolation, intersections and coordinated turns](navigation.md) | Complete for local intersections and fix-centred planar fly-by arcs. Guidance policy stays with the caller. |
| [#12 Visibility](https://github.com/nholthaus/coordinates/issues/12) | [Visibility reasons, first sampled obstruction, slant range and angular mask](../README.md#visibility) | Check refraction against geometric paths. The optional footprint and guaranteed detection between samples are separate. |
| [#13 Rigid motion](https://github.com/nholthaus/coordinates/issues/13) | [Entity state, derivatives and propagation](../README.md#motion-and-routes) and unit-preserving pose rotation | Complete using the existing Entity. The caller supplies accelerations and chooses the integration scheme. |
| [#14 Projections](https://github.com/nholthaus/coordinates/issues/14) | [Standalone projections and reversible viewports](maps.md) with bounds and pixel tests | Complete for the four requested families. |
| [#15 Geographic drawing](https://github.com/nholthaus/coordinates/issues/15) | [MapCanvas](maps.md#draw-a-flight-over-a-terrain-tile) with tracks, rays, markers and signed bank | Complete for north-up terrain overlays. |
| [#16 Height above ground](https://github.com/nholthaus/coordinates/issues/16) | Typed construction and reverse lookup, checked conversion and missing-data tests | Complete for the default DTED source and supplied ground providers. |

## Work spanning multiple issues

- **Survey reconciliation.** Compare historical and modern positions at known epochs. Check independent control revisions, shared observations and already adjusted exports. Expose missing model coverage. A default motion model needs evidence across unseen sites and multiyear intervals.
- **Elevation data.** Exercise a second offline provider through the same terrain interface. Start with local GeoTIFF including cloud-optimized files, a worldwide source and a regional source. Preserve surface type, geoid and grid registration. Check the date line, polar coverage, seams, missing cells and legitimate zero heights.
- **Correctness.** Preserve named frame endpoints and observation epochs in relative queries. Document geodesic fallback, sample spacing and borrowed tile lifetimes. Keep camera and map axis conventions covered by independent reference cases.
- **Type and build checks.** Finish the [internal quantity review](ROADMAP-strong-typed-kinds.md), remaining trait cleanup, standalone header checks and compile-time proofs for algebraic conversion paths. Distinguish runtime lookup tables from operations that can fold at compile time.
- **Release review.** Check the [datum validation record](oracle-worklist.md), install consumers with and without optional data, and verify migration examples. Resolve the package version in [CMake](../CMakeLists.txt) before tagging a release. The integration branch name does not set the package version.
