# Coordinates

## Description

Coordinates is a generic, mostly-compile-time, type-driven C++23 library for representing, transforming, and reasoning about physical position on and around the Earth. It is designed for technically demanding domains such as aerospace simulation, radar and RF analysis, navigation, autonomy, and scientific modeling—domains where *implicit assumptions* about coordinate frames, datums, or units routinely lead to subtle and costly errors.

The library provides **strongly typed point representations**, **explicit reference frames**, and **well-defined geodetic models**. Conversions between representations are expressed directly in the type system, allowing many classes of errors to be detected at compile time rather than at runtime. Where implicit conversions are permitted, they are intentionally constrained to cases that are physically unambiguous.

Reference frames form a graph, and a single generic `convert<From, To>` transforms between any two by routing through their **least common ancestor**—there is no N² matrix of hand-written pairwise conversions. The algorithm is chosen from the frame *types*, so adding a new frame (including the body frames described below) requires no changes to the conversion dispatcher.

Coordinates builds on the `units` library to enforce dimensional correctness and integrates geodesy concepts—ellipsoids, horizontal and vertical datums, geoids, and terrain—as first-class abstractions rather than hidden global assumptions.

Read [terrain elevations](#terrain-and-coverage) from Digital Terrain Elevation Data (DTED), GeoTIFF grids or your own source. [Line of sight](#visibility) accounts for Earth curvature and reports missing terrain at sampled locations.

[Map projections and geographic files](docs/maps.md) covers [terrain contours](docs/maps.md#draw-contours-coastlines-and-tracks), coastlines, tracks and printable vector maps. [Drawing a globe](docs/globe.md) shows how to place geographic layers on a rotating ellipsoid and replay a timed path.

---

## Design Goals and Non-Goals

### Design Goals

- **Strong typing and physical correctness**
- **Explicit reference frames and datums**
- **Compile-time validation where possible**
- **Deterministic and reproducible results**
- **Scalability**
- **Optional terrain integration**  

### Example: Why Strongly Typed Coordinates Matter

```cpp
const LLA observer(42_deg, -71_deg, 23_m);
const LLA target(observer.latitude(), observer.longitude(), 150_m);
const ECEF ecef = target;
const ENU enu(target, observer);

// Swapping the two named angles is a compile-time error.
// const LLA invalid(observer.longitude(), observer.latitude(), 150_m);
```

Ordinary degree literals work in either slot. The named angles let the compiler
distinguish latitude from longitude even though both use degrees.

---

## Requirements and Dependencies

- **Language standard:** C++23
- **CMake:** 3.28 or newer
- **Required dependency:** `units` 3.6.1
- **Optional runtime data:** DTED tiles, [GeoTIFF grids and local height models](docs/geotiff.md)

When building Coordinates from source, CMake can fetch `units` 3.6.1 if it is missing
(`COORDINATES_FETCH_DEPS` defaults to on). When using an installed package, CMake
needs to find `units` and any enabled dependencies, such as GDAL, on your package search path.

### Example: Dependency Resolution

```cmake
find_package(coordinates 2.2 CONFIG REQUIRED)

target_link_libraries(my_target
    PRIVATE coordinates::coordinates
)
```

The `units` dependency is propagated transitively.

### Building as part of your application

If the Coordinates checkout is in `external/coordinates` under your application,
add the following lines after declaring your application target.

```cmake
add_subdirectory(external/coordinates)
target_link_libraries(my_target PRIVATE coordinates::coordinates)
```

This builds the library with your application. Tests and examples default to off
when Coordinates is a subproject. Enable them with `COORDINATES_BUILD_TESTS`
and `COORDINATES_BUILD_EXAMPLES` when needed.

---

## How to Build

Install CMake 3.28 or newer, Git and a C++23 compiler. Run the following commands
from the repository root. The first configuration downloads missing dependencies.
On Windows, use a Visual Studio developer shell.

### Example: Building Coordinates (Default Configuration)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

DTED, line of sight and geoid support are on by default. GeoTIFF and geographic file readers are optional.

---

## Build Configuration Options

The library provides feature toggles to minimize compile time, binary size, and runtime dependencies when appropriate.

| Option | Description |
|------|-------------|
| `COORDINATES_BUILD_TESTS` | Build the test suite |
| `COORDINATES_BUILD_EXAMPLES` | Build example programs |
| `COORDINATES_ENABLE_DTED` | Enable DTED terrain support |
| `COORDINATES_ENABLE_LOS` | Enable [line of sight and viewsheds](#visibility) (defaults to the DTED setting) |
| `COORDINATES_ENABLE_GEOTIFF` | Read [local elevation grids](docs/geotiff.md) with GDAL 3.6 or newer (off by default) |
| `COORDINATES_ENABLE_GEOGRAPHY` | Read [GeoJSON, KML and GPX files](docs/maps.md#reading-files) (off by default) |
| `COORDINATES_ENABLE_GEOIDS` | Enable geoid models |
| `COORDINATES_ENABLE_EGM96` | Enable EGM96 geoid |
| `COORDINATES_ENABLE_GEOID12A` | Enable GEOID12A |
| `COORDINATES_ENABLE_USGG2012` | Enable USGG2012 |

Disabling options may speed up compile time in applications that don't use the features.

### Example: Disabling Optional Components

```bash
cmake -S . -B build-core -DCOORDINATES_BUILD_TESTS=OFF -DCOORDINATES_ENABLE_DTED=OFF -DCOORDINATES_ENABLE_GEOIDS=OFF
cmake --build build-core --config Release
```

This configuration is appropriate for purely geometric or space-based applications.

---

## How to Install

### Example: Installing Coordinates (Default Case)

```bash
cmake --install build --config Release --prefix stage
```

This installs headers, libraries and CMake package files under `stage`. Pass the
absolute path to that directory as `-DCMAKE_PREFIX_PATH=...` when configuring
your application. If you supplied an existing units installation, keep it on
the package search path too.

---

## How to Use Coordinates in Your Project

### Example: Typical Integration

```cmake
find_package(coordinates 2.2 CONFIG REQUIRED)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE coordinates::coordinates)
```

No additional include paths or compile flags are required.

### Upgrading to 2.0.0

Rebuild your application and libraries together. The [installed example](test/consumer/main.cpp)
exercises [vector migration](docs/vectors.md), implicit frame conversion and station motion.
Use `station.displacement(v, epoch)` for the change, `station.propagated(v, epoch)` for
a copy and `station.propagate(v, epoch)` to update the station. Check any calls that
previously discarded the return value. See the [changelog](CHANGELOG.md) for changes
to height references, named quantities and observer-relative geometry.

### Migrating local motion and observer queries after 2.0.0

In 2.1.0, rebuild applications and libraries that exchange velocity vectors,
entities, relative positions, rays or GeoTIFF readers. The observer changes
can also require source edits. If an application still needs the old interface,
use `find_package(coordinates 2.0.0 EXACT CONFIG REQUIRED)` with a 2.0.0 installation.

- Pass the site as the fourth argument when constructing a local velocity.
  An omitted date now inherits the site's date. A component-only vector still
  works for algebra. [Transport rate](#motion-and-routes) requires an anchor.
- Replace an explicit `Coordinate<Body::observer_frame, CartesianTuple>` return
  or variable type with `Body::observer_position` for `sensor.position(vehicle)`,
  where `Body` is your entity type. A local variable declared with `auto` already
  keeps the observation. Subtracting two readings in the same observation
  gives a displacement vector. To compare readings from different vehicles,
  query both in Earth-fixed axes or relative to one vehicle.
- Obtain a relative ray with `sensor.ray(vehicle)`. A default constructor or
  a bare pose cannot supply the observer identity required by a relative ray.
- [Near-antipodal routes](docs/navigation.md#when-the-distance-model-matters)
  on Earth now use the ellipsoid. Stored distances and bearings from a former
  spherical approximation may change substantially.

---

## Background

Coordinates models Earth-referenced position using several distinct concepts:

- **Ellipsoid**  
  A mathematical approximation of the Earth’s shape (e.g., WGS84).

- **Horizontal datum**  
  Defines how latitude and longitude are interpreted relative to an ellipsoid.

- **Vertical datum**  
  Defines how height is measured (ellipsoidal vs orthometric).

- **Geoid**  
  A gravity-based surface used to convert ellipsoidal height to mean sea level.

- **Topography**  
  The physical terrain surface derived from elevation data.

These distinctions are critical when computing distances, angles, and visibility.

### Example: Height Depends on Datum

A point at a given latitude and longitude may have:
- One height relative to the ellipsoid
- A different height relative to mean sea level

Coordinates requires these choices to be explicit.

---

## Core Concepts

Coordinates is built around a small set of foundational concepts that define how physical location is represented, transformed, and reasoned about. Understanding these concepts is essential to using the library correctly and effectively.

---

### Points Represent Physical Locations

A *point* represents a **real physical location**, not merely a tuple of numbers. Each point encodes:

- a mathematical representation (e.g., spherical, Cartesian),
- an associated reference frame,
- and an implicit or explicit datum context.

Different point types may use different representations, but they can still refer to the same physical location.

#### Example: Same Location in Multiple Frames

```cpp
const LLA observer(42_deg, -71_deg, 23_m);
const LLA target(42.01_deg, -71_deg, 150_m);
const ECEF fixed = target;
const ENU local(target, observer);
const NED northEastDown = local;
```

---

## Using Coordinates

### Point Classes

The library provides several concrete point types:

- `LLA` — latitude, longitude, height
- `ECEF` — Earth-centered Earth-fixed Cartesian
- `ENU` — local East-North-Up tangent frame
- `NED` — local North-East-Down tangent frame
- `AER` — azimuth, elevation, range

These frames are based on the WGS84 ellipsoid. *Many* additional datums are available, and can be specified using the non-aliased classes:

- `PositionGeodetic<Datum>` — latitude, longitude, height
- `PositionECEF<Datum>` — Earth-centered Earth-fixed Cartesian
- `PositionENU<Datum>` — local East-North-Up tangent frame
- `PositionNED<Datum>` — local North-East-Down tangent frame
- `PositionAER<Datum>` — azimuth, elevation, range
- `PositionXYZ<Mount>` — Cartesian position in a fixed [body frame](#body-relative-positions)

Each type encodes both representation and reference frame.

### Example: Creating Geodetic Points

```cpp
PositionGeodetic p(34.0_deg, -118.0_deg, 100.0_m);
```

---

# Point Class Operations

This document describes the operations exposed by point types in the **Coordinates** library.
It is intended to be read as a *user-facing contract*: what users can rely on being available,
what each operation means physically, and when particular operations are appropriate.

The descriptions below are derived from the public headers in the project and avoid speculative
or implied APIs.

---

## Overview

Point types in Coordinates are **value types** representing physical locations expressed in a
specific coordinate representation, reference frame, and datum context.

All point types provide:

1. Representation-specific component accessors
2. Equality and validity queries
3. Distance and magnitude-related operations (where physically meaningful)
4. Frame and datum context required for safe conversion

Operations are intentionally constrained. Only operations that are physically meaningful for a
given representation are exposed.

---

## Common Operations Across Point Types

The following operations are implemented consistently across the primary point types
(`PositionGeodetic`, `PositionECEF`, `PositionENU`, `PositionNED`, `PositionAER`, `PositionXYZ`).

### Null State

- `bool isNull() const`  
  Returns `true` if the point represents the zero-value of its representation.
  This is a representational check, not a physical validity check.

---

### Equality and Comparison

- `bool isSame(const Point& other, T tolerance) const`  
  Compares two points using a scalar tolerance.

- `bool isSame(const Point& other, const Point& tolerance) const`  
  Compares both positions in the tolerance point's frame. Each component is an
  inclusive, nonnegative limit. Each position keeps its observation date.
  Longitude and azimuth take the shorter path around the circle.
  A local tolerance can inherit a single shared origin from positions in its datum.
  Supply an explicit origin when the positions use different origins or neither
  supplies one. Otherwise the tolerance's default origin is used in those cases.

For example, to allow more vertical error than horizontal error at a site,

```cpp
const LLA site(41.8781_deg, -87.6298_deg, 180_m);
const ENU offset(0.5_m, 0.5_m, 2_m, site);
const ENU limits(1_m, 1_m, 3_m, site);
const bool nearby = site.isSame(offset, limits);  // true
```

---

### Straight-Line Distance

- `auto distance(const Point& other) const`

Returns the Euclidean (straight-line) distance between two points in the same representation.
This operation does **not** compute geodesic or surface distance.

---

### Frame Data Access

- `const FrameData& frameData() const`  
  Returns the frame metadata associated with the point.

- `void setFrameData(const FrameData&)`  
  Sets frame metadata (used internally and during conversions).

These functions exist primarily to support the conversion infrastructure and are rarely needed
in application-level code.

---

## PositionGeodetic

Represents a geographic position using latitude, longitude, and altitude, together with datum
and epoch information.

### Component Accessors

- `latitude()` / `setLatitude(...)`
- `longitude()` / `setLongitude(...)`
- `altitude()` / `setAltitude(...)`

Accessors return **strongly-typed geodesy kinds**, not bare `units` quantities: `latitude()` is an
`angles::Latitude`, `longitude()` an `angles::Longitude`, `altitude()` the height kind the datum measures
(`heights::Ellipsoidal` or `heights::Orthometric`). Likewise `PositionAER::azimuth()`/`elevation()` are
`angles::Azimuth`/`angles::Elevation` and geodesic bearings are `angles::Azimuth`; `range()`,
`distance()`, and `magnitude()` are a `ranges::Euclidean` (a straight-line distance -- a slant range is
this same quantity), while `distanceTo()` is a `ranges::Geodesic` (a surface distance). Each is a
`units::kind` tag over a plain unit, so quantities that share a dimension but not a meaning — a latitude and
an azimuth (both `degrees<>`), or a surface distance and a straight-line distance (both `meters<>`) — can
never be silently interchanged; mixing two different kinds is a compile error. A plain unit still constructs
into a kind implicitly (so `LLA p(34_deg, -118_deg, 100_m)` is unchanged), and `.to<PlainUnit>()` unwraps
when you need the raw value.

`geocentricLatitude()` uses the surface of the reference ellipsoid and ignores altitude.
For the angle of an elevated point from Earth's center, convert it to ECEF and use
`atan2(z, hypot(x, y))` with all components in the same unit.

`toOrthometricHeight()` uses the current vertical datum. An ellipsoid alone supplies
no geoid correction. To express an ellipsoidal `LLA` position `gps` relative to EGM96,
enable that model and let the destination datum select the correction.

```cpp
const PositionGeodetic<datums::WGS84_G1674_MSL> mapped = gps;
const auto height = mapped.altitude();
```

---

### Datum and Epoch

- `date()`  
  Returns the decimal-year date associated with the position.

Time-dependent datum conversions use the observation date. To predict a station's position
at another date, supply its [velocity](#station-motion).

---

### Equality and Distance

- `isNull()`
- `isSame(...)`
- `distance(...)`  
  Straight-line Euclidean distance through space.

---

### Geodesic (Ellipsoid Surface) Operations

The inverse solver uses the datum's reference ellipsoid for distance and
both forward bearings. A separate [azimuth solve](docs/navigation.md#when-the-distance-model-matters)
handles nearly opposite points on Earth. For a custom body, check
`a.inverseTo(b).usedSphericalFallback()` before relying on an ellipsoid result.
The single-value helpers omit this flag.

- `inverseTo(const PositionGeodetic&)`  
  Returns a geodesic inverse result containing surface distance and bearings.

- `distanceTo(const PositionGeodetic&)`  
  Returns the surface distance from the same inverse calculation.

- `initialBearingTo(const PositionGeodetic&)`
- `finalBearingTo(const PositionGeodetic&)`

- `destination(azimuth, distance)`  
  Assign the result to a position to keep just the endpoint. Use `auto` for the endpoint and arrival bearing.

```cpp
const LLA start(42_deg, -71_deg, 23_m, 2024.5_yr);
const LLA next = start.destination(90_deg, 1_km);
```

The endpoint retains the starting altitude and date.

---

## PositionECEF

Represents a position in Earth-Centered, Earth-Fixed Cartesian coordinates.

### Component Accessors

- `x()` / `setX(...)`
- `y()` / `setY(...)`
- `z()` / `setZ(...)`

---

### Epoch

- `date()`  
  Date-of-observation used for datum transformations.

---

### Vector Operations

- `dotProduct(const PositionECEF&)`
- `magnitude()`

These operations treat the position as a vector from the Earth’s center.

---

### Equality and Distance

- `isNull()`
- `isSame(...)`
- `distance(...)`

---

## PositionENU

Represents a local East-North-Up tangent frame centered on a specific origin.

### Component Accessors

- `east()` / `setEast(...)`
- `north()` / `setNorth(...)`
- `up()` / `setUp(...)`

---

### Frame Origin

- `origin()`  
  Returns the geodetic origin defining the local frame.

---

### Magnitude and Distance

- `magnitude()`  
  Euclidean magnitude relative to the local origin.

- `distance(...)`

---

## PositionNED

Represents a local North-East-Down tangent frame.

### Component Accessors

- `north()` / `setNorth(...)`
- `east()` / `setEast(...)`
- `down()` / `setDown(...)`

Other operations mirror `PositionENU` with axis orientation differences.

---

## PositionAER

Represents an observer-relative position using azimuth, elevation, and range.

### Component Accessors

- `azimuth()`
- `elevation()`
- `range()`

### Construction

`PositionAER` cannot be constructed implicitly from absolute positions.
It must be explicitly created with observer context.

---

## Body-relative positions

Use `PositionXYZ` for a point on a fixed mount. Give it the mount's frame and
the point's offset along its X, Y and Z axes. This wingtip sits three metres
east of the local origin. Its X axis points north.

```cpp
using Wingtip = BodyFrame<NED::reference_frame, Offset<0_m, 3_m, 0_m>>;
constexpr PositionXYZ<Wingtip> tip{3_ft, 0_ft, 0_ft};
constexpr NED local = tip;
static_assert(local.north() == 3_ft && local.east() == 3_m);

// Supply the local origin and observation date to place it on Earth.
constexpr LLA site(42_deg, -71_deg, 6000_m, 2024.5_yr);
constexpr PositionXYZ<Wingtip, feet> probe{3_ft, 0_ft, 0_ft, site, site.date()};
constexpr ECEF location = probe;
static_assert(probe.x() == 3_ft && location.date() == site.date());
```

Use `x()`, `y()`, `z()` and the corresponding setters. A mount on ECEF needs
no local origin. When upgrading, rebuild any code that exchanges raw
`Coordinate` objects on local mounts. They now remember whether an origin
was supplied, including an explicit origin at zero.

A fixed mount, a changing pose and a reading relative to another vehicle carry different information.

- **`BodyFrame<Parent, Transform>`** — a Cartesian frame rigidly attached to a parent at a **compile-time**
  offset and orientation (a static mounting). A body-local point converts through the frame graph to NED,
  ECEF, and so on. Body frames nest to arbitrary depth (camera on a wingtip on an aircraft in local NED).
- **`Pose`** — a **runtime** 6-DOF rigid transform (a translation plus a `Quaternion`) for a body whose
  position and attitude vary each frame (a moving vehicle, a slewing sensor). `Pose::at(position, attitude)`
  places it; `transformPoint` maps a body-local offset into the parent frame (returning the same position
  type — e.g. an `ECEF` sensor location); `rotateDirection` carries a body-axis boresight into the parent
  frame as the body slews; `Pose::from<Mount>()` lifts a fixed `BodyTransform` mount so it composes onto a
  live vehicle pose (`sensorPose = vehiclePose * Pose::from<Mount>()`).
- **`Entity::observer_position`** keeps the observer, pose and date of a relative
  reading. For example, `sensor.position(aircraft)` measures a local offset.
  `sensor.position()` gives the Earth-fixed position.

```cpp
// The aircraft owns the mount and supplies its position and date.
const LLA site(42_deg, -71_deg, 6000_m, 2024.5_yr);
Entity<datums::WGS84_G1674> aircraft(site);
auto& sensor = aircraft.attach(CartesianTuple(0.5_m, 3.2_m, -0.1_m));
const ECEF location = sensor.position();
const auto beam = sensor.ray();
```

---

# Coordinate Conversions

This document describes how coordinate conversions are performed in the **Coordinates** library.
It focuses on how *users* express conversions in code, the rules governing implicit and explicit
conversions, and the rationale behind those rules.

The goal of the conversion model is to preserve **physical meaning**, avoid ambiguity, and make
incorrect transformations difficult or impossible to express.

---

## Overview

A coordinate conversion transforms a point from one representation or reference frame into another
while preserving the underlying physical location.

Examples of conversions include:

- Geodetic ↔ Earth-centered Cartesian
- Global ↔ local tangent frames
- Absolute ↔ observer-relative representations

Conversions may be **implicit** or **explicit**, depending on whether additional context is required.

---

## Implicit Conversions

Implicit conversions are permitted only when the transformation is *physically unambiguous* and
does not require additional user-supplied context.

In these cases, the compiler is allowed to perform the conversion automatically.

### Characteristics of Implicit Conversions

The destination type selects the frame and units. An existing local position carries
its origin, so changing from ENU to NED can reuse it. For a new local frame, supply
the observer once. Accuracy depends on the model, source data and numeric precision.

---

### Example: Geodetic to Earth-Centered Cartesian

```cpp
const LLA geo(42_deg, -71_deg, 23_m);
const ECEF ecef = geo;
```

This conversion is unambiguous: both representations describe the same absolute physical location
in different coordinate systems.

A conversion (one point re-expressed) is distinct from a **measurement** (a relationship between two
points). Measurements read as directional members returning their distinctly-typed kind, so a surface
distance cannot be confused with a straight-line distance (a slant range is a straight-line distance --
`ranges::Euclidean` -- not a distinct kind):

```cpp
LLA a = ..., b = ...;
ranges::Geodesic  surface = a.geodesicDistanceTo(b);   // surface distance
ranges::Euclidean slant   = a.slantRangeTo(b);         // straight line, observer->target
ranges::Euclidean euclid  = a.euclideanDistanceTo(b);  // straight line, 3-D (same kind as slant)
angles::Azimuth   bearing = a.bearingTo(b);            // forward azimuth
```

---

### Example: Choose the local axes

```cpp
const LLA observer(42_deg, -71_deg, 23_m);
const LLA target(42.01_deg, -71_deg, 150_m);
const NED local(target, observer);
const ENU eastNorthUp = local;
const AER look = local;
```

All three local positions describe the same target from the same observer.

---

### Example: Mixing Representations in Algorithms

```cpp
const LLA a(42_deg, -71_deg, 23_m);
const ECEF b(6378137_m, 0_m, 0_m);

const auto d = a.distance(b);
```

The algorithm internally performs the necessary conversions to operate on a common representation.
The user does not need to manually align frames.

---

## Explicit Conversions

Some conversions require additional information to be physically meaningful. These conversions
cannot be implicit and must be expressed explicitly by the user.

Explicit conversions make required context visible in the call site.

---

### Observer-Relative Conversions

Azimuth, elevation, and range are defined *relative to an observer*. There is no meaningful way to
compute them without specifying that observer.

### Example: Absolute to Observer-Relative

```cpp
const LLA observer(42_deg, -71_deg, 23_m);
const LLA target(42.01_deg, -71_deg, 150_m);
const AER aer(target, observer);
```

This conversion cannot be implicit because the observer is not inherent to the target.

---

### Local Tangent Frame Conversions

Local ENU and NED frames are defined relative to an explicit origin.

### Example: Global to Local Frame

```cpp
const LLA observer(42_deg, -71_deg, 23_m);
const LLA target(42.01_deg, -71_deg, 150_m);
const ENU local(target, observer);
```

The origin defines the orientation and position of the local frame.

---

## Conversion as Assignment

Implicit conversions are expressed using assignment or copy-initialization syntax.

### Example: Assignment Conversion

```cpp
ECEF ecef;
ecef = geo;
```

The assignment expresses a conversion, not a mutation of the original object.

---

## Value Semantics

All conversions produce new value objects. The source object is never modified.

```cpp
const ECEF ecef = geo;   // geo remains unchanged
```

This allows conversions to be composed safely and used freely in multithreaded contexts.

---

## Conversion Design Principles

The conversion model follows these rules:

- Preserve physical meaning at all times
- Require explicit user intent when context is missing
- Prefer compile-time enforcement over runtime checks
- Make common, safe conversions easy
- Make dangerous or ambiguous conversions impossible

---

### Converting Between Datums

Coordinates allows explicit conversion between datums when sufficient information is available.

### Example: Converting Height Using a Geoid

Height comes in two flavours that must never be silently mixed: **ellipsoidal** (HAE, what GPS reports)
and **orthometric** (MSL, what a map reports). They differ by the geoid undulation, which depends on
position, so the conversion needs a point, not a bare number. `PositionGeodetic` carries the point, and
its `altitude()` is tagged with the height kind the datum measures — an ellipsoid-referenced datum yields
an `heights::Ellipsoidal`, a geoid-referenced datum an `heights::Orthometric` — so the reference surface
is part of the type. `toEllipsoidHeight()` and `toOrthometricHeight()` convert between them.

```cpp
// A point on a geoid-referenced datum stores an orthometric (MSL) height.
PositionGeodetic<datums::NAD83_NAVD88> point(41.87917_deg, -87.62917_deg, 0.0_m);

auto msl = point.altitude();            // heights::Orthometric (deduced from the datum)
auto hae = point.toEllipsoidHeight();   // heights::Ellipsoidal (undulation added)

// The two heights are distinct types: `msl + hae` is a compile error. Unwrap to operate in plain units:
meters<> altitudeMSL = msl.to<meters<>>();
```

---

## Earth rotation

For a spin-only view of Earth, supply the elapsed UT1 time from J2000 (JD 2451545.0).
The same rotation works for every point at that instant.

```cpp
using Datum = horizontalDatums::WGS84_G1674;
using Fixed = ECEFFrame<Datum>;
using Inertial = ECIFrame<Datum>;

const EarthRotation at(6_hr);
const CartesianTuple site(6378137_m, 0_m, 0_m);
const auto inertial = convert<Fixed, Inertial>(site, at);
const auto back = convert<Inertial, Fixed>(inertial, at);
```

Earth-fixed +X rotates east around the common north pole. For a longer path,
pass each endpoint's metadata to the usual conversion, for example
`convert<Geodetic3DFrame<WGS84_G1674>, Inertial>(lla.point(), lla.frameData(), at)`.
The observation year for a datum transformation is independent of UT1.

`earth::rotationAngle(elapsed)` returns radians in [0, 2 pi) using
[IAU 2000 Resolution B1.8](https://www.iers.org/SharedDocs/Publikationen/EN/IERS/Publications/tn/TechnNote29/tn29.pdf?__blob=publicationFile&v=1#page=133).
The [reference checks](test/suites/inertialtest.cpp) include [ERFA's UT1 case](https://github.com/liberfa/erfa/blob/master/src/t_erfa_c.c#L3434-L3436)
and compare angles within 10^-12 radians at the tested epochs. The model omits precession,
nutation, frame bias and polar motion. The caller handles UTC, leap seconds and UT1 corrections.
The nominal WGS84 rate is 7.292115 x 10^-5 rad/s along +Z.

A position rotation alone cannot convert a velocity between moving frames.
Use `omega.tangentialVelocity(offset)` for the velocity due to rotation.
`omega.coriolisAcceleration(velocity)` gives the positive transport term 2 omega x v.
`omega.centrifugalAcceleration(offset)` gives the outward apparent acceleration.
Use the same axes, local origin and observation date for both inputs.

## Motion and routes

A receiver parked on the equator has zero ground speed. Viewed from inertial
space it travels east at about 465.1 m/s. Keep the observer and the axes
separate when both matter. Using the frames and instant above,

```cpp
const Vector<Fixed> radius(6378137_m, 0_m, 0_m);
const RelativeVelocity<Fixed> parked{};
const auto moving = parked.relativeTo<Inertial>(radius); // still in Earth-fixed axes
const auto orbit = moving.expressedIn<Inertial>(at);     // same motion in inertial axes
const auto speed = orbit.speed();
```

`RelativeVelocity<Observer, Axes>` stores one velocity vector. The axes
default to the observer's. Supply the geocentric displacement at the same
instant and in the same axes as the velocity. For dated inputs, set both
observation dates together, e.g. `parked.value.setFrameData(radius.frameData())`
on a mutable `parked`. Different dates raise `std::invalid_argument`.
The two operations above
support the spin-only Earth model. For ordinary changes between Earth-fixed
and tangent axes, use the existing `VelocityVector` conversions.

The site supplies the local north, east and down axes for transport rate.

```cpp
const LLA site(42_deg, -71_deg, 23_m, 2024.5_yr);
const VelocityVector<NED::reference_frame> velocity(0_mps, 100_mps, 0_mps, site);
const auto rate = site.transportRate(velocity);
```

Both the member and free function reject missing origins, differing axes
or conflicting dates with `std::invalid_argument`. An explicit fifth argument
sets the velocity date. Longitude wraps at the date line. Height affects
curvature through the site's ellipsoidal height. Eastward transport is
undefined at either exact pole.

A moving `Entity` already holds position, attitude, ECEF velocity and body
rate. Supply accelerations to obtain all four derivatives without advancing
time. For example, a body rolling while accelerating forward along ECEF X
at this instant can be written as

```cpp
Entity<datums::WGS84_G1674> aircraft(ECEF(6378137_m, 0_m, 0_m));
const auto linear = 2_mps / 1_s;
const auto roll = 1_rad / 1_s / 1_s;
const auto change = aircraft.derivative({linear, {}, {}}, {roll, {}, {}});
const auto rate = aircraft.worldAngularRate();
```

`change.velocity` and `change.acceleration` use ECEF axes.
`change.attitudeRate` is the derivative of the body-to-parent quaternion,
using the Hamilton product in the order ½ q ⊗ ω. As with `angularRate()`,
the components of `change.angularAcceleration` use body axes.
`worldAngularRate()` gives the assembly's angular rate in Earth-fixed axes.
A rigidly attached sensor has the same world rate even if it faces another direction.
`rotateDirection` rotates components without adding translation or lever-arm
motion. Use `tangentialVelocity` for a fixed offset. Differentiate the
root of a rigid assembly.

```cpp
aircraft.setVelocity({10_mps, 0_mps, 0_mps});
const auto travel = aircraft.displacement(2_s); // +20 m along ECEF X
const auto future = aircraft.propagated(2_s);   // Independent copy of the assembly
aircraft.propagate(2_s);                        // Advance the original assembly
```

A simulation step updates position and attitude at the current rates and
normalizes the quaternion. It leaves the geodetic observation date unchanged.
A copy includes every attached sensor. Use the in-place form when stepping a
simulation repeatedly. Calling these operations or `derivative` on an attachment
throws `std::logic_error`.

For a sensor attached to that aircraft, choose the question you want to ask.

```cpp
const auto world = sensor.ray();           // Where does it point over the Earth?
const auto onboard = sensor.ray(aircraft); // Where does it point in aircraft axes?
```

Both rays carry the observation date. Send `world` to terrain intersection
on the same horizontal datum. The free function defaults to WGS84. For a
different datum, choose a matching `LineOfSight` and terrain source.
The compiler rejects `onboard` there. Use `auto` for `sensor.position(aircraft)`
as well. Its coordinates use the aircraft's axes and origin. Relative positions,
poses and rays between assemblies with different dates throw `std::invalid_argument`.

Local readings retain the observer's identity, world pose and date by value.
Copies remain usable after the observer goes away. Combining different
observations throws `std::logic_error`, even if a vehicle moved at the same
observation date. To measure between two sensors, choose a common observer.

```cpp
const auto left = firstSensor.position(aircraft);
const auto right = secondSensor.position(aircraft);
const auto separation = left.distance(right);
```

See [route geometry](docs/navigation.md) for signed offsets, rhumb lines,
intercepts and turns. See [gravity and air properties](docs/fields.md)
for local acceleration and the standard atmosphere.

## Station Motion

A datum conversion expresses a position in another frame at the observation date.
Station propagation uses a constant velocity to predict motion to another date in the same
Earth-fixed frame. For example, at the equator on the prime meridian, east is +Y and north is +Z.

```cpp
#include <coordinates.h>

using namespace coordinates;
using namespace units::literals;

PositionECEF<datums::ITRS2014> station(6378137.0_m, 0.0_m, 0.0_m, 2020.0_yr);
const auto year = units::time::julian_years<>(1.0);
const HorizontalVelocity drift{0.020_m / year, -0.010_m / year};
const auto delta = station.displacement(drift, 2022.0_yr); // +40 mm Y, -20 mm Z
const auto next = station.propagated(drift, 2022.0_yr);    // New 2022 position
station.propagate(drift, 2022.0_yr);                      // Update position and date
```

Choose the [member](docs/API-form-policy.md#changes-copies-and-updates) for the result you need.
The displacement carries the starting frame and date. Computing it directly retains
motion too small to survive subtraction of Earth-sized coordinates. Adding a
displacement with `+=` leaves the date alone. `propagate` updates it as well.

The `years<>` dates label decimal epochs. A difference of one means one Julian year
(365.25 days). All three operations rotate `HorizontalVelocity` into ECEF once at the
starting position. The result keeps the position's frame and length units. For a rate in
millimetres per Julian year, pass `2.0_mm / year` as a component of `VelocityVector` or
`HorizontalVelocity`. The duration `1_yr` is 365 days. Use an ellipsoid-backed datum like
`datums::ITRS2014` for operations that need local east and north.

- `fitHorizontalVelocity(history, minSpan)` uses pairs of observations at least `minSpan`
  apart. Supply a Julian-year span and finite ECEF positions in increasing date order.
  An optional third argument supplies a baseline ECEF velocity. The fit reports the
  remaining east and north rates and the position scatter in metres.
- `interpolateHorizontalVelocity(station, samples, options)` estimates local east and north
  rates from `HorizontalSample` values. `HorizontalInterpolation` controls the search radius,
  distance scale and Huber threshold. Distances are straight ECEF chords.

Both estimators return `std::nullopt` for invalid inputs or insufficient data.

### Prediction from a velocity model

`position.predictMotion(from, to, model)` works on a geodetic or ECEF point with two
dates. The explicit start date labels the supplied components, even when the point
has a default epoch. The result contains the new `position` in the original frame
and units, total `east`, `north` and `up` displacements in metres along the starting
axes, and the model's `estimate`.

```cpp
#include <coordinates.h>
#include <chrono>

using namespace coordinates;
using namespace units::literals;

struct UniformDrift
{
    using datum_type = datums::ITRS2014;
    using Site = PositionECEF<datum_type>;
    struct Estimate { VelocityVector<Site::reference_frame> velocity; };

    Estimate operator()(const Site& site, units::time::years<>) const
    {
        const units::time::julian_years<> year(1.0);
        return {HorizontalVelocity{20_mm / year, -10_mm / year}.at(site)};
    }
};

const PositionGeodetic<datums::ITRS2014> site(42.36_deg, -71.06_deg, 10_m);
const auto from = std::chrono::year{2020} / 1 / 1;
const auto to = std::chrono::year{2025} / 1 / 1;
const auto prediction = site.predictMotion(from, to, UniformDrift{});
```

This example uses a synthetic rate. The core library ships without a regional velocity
field. A model receives the starting ECEF point in its own datum and the target epoch.
Its `velocity` must be a speed vector on those same ECEF axes. The library samples it
once and transforms the two endpoints at their respective dates. Models can return
diagnostics alongside the velocity and report missing coverage by throwing an exception.

Use two calendar dates for elapsed days divided by 365.25, or two decimal epochs
such as `2020.0_yr` and `2025.0_yr` for exactly five Julian years. Calendar dates
use each year's actual length to label the frame epochs. Invalid dates and nonfinite
inputs throw `std::invalid_argument`.

The [station motion example](examples/stationMotion.cpp) contains two synthetic station
histories and just one position at a third site. It fits both histories, interpolates a
velocity for the third site and checks its three-year displacement of 48 mm east and
12 mm south. With examples and tests enabled, run it from your configured build folder.

```sh
cmake --build . --target stationMotion --config Release
ctest -C Release -R examples.stationMotion -V
```

## Interpolate a geographic grid

Use `QuadraticGrid` for regular latitude and longitude grids whose model calls
for biquadratic interpolation. Give the southwest node, the north and east
increments, then the row and column counts. Keep the samples in your own
storage. This synthetic example evaluates a grid of angular corrections.

```cpp
#include <shiftGrid.h>

using namespace units::literals;
constexpr coordinates::QuadraticGrid grid{40_deg, -80_deg, 0.5_deg, 0.25_deg, 5, 7};
constexpr auto correction = grid.interpolate(40.75_deg, -79.375_deg,
    [](std::size_t row, std::size_t column) {
        return units::angle::arcseconds<>(10.0 * row + column);
    });
static_assert(correction.raw() == 17.5);
```

The callback reads nine nodes, west to east and then south to north. It must
reject missing samples. Half steps select the northern or eastern node.
At the edges the window stays inside the grid. Out-of-range queries throw
`std::out_of_range`. Use the grid's longitude convention. There is no automatic
wrapping. Interpolation alone does not select a datum, epoch or adjustment.

## Compare a survey with a later observation

Use `SurveyPoint` to confirm the **coordinate epoch** of each position. A rover used
in 2018 can report coordinates already expressed at 2010.00. Enter 2010.00 in that
case. Confirm the realization, height reference, control adjustment and identity of the
mark from the survey records first. Here both readings use NAD83(2011).

```cpp
#include <coordinates.h>

using namespace coordinates;
using namespace units::literals;

using Site = PositionECEF<datums::NAD83>;
const SurveyPoint first{Site(1135664.80865576_m, -4792046.11915742_m, 4039585.55948962_m), 2010_yr};
const SurveyPoint repeat{Site(1135664.80381959_m, -4792046.11530900_m, 4039585.55013378_m), 2010_yr};

const auto difference = reconcile(first, repeat);
const auto horizontal = difference.horizontal();  // about 5.617 mm
```

These [NOAA GVX point coordinates](https://geodesy.noaa.gov/data/formats/GVX/sample_gvx.xml)
come from V15 and V16 on the same setup. The gap measures repeatability. A common
control error could affect both. `expected` uses the second point's frame, units and
epoch. `east`, `north` and `up` are observed minus expected in metres on the expected
point's local axes. `horizontal()` is the length in that tangent plane and `distance()`
is the three-dimensional chord. Neither chooses a survey tolerance.

For different coordinate epochs, call `reconcile(first, repeat, model)` with a
velocity model as in the motion prediction example. The reference advances once
to the observation's coordinate epoch, then changes frame. The optional `motion`
contains the prediction in the reference frame's ECEF axes, including the model
estimate. Equal epochs skip the model, including outside its coverage. Different
epochs without a model throw `std::invalid_argument`.

Use Earth-centred Cartesian coordinates or a three-dimensional geodetic position
with ellipsoidal height. Convert other heights with the appropriate model first.
Here `NAD83` means NAD83(2011). It cannot stand in for HARN or an unknown adjustment.
The explicit decimal epoch may replace the position type's default date. The library
cannot distinguish an omitted date from a date explicitly set to that same default
(1997.0 for this datum). A conflicting non-default date throws `std::invalid_argument`.

For a known single-base survey, `rebase(rover, oldBase, newBase)` returns a new
survey point while preserving the measured Cartesian baseline. All three survey
points must have the same horizontal datum and epoch. Apply it only to a rover
position still tied to the original base coordinates. A network solution or a
calibrated job needs its own documented adjustment. No operation infers which
corrections a receiver or an earlier surveyor already applied.

If the export history is uncertain, keep both interpretations and seek independent
control before choosing one. Two observations can agree with one another even when
the same base error moved both. The [reconciliation tests](test/reconciliationTest.h)
show how applying the same revision twice changes the signed residual.

---

# Rotations

Orientation is a first-class concept in Coordinates, provided by a small, reusable rotation-math library
(`lib/quaternion.h`, `lib/rotation.h`) that depends only on `units`. It offers **four fully
interconvertible** representations of the same 3D rotation, each suited to a different task:

- **`Quaternion`** — the canonical internal representation (Hamilton convention, active rotation).
  Cheap to compose, free of gimbal lock, and ready for interpolation.
- **`EulerAngles`** — human-readable yaw/pitch/roll, using the intrinsic **Z-Y-X (Tait-Bryan)** convention:
  yaw about Z, then pitch about the new Y, then roll about the new X (the aerospace body-axis convention).
- **`RotationMatrix`** — a 3×3 direction-cosine matrix, applied directly to Cartesian vectors.
- **`AxisAngle`** — a unit axis and an angle about it.

Every representation converts to and from every other through the quaternion via the free functions
`toQuaternion`, `toEulerAngles`, `toRotationMatrix`, and `toAxisAngle`. All operations are
`constexpr`-capable: a rotation known at compile time is computed at compile time, and the same code runs at
run time otherwise.

### Example

```cpp
#include <quaternion.h>
#include <rotation.h>

using namespace coordinates;
using namespace units::literals;

// Build a rotation from yaw/pitch/roll (intrinsic Z-Y-X).
const EulerAngles euler(90.0_deg, 0.0_deg, 0.0_deg);   // yaw 90 deg
const Quaternion  yaw90 = toQuaternion(euler);

// Rotate a vector: body +X (forward) maps to parent +Y under a +90 deg yaw.
const std::tuple<meters<>, meters<>, meters<>> forward(1.0_m, 0.0_m, 0.0_m);
const auto rotated = yaw90.rotate(forward);            // ~ (0, 1, 0) meters

// Compose two rotations: `a * b` applies `b` first, then `a`.
const Quaternion roll45     = toQuaternion(EulerAngles(0.0_deg, 0.0_deg, 45.0_deg));
const Quaternion yawThenRoll = roll45 * yaw90;

// Inverse / identity are always available.
const Quaternion undo     = yaw90.conjugate();         // inverse for a unit quaternion
const Quaternion identity = Quaternion::identity();
```

Additional operations include `normalized`, `inverse`, `dot`, `fromTwoVectors` (shortest-arc rotation between
two directions), and `slerp` (spherical linear interpolation).

---

---

# Body Frames and Pose

Because reference frames form a graph joined by a generic `convert<From, To>`, a *rigid body* is naturally
modeled as a frame attached to a parent frame. Coordinates provides two complementary models, both backed by
the rotation library:

- **`BodyFrame<Parent, Transform>`** — a **compile-time** rigid mounting. The offset and orientation are
  carried in the frame *type* through a `BodyTransform` policy, so the mounting is fixed and free of runtime
  cost. Convenience aliases `Offset<X, Y, Z>` (pure translation) and `Attitude<Yaw, Pitch, Roll>` (pure
  rotation) cover the common cases. Body frames **nest to arbitrary depth** and slot into the frame graph
  with no changes to the conversion dispatcher.
- **`Pose`** — a **runtime** 6-DOF rigid transform (a translation plus a `Quaternion`) for a body whose
  position and attitude vary over time, such as a moving vehicle or a slewing sensor.

### Nested body frames — a camera on a wingtip

```cpp
#include <coordinates.h>

using namespace coordinates;
using namespace coordinates::coordinateFrames;
using namespace units::literals;

using WgsDatum  = datums::WGS84_G1674;
using LocalNED  = NEDFrame<WgsDatum>;

// Aircraft body: yawed 90 deg relative to local NED, no offset.
using PlaneBody = BodyFrame<LocalNED,  Attitude<90.0_deg, 0.0_deg, 0.0_deg>>;
// Wingtip: offset from the body origin, no rotation.
using Wingtip   = BodyFrame<PlaneBody, Offset<0.5_m, 3.2_m, -0.1_m>>;
// Camera: mounted on the wingtip, bore pointing aft (yaw 180 deg).
using CameraAft = BodyFrame<Wingtip,   Attitude<180.0_deg, 0.0_deg, 0.0_deg>>;

// A point 10 m in front of the camera, expressed all the way down to local NED.
constexpr PositionXYZ<CameraAft> pCam(10_m, 0_m, 0_m);
constexpr NED pNed = pCam;
```

The destination type selects the path through the wingtip and aircraft body to NED.

### Constant evaluation

With constant inputs, `constexpr` can carry a position through fixed mounts,
look angles, NED, ENU, ellipsoidal latitude and longitude, ECEF and dated
Helmert transformations. A measured origin or a geoid grid lookup needs runtime
data. Keep the known part in a `constexpr` variable and use it in the remaining
conversion. Runtime trigonometry uses the standard library. The C++23
compile-time implementation can differ in the last digits.

### Runtime pose composition

```cpp
#include <pose.h>

using namespace coordinates;
using namespace units::literals;

// A pose maps a point from its local frame into its parent frame (rotate, then translate).
const Pose parentFromMid(CartesianTuple(10.0_m, 0.0_m, 0.0_m),
                         EulerAngles(90.0_deg, 0.0_deg, 0.0_deg));
const Pose midFromLocal (CartesianTuple(0.0_m, 5.0_m, 0.0_m),
                         EulerAngles(0.0_deg, 45.0_deg, 0.0_deg));

// Compose: `a * b` applies the inner (right-hand) transform first.
const Pose parentFromLocal = parentFromMid * midFromLocal;

const CartesianTuple local(1.0_m, 2.0_m, 3.0_m);
const CartesianTuple inParent = parentFromLocal.transformPoint(local);

// The inverse maps parent-to-local; `Pose::identity()` is the neutral element.
const Pose localFromParent = parentFromLocal.inverse();
```

---

---

# Algorithms and Helper Functions

This document describes the free functions, helper algorithms, and extension points provided by
the **Coordinates** library. These facilities operate on point types while preserving physical
meaning, reference frames, and datum context.

The emphasis is on *what problems the algorithms solve* and *how they are used*, rather than on
internal implementation details.

---

## Overview

Algorithms in Coordinates are designed to:

- Operate on points expressed in arbitrary coordinate representations
- Preserve physical meaning across conversions
- Require explicit context where ambiguity would otherwise arise
- Remain usable in performance-critical code

Where possible, algorithms are **frame-agnostic**: inputs may be expressed in different coordinate
types, and the algorithm will internally perform the necessary conversions.

---

## Distance and Separation Algorithms

### Straight-Line Distance

The most common geometric query is the straight-line (Euclidean) distance between two points.

#### Example: Distance Between Two Points

```cpp
const LLA a(42_deg, -71_deg, 23_m);
const ECEF b(6378137_m, 0_m, 0_m);

auto d = a.distance(b);
```

The points may be expressed in different representations. The algorithm converts them as needed
to compute the physical separation.

> **Note**  
> This operation computes straight-line distance through space. It does **not** compute distance
> along the Earth’s surface.

---

### Squared Distance

For performance-sensitive applications where only relative distance comparisons are required,
a squared-distance variant is typically provided.

#### Example: Squared Distance Comparison

```cpp
if (distanceSquared(a, b) < 100_m2)
{
    // within 100 meters
}
```

---

### Vertical and Horizontal Separation

Where meaningful, algorithms may expose vertical or horizontal separation between points.

These operations are useful for altitude gating, terrain clearance checks, and filtering.

---

## Observer-Relative Algorithms

Some spatial quantities are inherently observer-dependent and therefore require explicit
observer context.

### Look Angles (Azimuth, Elevation, Range)

The library provides helper facilities for computing azimuth, elevation, and range between
an observer and a target.

#### Example: Look Angles Between Points

```cpp
const LLA observer(42_deg, -71_deg, 23_m);
const LLA target(42.01_deg, -71_deg, 150_m);
const AER aer(target, observer);

auto az = aer.azimuth();
auto el = aer.elevation();
auto r  = aer.range();
```

This construction is intentionally explicit. Look angles have no meaning without an observer.

---

### Local Frame Projection

Points may be projected into a local tangent frame for relative computations.

#### Example: Projecting Into a Local ENU Frame

```cpp
const LLA observer(42_deg, -71_deg, 23_m);
const LLA target(42.01_deg, -71_deg, 150_m);
const ENU local(target, observer);

auto e = local.east();
auto n = local.north();
auto u = local.up();
```

Local frames are always defined relative to an explicit origin.

---

## Frame-Agnostic Algorithm Design

Many helper functions accept points in different frames and representations.

#### Example: Mixed-Frame Usage

```cpp
const LLA a(42_deg, -71_deg, 23_m);
const ECEF b(6378137_m, 0_m, 0_m);

const auto d = a.distance(b);
```

The algorithm performs internal conversions as required. The user does not need to manually align
representations before calling the function.

---

## Line-of-Sight Helpers

Use [visibility queries](#visibility) to check a sightline or find where a ray hits terrain.
To use a different terrain source with DTED disabled, set `-DCOORDINATES_ENABLE_LOS=ON`.

---

## Defining Custom Ellipsoids, Geoids, and Datums

Coordinates is designed to be extensible. Advanced users may define custom Earth models and integrate
them into the existing conversion framework.

Custom models are defined as *types*, not runtime configuration objects.

---

## Custom Ellipsoids

An ellipsoid defines the mathematical surface used for geodetic computations.

### Example: Custom Ellipsoid Definition

```cpp
struct MyEllipsoid {
    static constexpr auto a = meters(6'378'137.0);   // semi-major axis
    static constexpr auto f = 1.0 / 298.257223563;  // flattening
};
```

The ellipsoid parameters are compile-time constants.

---

## Custom Geoids

A geoid defines the relationship between ellipsoidal height and orthometric (mean sea level) height.

Custom geoids may be defined by providing an interface that computes height offsets as a function
of position.

The exact interface is documented in the geoid headers.

---

## Custom Datums

A datum combines:

- a reference ellipsoid,
- a horizontal reference frame,
- and a vertical reference model.

Custom datums are defined by composing these elements into a single type.

### Example: Custom Datum Composition

```cpp
struct MyDatum {
    using reference_ellipsoid = MyEllipsoid;
    using horizontal_datum    = /* custom horizontal datum */;
    using vertical_datum      = /* custom vertical datum */;
};
```

Once defined, the custom datum participates in the same conversion and algorithm infrastructure
as built-in datums.

---

## Performance Model

- Most conversions are constexpr-capable
- No hidden heap allocations
- Terrain data is cached and reused

### Example: Efficient Reuse

```cpp
ECEF ecef = p;
for (auto& t : targets) {
   ENU local(ecef, origin);
}
```

---

## Thread Safety and Concurrency

DTED sampling keeps a tile in the cache for the duration of the read. A pointer
from `DTEDTileManager::tile` is borrowed. Keep other users from evicting or
modifying that tile while you use it. Custom sources used in parallel viewsheds
must support concurrent reads. Set `LineOfSightOptions::threadCount` to 1 for a
source that requires serial access.

---

# Terrain and coverage

`Terrain` wraps one selected source. Ask for a height with latitude and longitude
in the source's frame, or pass a geodetic position in the same horizontal datum.
The position's altitude is ignored. Longitude +180° and −180° identify the same
meridian. A height of zero or a negative height is a valid reading.

```cpp
#include <coordinates.h>
using namespace units::literals;

const Terrain terrain{DTEDTiles{"test/resources"}};
const auto sample = terrain.elevation(-12.98_deg, 141.98_deg);
if (sample)
{
    const auto height = sample->height;   // Orthometric, 17 m in the test tile
}
else if (sample.error() == TerrainError::OutsideCoverage)
{
    // No tile here. Try another compatible source or leave the answer unknown.
}
```

`TerrainResult<T>` is `std::expected<T, TerrainError>`. A missing tile
(`OutsideCoverage`), a hole in a tile (`NoData`), and unreadable or inconsistent
data (`ReadFailure`) have different meanings. Invalid coordinates fail before
the source runs. A provider can also identify `Ocean`, `WrongReference` or
`ConversionUnavailable`. No value is substituted on failure.

## Supply another source

Enable the [GeoTIFF reader](docs/geotiff.md) for local elevation tiles.
For USGS seamless DEMs documented in NAD83 and NAVD88 metres, use
`Terrain{USGS3DEP{"USGS_1_n42w070_20230117.tif"}}` with the same checked
`elevation(latitude, longitude)` call. [Read the grid references](docs/geotiff.md#read-a-usgs-seamless-elevation-tile)
before using an external position. A tile can leave the NAD83 realization unspecified.

For a Copernicus DEM surface tile, select `CopernicusDEM`.

```cpp
#include <geotiffterrain.h>
const Terrain terrain{CopernicusDEM{"Copernicus_DSM_COG_30_S43_00_E147_00_DEM.tif"}};
const auto surface = terrain.elevation(-42_deg, 147_deg);
```

The result retains its EGM2008 height reference. The surface can include trees and buildings.
For the height above the WGS84 ellipsoid, pass a [local undulation grid](docs/geotiff.md#convert-between-egm2008-and-wgs84-heights).

```cpp
const geoids::EGM2008 model{"us_nga_egm08_25.tif"};
const auto height = terrain.elevation(-42_deg, 147_deg, model);
```

Use `terrain.elevation(site, model)` with a position in the grid's horizontal frame.
Pass [adjacent tiles](docs/geotiff.md#cross-a-file-boundary) together to interpolate across a seam.
An absent neighbour returns `OutsideCoverage` when its samples are needed.

Include `<terrain.h>` for the source interface. It works with DTED disabled.
Implement one const `sample` function. Select the horizontal datum, the vertical
reference and whether the data describes ground, a top surface or an unspecified
surface. This example describes a limited area with constant ellipsoidal height.

```cpp
struct FlatSite
{
    using Reading = Elevation<horizontalDatums::WGS84_G1674,
                              ellipsoids::WGS84, TerrainSurface::Ground>;
    units::meters<> height;

    TerrainResult<Reading> sample(angles::Latitude lat, angles::Longitude lon) const
    {
        if (lat.raw() < 40 || lat.raw() > 41 || lon.raw() < -76 || lon.raw() > -75)
            return std::unexpected(TerrainError::OutsideCoverage);
        return Reading{height};
    }
};

const Terrain site{FlatSite{125_m}};
const auto reading = site.elevation(40.5_deg, -75.5_deg);
```

The source owns its interpolation, validity mask and storage policy. For an
orthometric dataset use its geoid as the vertical reference. Naming a geoid
does not load a correction grid or change the reference of the input heights.

## Height above ground

Pass a clearance in the altitude slot to place a point relative to the ground.
The position reads the selected terrain once and stores the height in its own
datum. For example, a mast on a 17 m EGM96 surface has a top at 47.48 m EGM96.

```cpp
using namespace coordinates;
using namespace units::literals;
using heights::AboveGroundLevel;
const Terrain terrain{DTEDTiles{"site"}};
const PositionGeodetic<WGS84_G1674_MSL> mast(-12.98_deg, 141.98_deg, AboveGroundLevel{100_ft, terrain});
const auto clearance = terrain.heightAboveGround(mast);  // Checked result, 30.48 m

// With DTED enabled, omitting the dataset selects the default DTED directory.
const LLA gps(-12.98_deg, 141.98_deg, AboveGroundLevel{100_ft});
```

Set `DTED_ROOT_DIR` before the first default lookup. It defaults to the
working directory. A selected source takes precedence. Matching MSL
references need no geoid table. The ellipsoidal `LLA` example needs EGM96.
Zero means on the surface. Negative values place the point below it.
An unavailable elevation or height conversion throws `TerrainException`
during construction. `heightAboveGround` returns a checked result instead.
Use a dataset in the same horizontal frame and verify its surface. The
compiler rejects a known top-surface model for ground clearance. DTED
has an unspecified surface, so confirm what its elevations represent.

## Visibility

Supply an orthometric terrain source in the observer's horizontal frame. Use
`PositionGeodetic<WGS84_G1674_MSL>` for heights measured from EGM96.
If you previously placed a mean sea level height in `LLA`, change the point
type to match the measurement. `LLA` always means ellipsoidal height.
The query converts ellipsoidal heights to the terrain reference, including
the origin of an ECEF ray. The hit position uses the observer's datum.
`rayHeight` and `ground` use the terrain reference. The local EGM2008 grid
passed to `terrain.elevation` applies only to that query. `LineOfSight`
cannot use it to convert Copernicus heights.

Matching heights need no geoid table for ground clearance or flat paths.
Ellipsoid checks and ECEF rays also require the model when working in
mean sea level coordinates. A missing correction gives
`TerrainError::ConversionUnavailable` or a `TerrainException` on throwing calls.

This example uses the default build and the DTED tile in `test/resources`.
Run it from the repository root.

```cpp
#include <coordinates.h>
#include <iostream>

int main()
{
    using namespace units::literals;
    const Terrain terrain{DTEDTiles{"test/resources"}};
    const PositionGeodetic<WGS84_G1674_MSL> observer(-12.98_deg, 141.98_deg, 100_m);
    const LineOfSight los(observer, terrain);
    const auto result = los.tryTerrainIntersection(90_deg, -10_deg, 500_m);
    if (!result)
    {
        std::cerr << TerrainException(result.error()).what() << '\n';
        return 1;
    }
    if (*result)
        std::cout << (**result).range.value() << " m along the surface\n";
    else
        std::cout << "No hit in the sampled interval\n";
}
```

`tryLineOfSightTerrain(target)` also returns a checked result. Test that it
contains a decision before reading `*result` for visible or blocked. If the
target exceeds `maxRange`, an earlier obstruction can establish blockage.
An unobstructed prefix alone returns `RangeLimit`. A vertical sightline has
no intervening surface track. An ellipsoid obstruction may end a search early.

The throwing calls `observerAGL`, `terrainIntersection` and `lineOfSightTerrain`
report terrain errors with `TerrainException`. Existing static models can
continue to throw their own exceptions. A viewshed leaves unresolved pixels
gray when the base hillshade is available. The search checks samples along a
path. It can miss narrow gaps or obstructions between them.

For `saveViewshedOverlayPPM`, pass `0_deg` to use the tile's own spacing on each
axis. High-latitude DTED tiles can have fewer columns than rows. The blue marker
appears only when the observer lies on the tile.

### What blocked the view?

For a mounted observer and a target expressed as `Entity` objects, ask
for the first reason that settles the question. The observer's world pose
includes the rotation and offset of its parent mounts.

```cpp
sensor.setFieldOfView(FieldOfView(20_deg, 10_deg));  // Half-angles
const auto view = sensor.visibility(target, terrain);
if (!view)
    throw TerrainException(view.error());
if (view->status == Visibility::BlockedByTerrain) {
    const auto& point = *view->obstruction;  // In the observer's datum
    const auto range = view->slantRange;     // Optional ECEF chord
}

const auto mask = sensor.terrainMask(terrain, 1_deg);
const auto edge = sensor.terrainFootprint(terrain, 1_deg);
```

An absent field of view makes the target query omnidirectional. Otherwise
`OutsideFieldOfView` ends the query before any terrain read. With default
options, `BlockedByEllipsoid` ends it before the terrain search.
`BlockedByTerrain` includes the first obstruction found by sampling.
`Clear` means the checks completed without finding a blocker. A missing
sample or insufficient search range leaves the result unresolved.

The mask requires a field of view. It samples the centre and edges, dividing
each half-angle into equal intervals up to the requested spacing. Half-angles
must be in [0°, 90°) and spacing must be positive. Each sample reports
local `azimuth` clockwise from north, local `elevation` above the horizon
and a checked `range`. A measured hit carries the straight-line distance
to that point. A successful empty range means no sampled hit before the
ellipsoid or configured range limit. An error identifies an incomplete ray.

`terrainFootprint` follows the same grid around the boundary, visiting each corner once.
Each ray keeps its look angles. A failed `ray.hit` gives a terrain error, an empty
`*ray.hit` indicates a miss, and `(**ray.hit).position` and `(**ray.hit).slantRange`
locate a hit. Keep breaks in the outline where samples are missing or unresolved.

All three calls accept a trailing `LineOfSightOptions`. The default march
starts with 100 m steps, grows them by a factor of 1.35 up to 5 km and
bisects the first sampled crossing up to 24 times. For finer terrain,
choose an initial step smaller than the narrowest feature of interest
and set `bracketGrowth = 1` to keep it fixed. DTED interpolates between
posts with a bicubic surface. A smaller step cannot recover detail missing
from the dataset. The geometric model includes curvature by default and
applies no atmospheric refraction. For a point-to-point profile, you can also
[compare an effective Earth radius](docs/refraction.md) with the geometric result.

## DTED (Digital Terrain Elevation Data)

`DTEDTiles` indexes a directory recursively for `.dt0`, `.dt1` and `.dt2` files.
Use a compatible WGS84_G1674 / EGM96 dataset. The adapter leaves the surface
classification unspecified. Coordinates does not download the data.
The reader uses shared posts at exact tile edges. A void post invalidates an
interpolation only if the post contributes to the result.

The static `DTED::orthometricHeight` and the DTED-backed AGL datum use the
shared manager, which looks in `DTED_ROOT_DIR` or the current directory on
first use. They throw `TerrainException` for a missing sample. To query a
manager directly, use `DTEDTileManager::sample`. The legacy scalar
`DTEDTileManager::elevation` retains its documented zero outside coverage.
`NULL_TOPOGRAPHY` remains an explicit flat zero model.

## License

Coordinates is released under the MIT License.
