# Strongly typed geodetic quantities

[Integration roadmap](ROADMAP-modernization.md) · [Original design](https://github.com/nholthaus/coordinates/blob/e58011754e8e1cdf01a1ae5d4a8eccaa102d1ab3/docs/ROADMAP-strong-typed-kinds.md)

**Named components distinguish quantities that share a dimension.** In 2.0.0
the geodetic and AER constructors, getters and setters use the same
[axis definitions](../src/frameAxes.h). See the [position design](ROADMAP-coordinate-collapse.md)
for the shared implementation.

## A. Public quantities

| Quantity | Contract on integration |
| --- | --- |
| [Angles](../src/angles.h) | `Latitude`, `Geocentric`, `Longitude`, `Azimuth` and `Elevation` have distinct tags. Bearings use `Azimuth`. Yaw, pitch and roll remain ordinary angles. |
| [Heights](../src/heights.h) | `heights::kind_for<Datum>` selects `Ellipsoidal` or `Orthometric`. The [vertical datum](../src/verticalDatum.h) supplies the corrections at the point's latitude and longitude. A height tag alone cannot identify a particular geoid. |
| [Distances](../src/ranges.h) | AER range, slant range and straight-line distance share `Euclidean`. Distance along the ellipsoid uses `Geodesic`. The origin height and AER range may have different storage units. |
| Cartesian components | The named axes use the coordinate's chosen length unit. The frame identifies the basis. |

The [changelog](../CHANGELOG.md) records the public quantities. The [angle](../test/anglesTest.h)
and [range tests](../test/rangesTest.h) check the actual return types.
[Above-ground height](https://github.com/nholthaus/coordinates/issues/16) uses `AboveGroundLevel{100_ft}`
or an explicit source. The [checked terrain interface](../src/terrain.h) converts the
vertical reference and returns a typed clearance or a reason it is unavailable.

## B. Conversions

[Latitude conversion](../src/latitudeConversion.h) uses the frame graph's generic
least-common-ancestor algorithm with a latitude parent relation. The geodetic and
geocentric latitude members use the datum ellipsoid. [Tests](../test/latitudeConversionTest.h)
cover reference values, identity and ellipsoid dependence.

Keep straight-line and geodesic distances as separate measurements. A distance
alone cannot recover the endpoints. For two geodetic positions use
`a.slantRangeTo(b)` or `a.geodesicDistanceTo(b)` to choose the measurement.

## C. Type checks through conversion

The [constructor and setter checks](https://github.com/nholthaus/coordinates/issues/24)
and the [frame conversion checks](https://github.com/nholthaus/coordinates/issues/27)
share one definition of each spherical frame's axes. For example,
`LLA(site.latitude(), site.longitude(), 100_ft)` compiles. Swapping those
named angles fails. A geodetic altitude cannot stand in for an AER range.

[Frame edges](../src/frameOfReference.h) interpret the stored components as
latitude, longitude and a datum-specific height, or as azimuth, elevation and
straight-line range. The [axis table](../src/frameAxes.h) reads those same
kinds and the graph's local-frame trait. Cartesian frames share one length
definition. Their basis comes from the frame and the origin, including any
parent frame of a rigid mount.

### Compatibility

`point()`, `setPoint(tuple)` and structured bindings keep their original units
and tuple types. For example, the following angles and range retain radians
and feet. Only the named getters identify what the axes represent.

```cpp
using Look = PositionAER<datums::WGS84_G1674, radians, feet>;
const LLA site(0_deg, 0_deg, 12_m);
const ENU target(3_m, 4_m, 12_m, site);
const Look look = target;
const auto [azimuth, elevation, range] = look.point();
Look copy(site);
copy.setPoint(look.point());
```

Two plain angles and a length can still describe either frame. Use the named
getters when passing individual quantities between positions. Explicitly
choosing a new origin can require translation, even when all three origin
components are zero.

### Verification

The [coordinate suite](../test/coordinateTest.h) checks both directions of
look angle, local and ellipsoidal conversions at compile time. A mounted
point crosses a dated change of Earth frame in a constant expression.
Another test converts a fixed site to ECEF at compile time and finishes
the EGM96 height conversion at runtime. The suite also compares
the local shortcut and the general conversion on a 3–4–5 triangle at three
heights, checks an offset mount yawed through 90° and projects it between
two equatorial sites. The [vertical datum tests](../test/verticalDatumTest.h)
exercise the separate lookup-backed path. An ellipsoidal height already in
the reference frame passes through unchanged.
