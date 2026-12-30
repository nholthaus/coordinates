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

## C. Remaining type checks

[Issue #24](https://github.com/nholthaus/coordinates/issues/24) covers the public
calls. The [coordinate tests](../test/coordinateTest.h) build positions directly
from named components and mix them with ordinary literals. In
`LLA(site.latitude(), site.longitude(), 100_ft)` the angles carry their meanings
into the constructor. Swapping those angles is a compile-time error. Passing
two untagged degree literals leaves their order to the caller.

[Position aliases](../src/coordinates_fwd.h) still store ordinary units.
Geodetic and AER positions with the default units both expose a tuple of two angles
and a length. The [named getters](../src/axisAccessors.h) restore different tags.
The tuple alone cannot tell a latitude from an azimuth or a height from a range.

[Issue #27](https://github.com/nholthaus/coordinates/issues/27) tracks the internal work.

1. Carry the distinction through [frame conversion](../src/frameOfReference.h)
   and [local shortcuts](../src/frameAxes.h). Compare the direct and general paths
   at the same anchor. Check distinct origins and preserve explicit zero anchors.
2. Before changing public tuple types, test `point()`, `setPoint()`, structured
   bindings and custom storage units. Preserve documented calls or provide a
   migration example. Check the effect on Cartesian rotation and body frames
   before introducing additional component tags.

For each rejected call, compile the corresponding valid expression too. A
`requires` expression alone can miss a diagnostic inside a template body.
For numerical comparisons use [unit-aware tolerances](../test/gtest_units.h).
Include metre and foot heights and mixed degree and radian inputs. Compare
against a known answer as well as a round trip.
