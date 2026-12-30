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

## Open requests

Each issue owns its acceptance criteria. Check an item when the public operation and its tests are both present. Preserve working callers or document the migration.

| Request | Available | Remaining work |
| --- | --- | --- |
| [#7 Vectors](https://github.com/nholthaus/coordinates/issues/7) | Typed algebra, frame conversion and optional Eigen | Verify legacy scaling, share direction construction and migrate callers without losing their local origins or dates. |
| [#8 Rates](https://github.com/nholthaus/coordinates/issues/8) | Velocity, acceleration, angular rate, transport and Coriolis | Distinguish axes from the observer, complete rotating-frame terms and test local and body motion. |
| [#9 Fields](https://github.com/nholthaus/coordinates/issues/9) | Ellipsoid constants and geoid undulation | Check normal gravity and standard atmosphere against reference tables. A higher-order gravity field requires geopotential data. |
| [#10 Inertial frame](https://github.com/nholthaus/coordinates/issues/10) | Nominal Earth spin | Supply time explicitly, specify the rotation model and validate the inertial edge and velocities independently. |
| [#11 Navigation](https://github.com/nholthaus/coordinates/issues/11) | Direct and inverse geodesics and bearings | Add rhumb lines, signed track distances, interpolation, intersections and turn geometry with stated domains. |
| [#12 Visibility](https://github.com/nholthaus/coordinates/issues/12) | Field of view, sampled intersections and checked sightlines | Resolve height references, identify visibility reasons, separate slant and surface ranges, test masks, refraction and sampling limits. |
| [#13 Rigid motion](https://github.com/nholthaus/coordinates/issues/13) | Entity state, attitude derivative and propagation | Check body versus parent rates and add the derivative with supplied accelerations. Keep integration policy separate. |
| [#14 Projections](https://github.com/nholthaus/coordinates/issues/14) | Forward and inverse projections, including all four requested families | Expose a reversible raster viewport. Check edge pixels, domains, scale and standalone use. |
| [#15 Geographic drawing](https://github.com/nholthaus/coordinates/issues/15) | Colorized hillshade, tracks, RGB and PPM | Add geographic markers, rays and a bank-aware symbol with pixel tests. |
| [#16 Height above ground](https://github.com/nholthaus/coordinates/issues/16) | Checked terrain samples and observer clearance | Preserve the vertical reference through construction and reverse lookup. Check missing terrain and geoid data. |

## Work spanning multiple issues

- **Survey reconciliation.** Compare historical and modern positions at known epochs. Check independent control revisions, shared observations and already adjusted exports. Expose missing model coverage. A default motion model needs evidence across unseen sites and multiyear intervals.
- **Elevation data.** Exercise a second offline provider through the same terrain interface. Start with local GeoTIFF including cloud-optimized files, a worldwide source and a regional source. Preserve surface type, geoid and grid registration. Check the date line, polar coverage, seams, missing cells and legitimate zero heights.
- **Correctness.** Preserve named frame endpoints and observation epochs in relative queries. Document geodesic fallback, sample spacing and borrowed tile lifetimes. Keep camera and map axis conventions covered by independent reference cases.
- **Type and build checks.** Finish the [internal quantity review](ROADMAP-strong-typed-kinds.md), remaining trait cleanup, standalone header checks and compile-time proofs for algebraic conversion paths. Distinguish runtime lookup tables from operations that can fold at compile time.
- **Release review.** Check the [datum validation record](oracle-worklist.md), install consumers with and without optional data, and verify migration examples. Resolve the package version in [CMake](../CMakeLists.txt) before tagging a release. The integration branch name does not set the package version.
