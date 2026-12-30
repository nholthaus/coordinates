# Route geometry

Include `<navigation.h>` and pass geodetic positions of the same type. Work in one datum and coordinate epoch. The horizontal calculations ignore altitude. A new position keeps the starting altitude and frame data.

```cpp
const auto halfway = fractionAlongTrack(start, end, 0.5);
const auto station = alongTrackDistance(fix, start, end);
const auto offset  = crossTrackDistance(fix, start, end);
const auto foot    = pointAlongTrack(start, end, station);
```

The track follows the ellipsoid geodesic from start to end. A positive offset is right of the forward course. Stations before the start are negative and stations beyond the end exceed the leg length. A fraction must be in [0, 1]. A signed distance may extend the leg.

For a constant heading, use a rhumb line.

```cpp
const auto course = rhumbBearing(start, end);
const auto length = rhumbDistance(start, end);
const auto next   = rhumbDestination(start, course, 100_km);
```

Both paths return surface lengths tagged `ranges::Geodesic`. A rhumb length belongs to the constant-course path. Its value can exceed the shortest geodesic distance. The inverse uses the shorter longitude span, choosing east on an exact half-turn. Course is clockwise from north. The direct calculation requires a nonnegative distance and wraps longitude at the date line.

`turnRadius(100_mps, 30_deg)` returns the Euclidean radius of a coordinated level turn under standard gravity. Speed must be positive and absolute bank strictly between zero and 90°.

## Model and limits

Rhumbs use the datum ellipsoid's meridian arc and isometric latitude. Local track projection finds a perpendicular foot using the library's ellipsoidal direct and inverse solvers. The search follows the nearby branch. It rejects trial separations of πb/3 or more, where b is the semi-minor axis. Along-track distances must have magnitude below πb. The geodesic operations exclude pairs within 2° of the antipode to avoid the inverse solver's spherical fallback for Earth datums.

Invalid geometry raises `std::domain_error`. This includes pole inputs, an undefined course between coincident points, a rhumb reaching a pole and a zero-length geodesic leg. An iteration that fails to converge raises `std::runtime_error`.

The WGS84 checks in `test/suites/navigationtest.cpp` use [GeographicLib 2.5](https://github.com/geographiclib/geographiclib/tree/v2.5) [RhumbSolve](https://geographiclib.sourceforge.io/html/RhumbSolve.1.html) and [GeodSolve](https://geographiclib.sourceforge.io/html/GeodSolve.1.html) results. The oblique leg controls start at a common perpendicular foot and follow independently specified initial azimuths and signed distances.
