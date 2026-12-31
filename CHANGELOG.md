# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
Versions follow [Semantic Versioning](https://semver.org/spec/v2.0.0.html)
with a compatibility exception for the observer changes in 2.1.0.

## [Unreleased]

## [2.2.0]

### Added

- `PositionXYZ<Mount>` places a point on a fixed Cartesian body frame.
  Use `x()`, `y()`, `z()` and ordinary position conversions, including through nested mounts.
- Constant expressions now support look angles, local axes, ellipsoidal
  positions, ECEF and seven- and fourteen-parameter Helmert transformations.
  Inputs from an external geoid grid still require runtime evaluation.

### Changed

- Rebuild programs that exchange `Coordinate<BodyFrame<...>, ...>` across
  binary boundaries. Mounts over local frames now track an explicit origin
  and retain the destination's anchor on assignment. A zero origin is valid.
- Compile-time trigonometry now reduces angles about the nearest quadrant
  to preserve the meridian at the poles and the sign at the date line.

### Fixed

- Arithmetic on a local point keeps an unspecified origin distinct from
  an explicit anchor at zero. Subsequent assignment can inherit the site.
- A displacement on a fixed ECEF mount uses global axes even if the
  point has an observation date. Local mounts still check the site and date.

## [2.1.0]

**Upgrading from 2.0.0** requires a rebuild. Code that names the old
observer coordinate type or constructs relative rays from a pose needs
[source changes](README.md#migrating-local-motion-and-observer-queries-after-200).

### Added

- [Contours](docs/maps.md#draw-contours-coastlines-and-tracks) for sampled elevations and terrain tiles (#37).
- [GeoTIFF readers](docs/geotiff.md) interpolate across aligned files (#28), convert EGM2008
  heights with a local model (#29) and read USGS 3DEP elevations in their native references (#30).

### Changed

- Algebraic local conversions can run at compile time. Converting a local point with an inherited
  origin avoids a redundant origin comparison. Tuples and structured bindings remain compatible (#27).
- Rebuild clients using the optional GeoTIFF reader to pick up the new reader layout.
- Local velocity constructors inherit the supplied site's date when omitted.
  Transport rate rejects missing anchors, mismatched axes and conflicting
  dates (#33). Pass the site as the fourth constructor argument.
- Entity-relative positions, displacements and rays retain the observer's
  identity, pose and date (#34). Use `auto` or the entity's `observer_position`
  type. Rebuild clients exchanging these types, entities or velocity vectors.
  See the [migration examples](README.md#migrating-local-motion-and-observer-queries-after-200).
- Inverse distances and bearings near terrestrial antipodes now stay on the
  ellipsoid. The same solver supplies globe distances (#35). Existing route
  and projection limits still apply.

### Fixed

- When using `add_subdirectory`, Coordinates finds its own headers and terrain
  examples under its checkout. Its tests and examples now default to off in
  a parent build (#39).

## [2.0.0]

Coordinates now requires C++23, CMake 3.28 and units 3.6.1. Rebuild callers
and libraries together. See the [upgrade guide](README.md#upgrading-to-200)
and the [installed consumer](test/consumer/main.cpp).

### Added

- `fix.projectOntoTrack(start, end)` returns the along-track distance, signed
  cross-track distance and nearest point together. The position members
  `destination` and `ray` accept the corresponding tagged quantities directly.
- Positions provide route, local gravity, station motion and sightline
  operations. Angular rates provide rotational velocity and acceleration
  terms. Member and free forms share the implementations.
- A vector attached to a local frame through a fixed mount now respects
  the inherited origin during conversion and rejects mismatched arithmetic.
  Fixed mounts rotate free vectors directly, preserving small velocities.
  Direct AER conversion keeps angular precision close to the vertical.

- Assign a direct geodesic result to its position type for the endpoint.
  Use `auto` to keep both the endpoint and the arrival bearing.
- Add a frame-matched `Vector` displacement directly to a Cartesian point.
  Named vector axes preserve the component units. Local frame mismatches
  now throw `std::logic_error` in both debug and release builds.
- Pass a horizontal velocity directly to `propagate`, and a body-to-ECEF
  quaternion directly to `Entity`. Use `sensor.ray(direction)` for a mounted
  look direction or `sensor.worldAngularRate()` for its Earth-fixed rate.
- Write a raster with `image.writePpm(path)`.

- A local [GeoTIFF terrain source](docs/geotiff.md) supports Copernicus DEM surface
  heights and other explicitly referenced WGS84 grids. GDAL is optional.
- `GeodesicInverseResult::usedSphericalFallback()` identifies approximate inverse
  solutions. Rebuild code that exchanges this result because its layout changed.
  A direct leg of zero length keeps the exact start. Full turns now enter the solver.
- The [EGM96 gravity model](docs/fields.md#use-the-egm96-field) takes a local
  coefficient file. The [effective Earth radius](docs/refraction.md) is opt-in
  for a point-to-point terrain profile.
- [Route geometry](docs/navigation.md) covers rhumb lines, signed track distances,
  intermediate positions, local intersections and coordinated turns.
- [Normal gravity and the standard atmosphere](docs/fields.md) distinguish geometric
  and geopotential height and preserve the local frame of the gravity vector.
- [Relative velocity and rigid motion](README.md#motion-and-routes) distinguish changes of
  observer from changes of axes. Mounted positions keep their observation date.
- [Visibility](README.md#visibility) reports the blocking check, sampled terrain
  obstructions and slant ranges across a field of view.
- Construct a geodetic point with `heights::AboveGroundLevel{100_ft}` or choose a source
  with `heights::AboveGroundLevel{100_ft, terrain}`. Recover clearance with `terrain.heightAboveGround(point)`.
- **Height migration.** Terrain visibility now honors the input datum. Use
  `PositionGeodetic<datums::WGS84_G1674_MSL>` for EGM96 heights formerly passed as plain `LLA`.
  A missing correction produces an explicit error. Hit coordinates use the observer's datum.
- `EarthRotation` and `ECIFrame` use caller-supplied UT1 for spin-only position conversions.
  Tangential velocity and centrifugal acceleration join the Coriolis term. Local terms
  preserve the input origin and date and reject mismatched local frames.
- [Vector migration](docs/vectors.md) preserves scale and frame information. ECEF point differences
  keep the left operand's date. The general ENU vector now accepts `fromAER`.
- Standalone map projections, a reversible raster viewport and geographic overlays
  including a bank-aware aircraft symbol. See [drawing maps](docs/maps.md).

- `Terrain` accepts a caller-selected elevation source with a typed horizontal
  and vertical reference. `DTEDTiles` reads an explicit directory. Checked
  elevation, visibility and ray queries distinguish missing coverage from a
  real zero, a blocked path or a completed search with no hit.

- **Geographic grid interpolation** (`<shiftGrid.h>`). `QuadraticGrid` evaluates a regular
  grid with nine samples from caller-owned storage. It supports constant evaluation,
  preserves physical units and rejects extrapolation.
- **Survey reconciliation** (`<reconciliation.h>`). Compare dated ECEF or geodetic positions,
  apply a supplied motion model only across different coordinate epochs, and report signed
  local residuals. Recompute a single-base rover position with revised base coordinates.
- **Motion prediction** (`<motionPrediction.h>`). Predict geodetic or ECEF positions from
  two dates and a velocity model. Return displacement along the starting east, north and up axes.
- **Station motion** (`<stationMotion.h>`). Propagate a dated ECEF position at a constant velocity,
  fit east and north velocities from a station history, or interpolate them from nearby samples.
  These operations use caller-supplied observations or rates and work with terrain and geoid models disabled.
- **Ergonomic member API** (per `docs/API-form-policy.md`). Two-point measurements now read as directional
  members returning their distinctly-tagged kind: `a.euclideanDistanceTo(b)` (`ranges::Euclidean`),
  `a.slantRangeTo(b)` (`ranges::Euclidean` -- a slant range is a straight-line distance),
  `a.geodesicDistanceTo(b)` (`ranges::Geodesic`), and `a.bearingTo(b)`
  (`angles::Azimuth`), alongside the existing `distance`/`distanceTo`/`initialBearingTo`. Latitude conversion
  gains a position front door: `pos.geocentricLatitude()` / `pos.geodeticLatitude()`, which use the
  position's own datum ellipsoid (no argument).
- **Geodetic ↔ geocentric latitude conversion** (`src/latitudeConversion.h`): a new `angles::Geocentric`
  kind and `convertLatitude<ToNode, Ellipsoid>(from)` that converts between geodetic latitude (the ellipsoid
  normal, what GPS reports) and geocentric latitude (the ellipsoid centre) via the ellipsoid's eccentricity
  — a conversion the library did not previously provide. The two are distinct kinds that cannot be silently
  mixed. It is built as a small kind graph (geodetic latitude is the root, geocentric derives from it) routed
  by the same generic `least_common_ancestor` the frame graph uses, so a third latitude kind (conformal,
  reduced) would be one more node with no dispatcher change.
- **`Pose` ↔ geodesy interop**: a runtime 6-DOF pose now bridges to the position types for the
  moving-vehicle case (an aircraft centre of gravity in ECEF carrying a fixed sensor mount). `Pose::at(position,
  attitude)` places a pose at a geodesy position; `transformPoint` accepts and returns a Cartesian position
  type (e.g. a wing-mounted sensor's `ECEF` location); `rotateDirection` carries a body-axis boresight into
  the parent frame as the vehicle slews; and `Pose::from<Mount>()` lifts a compile-time `BodyTransform` mount
  so it composes onto a live vehicle pose (`sensorPose = vehiclePose * Pose::from<Mount>()`).
- **`PositionAER::fromObserver(observer, target)`**: a static factory for the observer-relative look angles
  (azimuth, elevation, range) of a target as seen from an observer — the observer-relative spelling of
  `PositionAER(target, observer)`. Previously advertised in the README but unimplemented.
- **`distanceSquared(a, b)`**: the squared straight-line distance between two points (an area), skipping the
  square root for performance-sensitive relative comparisons. Previously advertised but unimplemented.
- **Strongly-typed distances** (`src/ranges.h`): a distance is distinctly typed only where its reference
  genuinely differs. A straight-line distance through 3-space -- a Euclidean distance, or equally a slant
  range from an observer -- carries no reference surface, so it is one kind (`ranges::Euclidean`). A geodesic
  distance is measured along the ellipsoid surface (an arc, not a chord), so it is a distinct kind
  (`ranges::Geodesic`); mixing a surface distance with a straight-line distance is a compile error, while two
  straight-line distances interoperate freely. `PositionAER::range()` and the `distance()` / `magnitude()`
  accessors return `ranges::Euclidean`; `distanceTo()` / `GeodesicInverseResult::distance()` return
  `ranges::Geodesic`.
- **Strongly-typed position angles** (`src/angles.h`): latitude, longitude, azimuth, and elevation are now
  distinct `units::kind` types in the `angles::` namespace. They are all `degrees<>` but semantically
  incommensurable, so mixing them is a compile error — most importantly, a latitude and an azimuth (which
  previously shared both a type and a `SphericalTuple` slot) can no longer be silently confused.
  `PositionGeodetic::latitude()`/`longitude()`, `PositionAER::azimuth()`/`elevation()`, and every geodesic
  bearing accessor now return their tagged kind; AER azimuth, geodesic bearings, and any North-referenced
  heading unify as one `angles::Azimuth`. Orientation angles (yaw/pitch/roll) are left plain: they compose
  through the rotation math as a coupled triple, so tagging them would earn nothing.
- **Strongly-typed heights** (`src/heightKinds.h`, `src/heights.h`, `src/verticalDatum.h`): ellipsoidal
  (HAE) and orthometric (MSL) heights are now distinct `units::kind` types (`heights::Ellipsoidal`,
  `heights::Orthometric`). Both are lengths but mixing them in arithmetic or comparison is a compile error;
  the only bridge is an explicit conversion.
  A plain length still constructs into a height implicitly, so existing construction is unaffected.
  `heights::kind_for<Datum>` deduces which height a datum measures from its vertical reference. The
  topography producer side is tagged too: `DTED::orthometricHeight` / `NULL_TOPOGRAPHY::orthometricHeight`
  now return `heights::Orthometric`, and the `OrthometricHeight` concept accepts a length kind (via the new
  `is_length_quantity` predicate) as well as a plain length.
- **`PositionGeodetic::toEllipsoidHeight()` / `toOrthometricHeight()`**: convert a point's stored altitude
  between HAE and MSL through the datum's geoid, returning the tagged height kind.

- **Rotation-math library** in `lib/` (`quaternion.h`, `rotation.h`): four fully
  interconvertible, `constexpr`-capable rotation representations — `Quaternion`
  (canonical, Hamilton convention, active rotation), `EulerAngles` (intrinsic Z-Y-X
  Tait-Bryan yaw/pitch/roll), `RotationMatrix` (3x3 direction-cosine), and `AxisAngle`.
  Operations include compose (`operator*`), `conjugate`/`inverse`, `normalized`,
  `rotate` (a vector), `fromTwoVectors`, `slerp`, `identity`, and the `toQuaternion`/
  `toEulerAngles`/`toRotationMatrix`/`toAxisAngle` cross-conversions. Depends only on
  `units`, with a constant-evaluable trig fallback so trig-bearing conversions remain
  usable in a constant-expression context.
- **`BodyFrame`** (`src/bodyFrame.h`): a Cartesian frame rigidly attached to a parent
  frame at a compile-time offset and orientation, carried in the frame type via the
  `BodyTransform` policy (with `Offset` and `Attitude` convenience aliases). Body frames
  nest to arbitrary depth (e.g. a camera on a wingtip on an aircraft body in local NED)
  and join the existing frame graph with no dispatcher changes.
- **`Pose`** (`src/pose.h`): a runtime 6-DOF rigid transform (a translation plus a
  `Quaternion`) for bodies whose position and attitude vary over time. Provides
  `transformPoint`, `inverse`, composition via `operator*`, and `identity`.

### Changed

- **Station member migration.** Replace `auto next = station.propagate(v, epoch);`
  with `auto next = station.propagated(v, epoch);`. The member `propagate` now
  updates a mutable station and returns `void`, matching `Entity::propagate`.
  Review calls that discarded the old result. They now move the station.
  The free `propagate(station, v, epoch)` still returns a copy. Both stations
  and entities offer `displacement` for translation alone and `propagated` for
  an independent result.

- A mounted sensor's `ray()` keeps the assembly's date. `position(observer)`
  and `ray(observer)` now return observer-relative types. Use `auto` for
  these results and the no-argument forms for Earth-fixed geometry.
  Relative queries require equal dates. Advance the root of each assembly.
- A new camera looks along +X with +Y to the right and −Z up, matching
  `lookAt`. Remove any workaround for a mirrored initial view. Wireframes
  clip segments at the image edges and eye plane.

- Reuse three rows of elevations per block when shading large built-in DTED tiles.
  Custom tiles keep the original sampling order within each row.

- The type-level least-common-ancestor machinery (`traits::detail::depth`,
  `traits::detail::least_common_ancestor`) is now generic over a `Parent` accessor rather than hard-wired to
  a frame's `base_frame_type`, so one algorithm serves any single-parent node graph. The frame graph is
  unchanged (it uses the default `frame_parent` accessor); the generalization is the foundation for routing
  conversions between same-dimension kinds through their own parent graph.
- CMake packages use version 2.0.0. Request `find_package(coordinates 2 CONFIG REQUIRED)`.
- Geodetic and AER constructors and setters accept matching named quantities
  directly. Swapping latitude and longitude or using a range for altitude
  fails at compile time. Plain units and raw tuple storage remain available.
  Use `auto` for pointers to the six named setters. Custom positions with
  more than three components should pass the complete tuple.
- Position accessors now return tagged geodesy kinds instead of bare `units` quantities:
  `latitude()`/`longitude()` → `angles::Latitude`/`Longitude`, `azimuth()`/`elevation()` →
  `angles::Azimuth`/`Elevation`, the geodesic bearing accessors → `angles::Azimuth`, `range()` and
  `distance()`/`magnitude()` → `ranges::Euclidean`, and `distanceTo()` → `ranges::Geodesic`.
  Source-compatible for arithmetic and comparison against plain units; code that stored a result in an
  explicit `degrees<>`/`meters<>` should unwrap with `.to<...>()`.
- `PositionAER<Datum, AzElUnits, RangeUnits>` accepts the origin altitude independently of the
  slant-range unit. For example, a position with range in kilometres can take a site height of
  `100_ft`. The geodetic origin stores that height as 30.48 metres.
- `PositionGeodetic::altitude()` now returns the tagged height kind the datum measures
  (`heights::Ellipsoidal` for an ellipsoid-referenced datum, `heights::Orthometric` for a
  geoid-referenced one) instead of a bare `meters<>`. Source-compatible for arithmetic and comparison
  against plain lengths; code that stored the result in an explicit `meters<>` should unwrap with
  `.to<meters<>>()`.
- `FrameData` constructors are now `constexpr`, so body-frame conversions evaluate at
  compile time.
- CI hardened: warnings-as-errors, Debug configurations, an AddressSanitizer +
  UndefinedBehaviorSanitizer job, a feature-toggle job, and an install-smoke consumer
  that verifies `find_package(coordinates)` resolves against the installed package.

### Fixed

- Station fitting and interpolation use the unit-aware hypotenuse operation.
  This keeps the error and its threshold in matching units and avoids a
  compiler crash in GCC 14.2 when building the station example.

- At native resolution, viewsheds now use each axis's own spacing. Visibility
  and shading sample the same grid. An off-tile observer no longer acquires
  a marker at the image edge.

- Curved terrain sightlines use the geoid height at each sample. Disabling
  early exit still checks for obstruction by the ellipsoid. Vertical rays
  report a ground hit at zero surface distance when it lies ahead (#17, #19, #20).
- Free vectors between Earth-fixed and local frames preserve small velocities
  across datum changes by applying rotation and scale without translation (#18).
- Point dot products use the left origin even when the right point is
  expressed in a different coordinate frame (#22).
- `Camera::lookAt` keeps the image axes distinct when looking straight up
  or down. A coincident eye and target now throw `std::invalid_argument` (#23).

- Point `+=` and `-=` now respect local origins inherited through fixed mounts.
  Their results agree with `+` and `-` when the two anchors differ.

- Missing DTED tiles and contributing void posts no longer supply ground
  heights to AGL or clear a visibility search. These convenience calls now
  throw `TerrainException` on unavailable terrain. Direct legacy manager
  elevation retains zero outside coverage. Flat-mode rays can reach terrain
  below sea level.

- Checking whether a DTED tile is loaded no longer inserts or evicts a tile,
  promotes it in the cache, or throws for missing coverage. The loaded count
  excludes unopened and cleared tiles. Longitudes just west of a cell boundary
  stay in the western cell.

- Search terrain through the last interval, including ranges shorter than the first
  step. Aim, refine and report heights with the same curvature setting. Terrain
  intersections still depend on sampling and can miss features between samples.

- Reject a missing station at the Earth's centre before querying a motion model,
  including predictions over a zero-length interval.

- Kept the two angles independent when converting a spherical point stored in other
  units. Optimized MSVC builds could use the longitude for both angles in an ECEF conversion.

- Ensured the Windows static library can be installed when all optional data sources are disabled.
- Fixed the hillshade aspect computation, which used an integer-backed `dimensionless` accumulator and so
  truncated the aspect angle (radians) to whole integers, discarding almost all of the slope-facing-direction
  signal. Aspect is now a floating-point value. The effect is invisible on near-flat terrain (the previous
  golden tile) but corrupts the directional shading across real relief; a new `hillshadeK2` test over the
  Karakoram exercises the aspect term that the flat tile never did.
- Corrected the `IGS08_MSL` datum, which incorrectly referenced `NAD83`.
- Fixed a `PositionAER` constructor typo referencing `sphericalTuple`.
- Removed a false `constexpr` marking on the geoid-undulation lookup-table lookups.
- Corrected a bogus longitude wrap in the ECEF-to-geodetic conversion.
- Fixed broken `find_package` packaging: the install now ships the complete set of
  public headers, pins the `units` dependency version, and links the library even when
  all optional sources are disabled.

## [1.1.0]

- Second tagged release.

## [1.0.0]

- Initial tagged release.

[Unreleased]: https://github.com/nholthaus/coordinates/compare/2.2.0...HEAD
[2.2.0]: https://github.com/nholthaus/coordinates/compare/2.1.0...2.2.0
[2.1.0]: https://github.com/nholthaus/coordinates/compare/2.0.0...2.1.0
[2.0.0]: https://github.com/nholthaus/coordinates/compare/1.1.0...2.0.0
[1.1.0]: https://github.com/nholthaus/coordinates/compare/1.0.0...1.1.0
[1.0.0]: https://github.com/nholthaus/coordinates/releases/tag/1.0.0
