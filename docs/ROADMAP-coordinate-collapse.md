# Position and vector consolidation

[Integration roadmap](ROADMAP-modernization.md) · [Original design](https://github.com/nholthaus/coordinates/blob/e58011754e8e1cdf01a1ae5d4a8eccaa102d1ab3/docs/ROADMAP-coordinate-collapse.md)

**The six position types share one implementation.** A position has an origin.
A free vector changes basis without the translation applied to a position. Keep this
distinction when sharing code between them.

## Positions on integration

| Design decision | Implementation |
| --- | --- |
| Declare the public types once | [coordinates_fwd.h](../src/coordinates_fwd.h) forward-declares `Coordinate<Frame, Tuple, FrameDataType>` and defines the `PositionECEF`, `PositionGeodetic`, `PositionENU`, `PositionNED`, `PositionAER` and [`PositionXYZ`](../README.md#body-relative-positions) aliases. Their component units are configurable with a fixed `double` representation. |
| Share storage and projection | [Coordinate](../src/coordinate.h) owns the point tuple, frame data, constructors, assignment and common operations. [AxisAccessors](../src/axisAccessors.h) supplies named members such as `east()`, `bearingTo()` and `fromObserver()` for the appropriate frames. |
| Preserve local origins | An explicit anchor at latitude, longitude and altitude zero is valid. An unanchored local destination can adopt a source origin. Projection into an explicitly supplied origin and date keeps both. [Shortcuts](../src/frameAxes.h) for ENU, NED and AER require a matching datum and origin. |
| Preserve the physical reference | [ECEF](../src/coordinates_fwd.h) retains the horizontal datum. An [ellipsoid intersection](../src/intersection.h) uses this datum. Local geodetic origins also carry a vertical reference. |
| Remove the virtual base | [Point traits](../src/point.h) define `is_coordinate` and its equivalent spelling `is_point`. The separate `is_vector` concept describes free vectors. |

[Coordinate tests](../test/coordinateTest.h) cover explicit zero anchors, projection into a
different origin, alternative storage units, local tolerances and arithmetic in the left
operand's axes. Preserve these cases when changing the shared conversion path.

## Vector migration

[Issue #7](https://github.com/nholthaus/coordinates/issues/7) tracks the migration.
[Vector3](../src/vector3.h) supplies unit-aware algebra and optional Eigen interoperation.
[Vector](../src/vector.h) adds a frame, origin and observation date. The public aliases
`VecECEF`, `VecENU` and `VecNED` still select three separate classes in
[coordinates.h](../src/coordinates.h).

All three legacy families support scalar multiplication and division. ECEF
displacements returned by point subtraction carry a horizontal datum. They
support the same scaling operations as vectors constructed with a full datum.

For an ENU length vector, `Vector<ENUFrame<Datum>>::fromAER(azimuth, elevation, site)`
creates a one-metre direction at the site's origin and observation date.
The [legacy factory](../src/vectorENU.h) forwards to it. At zero elevation,
90° clockwise from north points east.

The [migration guide](vectors.md) and [tests](../test/suites/vectormigrationtest.cpp)
cover construction, component order, point differences, point offsets and frame checks.
Keep the existing names for compatibility. Legacy `vector()` returns a Cartesian tuple
in metres even for feet-backed vectors. The general vector exposes its storage unit.

Use the [legacy tests](../test/vectorTest.h) alongside the [general vector tests](../test/vectorFirstClassTest.h).
Include mixed scales, different anchors and tiny offsets at Earth-scale positions.
Check installed headers with and without Eigen.
