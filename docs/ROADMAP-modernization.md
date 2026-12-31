# Coordinates roadmap

[Coordinates 2.2.0](https://github.com/nholthaus/coordinates/tree/2.2.0) uses C++23 and units 3.6.1.
For the original phases and design rationale see the
[archived plan](https://github.com/nholthaus/coordinates/blob/e58011754e8e1cdf01a1ae5d4a8eccaa102d1ab3/docs/ROADMAP-modernization.md).
The [changelog](../CHANGELOG.md) records changes for consumers.

## What works together

- Five [position aliases](ROADMAP-coordinate-collapse.md) share a `Coordinate` implementation. Free vectors rotate without translation. [Geodetic quantities](ROADMAP-strong-typed-kinds.md) distinguish heights, bearings and surface distances at the public interface.
- [Rotation](../lib/rotation.h), [fixed mounts](../src/bodyFrame.h), [poses](../src/pose.h) and [entities](../src/entity.h) cover fixed and moving assemblies. The rotation and body tests include constant-evaluation checks.
- [Station motion](../src/stationMotion.h), [prediction](../src/motionPrediction.h) and [survey reconciliation](../src/reconciliation.h) use explicit dates and supplied data. [Quadratic grids](../src/shiftGrid.h) reject extrapolation.
- [Terrain](../src/terrain.h) supports selected sources. The checked path distinguishes missing coverage from measured zero. [Visibility](../src/lineOfSight.h) samples through the range limit. [Maps](maps.md) combine projected data, terrain and overlays. The [globe](globe.md) draws geographic layers and timed tracks on an ellipsoid.
- [CI](../.github/workflows/ci.yaml) exercises MSVC, Clang, GCC, sanitizers, Eigen, disabled data features and an installed consumer. [Current runs](https://github.com/nholthaus/coordinates/actions/workflows/ci.yaml) show results by revision.

## Requests

Each issue owns its acceptance criteria. Check an item when the public operation and its tests are both present. Preserve working callers or document the migration.

| Request | Available | Remaining work |
| --- | --- | --- |
| [#7 Vectors](https://github.com/nholthaus/coordinates/issues/7) | Typed algebra, optional Eigen and [migration from all three legacy vector types](vectors.md) | Complete through migration. Existing names and point arithmetic remain available. |
| [#8 Rates](https://github.com/nholthaus/coordinates/issues/8) | [Relative velocity, Earth and transport rates, Coriolis and centrifugal terms](../README.md#motion-and-routes), typed pose rotation and lever arms | Complete for Earth-fixed and inertial observers and local velocity components. Arbitrary trajectories stay separate. |
| [#9 Fields](https://github.com/nholthaus/coordinates/issues/9) | [WGS84 normal gravity, EGM96 vectors and the lower standard atmosphere](fields.md) | The 86 km boundary is geometric (about 84.852 km geopotential). Higher-order gravity uses a separate local coefficient file. |
| [#10 Inertial frame](https://github.com/nholthaus/coordinates/issues/10) | [Spin-only ECI and Earth rotation](../README.md#earth-rotation), with explicit UT1 and reference tests | Complete for the mean-rotation model. Full Earth orientation and trajectories are separate. |
| [#11 Navigation](https://github.com/nholthaus/coordinates/issues/11) | [Rhumb lines, signed distances, interpolation, intersections and coordinated turns](navigation.md) | Complete for local intersections and fix-centred planar fly-by arcs. Guidance policy stays with the caller. |
| [#12 Visibility](https://github.com/nholthaus/coordinates/issues/12) | [Visibility reasons, sampled obstruction, slant range, mask and footprint](../README.md#visibility) and [effective radius](refraction.md) | Point-to-point refraction is optional. Masks and footprints follow straight rays. Sampling can miss narrow obstructions. |
| [#13 Rigid motion](https://github.com/nholthaus/coordinates/issues/13) | [Entity state, derivatives and propagation](../README.md#motion-and-routes) and unit-preserving pose rotation | Complete using the existing Entity. The caller supplies accelerations and chooses the integration scheme. |
| [#14 Projections](https://github.com/nholthaus/coordinates/issues/14) | [Standalone projections and reversible viewports](maps.md) with bounds and pixel tests | Complete for the four requested families. |
| [#15 Geographic drawing](https://github.com/nholthaus/coordinates/issues/15) | [MapCanvas](maps.md#draw-a-flight-over-a-terrain-tile) with tracks, rays, markers and signed bank | Complete for north-up terrain overlays. |
| [#16 Height above ground](https://github.com/nholthaus/coordinates/issues/16) | Typed construction and reverse lookup, checked conversion and missing-data tests | Complete for the default DTED source and supplied ground providers. |

## Work spanning multiple issues

### Coordinates 2.0.0

The [release checklist](https://github.com/nholthaus/coordinates/issues/32) covers a C++23 application installing Coordinates, converting positions, using terrain when available and comparing dated observations with a supplied model. The tests exercise the ten requests above and the seven [geodesy and camera fixes](https://github.com/nholthaus/coordinates/compare/9edfc6f...cd50399).

- [#24 Named components](https://github.com/nholthaus/coordinates/issues/24). Geodetic and AER positions accept matching getters directly. Swapped named angles fail at compile time. Bare degrees and raw tuples leave the order to the caller.
- [#25 Visibility](https://github.com/nholthaus/coordinates/issues/25). Viewshed sampling follows the shaded grid even on rectangular tiles. Tests cover serial and parallel cache eviction. Sampling can miss narrow features. Keep a borrowed tile valid while reading its grid and shade.
- [#26 Survey reconciliation](https://github.com/nholthaus/coordinates/issues/26). Tests separate base corrections, common errors, epoch changes and missing model coverage. Confirm which adjustments a receiver already applied.
- [#32 Installation and verification](https://github.com/nholthaus/coordinates/issues/32). Check [datum references](oracle-worklist.md), individual headers and the [installed application](../test/consumer) with data options on and off.

### Coordinates 2.2.0

- Phase R covers the [rotation API](../lib/rotation.h), [quaternions](../lib/quaternion.h) and [constant evaluation helpers](../lib/rotationDetail.h). To audit just those headers, set them as Doxygen inputs, clear `USE_MDFILE_AS_MAINPAGE`, set `EXTRACT_ALL = NO` and enable `WARN_IF_UNDOCUMENTED` and `WARN_IF_DOC_ERROR`.
- Phase 2 uses constrained point and vector traits. The ENU basis in [frameOfReference.h](../src/frameOfReference.h) serves positions and vectors, with NED reusing the same rotation. Retain the factored calculation to preserve runtime rounding. Multiplying by an expanded 3×3 matrix changes the order of the floating-point operations.
- The original phase 3 [body position](../README.md#body-relative-positions) uses `PositionXYZ<Mount>` and the same coordinate implementation as the other frames. [Tests](../test/bodyFrameTest.h) check units, nested mounts, explicit origins and dates.
- The original phase 5 [compile-time conversions](../README.md#constant-evaluation) cover angular, Cartesian and dated datum changes. [Conversion checks](../test/coordinateTest.h) require a constant mounted-to-Earth chain and a constant prefix before a runtime geoid lookup. [Helmert checks](../test/helmertTest.h) cover both directions with published examples.

### Coordinates 2.1.0

- [#27 Internal quantities](https://github.com/nholthaus/coordinates/issues/27) share [axis definitions](ROADMAP-strong-typed-kinds.md#c-type-checks-through-conversion) and allow constant evaluation of algebraic frame conversions. The public tuple contract is unchanged.
- [#28 Adjacent files](https://github.com/nholthaus/coordinates/issues/28) share a [continuous interpolation grid](geotiff.md#cross-a-file-boundary) when posts align without overlap.
- [#29 EGM2008](https://github.com/nholthaus/coordinates/issues/29) uses a [local undulation grid](geotiff.md#convert-between-egm2008-and-wgs84-heights) for checked height conversions in both directions.
- [#30 USGS 3DEP](https://github.com/nholthaus/coordinates/issues/30) supports [native NAD83 and NAVD88 samples](geotiff.md#read-a-usgs-seamless-elevation-tile). The reader leaves the horizontal realization unspecified.
- [#31 Motion validation](https://github.com/nholthaus/coordinates/issues/31) retains the supplied-model interface after a [three- and five-year comparison](motion-validation.md).
- [#37 Contours](https://github.com/nholthaus/coordinates/pull/37) trace level lines in [sampled grids or terrain](maps.md#draw-contours-coastlines-and-tracks). Coastlines and routes are independent layers.
- [#39 Parent builds](https://github.com/nholthaus/coordinates/pull/39) support [embedding Coordinates](../README.md#building-as-part-of-your-application) with the same target as an installed package.
- [#33 Local velocity axes](https://github.com/nholthaus/coordinates/issues/33) and [#34 Observer identity](https://github.com/nholthaus/coordinates/issues/34) now check site axes, dates and observer poses. See the [migration examples](../README.md#migrating-local-motion-and-observer-queries-after-200).
- [#35 Near-antipodal routes](https://github.com/nholthaus/coordinates/issues/35) uses a bracketed ellipsoidal inverse on terrestrial bodies. The [navigation limits](navigation.md#when-the-distance-model-matters) still apply.

For a local header check, configure with `-DCMAKE_VERIFY_INTERFACE_HEADER_SETS=ON` and build the `coordinates_verify_interface_header_sets` target.
