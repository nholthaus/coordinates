# Route geometry

Include `<navigation.h>` and pass geodetic positions of the same type. Work in one datum and coordinate epoch. The horizontal calculations ignore altitude. A new position keeps the origin’s altitude and frame data.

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

## Crossings and turns

```cpp
const auto crossing = intersection(a, 62_deg, b, 310_deg);
const auto hit      = radialIntercept(fix, 45_deg, start, end);
const auto arc      = turnArc(start, fix, end, turnRadius(100_mps, 30_deg));
```

`intersection` looks forward along both geodesics. `radialIntercept` requires the point on the forward radial to fall between the leg endpoints, inclusive. The resulting point inherits its altitude and frame data from `a` or the leg’s `start`, respectively. An empty optional means there is no resolved local crossing.

`turnRadius` returns the Euclidean radius of a coordinated level turn under standard gravity. Speed must be positive and absolute bank strictly between zero and 90°. For a fly-by, `turnArc` fits a circle tangent to both legs in the azimuthal equidistant plane centered at the fix. A right turn has a positive `angle` and a left turn a negative one. The `length` is measured along that planar arc. The `entry`, `center` and `exit` positions are mapped back to the ellipsoid from the fix and retain its altitude and frame data.

For example, a 90° fly-by of radius 1 km starts 1 km before the fix and ends 1 km down the next leg. A fly-over must reach the fix first. Its subsequent path depends on the caller’s guidance policy. A straight course, a reversal or too little room on either leg gives an empty optional.

## Model and limits

Rhumbs use the datum ellipsoid's meridian arc and isometric latitude. Local track projection finds a perpendicular foot using the library's ellipsoidal direct and inverse solvers. The search follows the nearby branch. It rejects trial separations of πb/3 or more, where b is the semi-minor axis. Along-track distances must have magnitude below πb. The geodesic operations exclude pairs within 2° of the antipode to avoid the inverse solver's spherical fallback for Earth datums.

The crossing solver iterates on the ellipsoid. At each trial it uses the connecting geodesic to compare the two local headings. It requires both trial distances along the rays and the separation between points to be below πb/3 in magnitude. It returns an empty optional if a trial is outside that range, the crossing is nearly parallel (absolute sine below 10⁻⁵), the segment has zero length, or the search fails to converge. The 10 µm tolerance on separation and station corrections controls iteration only.

Invalid geometry raises `std::domain_error`. This includes pole inputs, an undefined course between coincident points, a rhumb reaching a pole and a zero-length geodesic leg. A rhumb or perpendicular projection that fails to converge raises `std::runtime_error`.

The WGS84 checks in `test/suites/navigationtest.cpp` use [GeographicLib 2.5](https://github.com/geographiclib/geographiclib/tree/v2.5) [RhumbSolve](https://geographiclib.sourceforge.io/html/RhumbSolve.1.html) and [GeodSolve](https://geographiclib.sourceforge.io/html/GeodSolve.1.html) results. The oblique leg controls start at a common perpendicular foot and follow independently specified initial azimuths and signed distances. For crossings, GeodSolve starts from the known intersection in two directions. The tests send each resulting endpoint back along its reversed arrival bearing.
