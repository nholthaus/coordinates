# Route geometry

How far off course is a fix, and where is the nearest point on the track? In this example both endpoints lie at 42° N. The fix lies south of the track.

```cpp
#include <navigation.h>
using namespace units::literals;
using Point = PositionGeodetic<datums::WGS84_G1674>;

const Point start(42_deg, -71_deg, 0_m);
const Point end(42_deg, -70_deg, 0_m);
const Point fix(41.9_deg, -70.5_deg, 0_m);

const auto [station, offset, foot] = fix.projectOntoTrack(start, end);
```

One projection gives both distances and the nearest point. For a single distance, use `fix.alongTrackDistance(start, end)` or `fix.crossTrackDistance(start, end)`.

The nearest point is 41.425 km along the geodesic. The fix is 11.228 km to its right, so its offset is positive. Stations before the start are negative and stations beyond the end exceed the leg length. For the midpoint, use `start.fractionAlongTrack(end, 0.5)`. Fractions run from 0 to 1, inclusive.

Use the same geodetic type, datum and epoch throughout. Horizontal calculations ignore altitude. A waypoint keeps the starting altitude and frame data, even at the end of the leg.

For a constant heading, use a rhumb line.

```cpp
const auto course      = start.rhumbBearingTo(end);
const auto rhumbLength = start.rhumbDistanceTo(end);
const auto next        = start.rhumbDestination(course, 12_nmi);
```

Both paths return surface lengths tagged `ranges::Geodesic`. A rhumb length belongs to the constant-course path. Its value can exceed the shortest geodesic distance. The inverse uses the shorter longitude span, choosing east on an exact half-turn. Course is clockwise from north. The direct calculation requires a nonnegative distance and wraps longitude at the date line.

## Crossings and turns

```cpp
const auto crossing = start.intersection(62_deg, end, 310_deg);
const auto hit      = fix.radialIntercept(0_deg, start, end);
const auto radius   = turnRadius(180_kts, 30_deg);
const auto arc      = start.turnArc(fix, end, radius);
```

`intersection` looks forward along both geodesics. `radialIntercept` requires the point on the forward radial to fall between the leg endpoints, inclusive. Here the northbound radial meets the leg at the same point as `foot`. Both crossings inherit altitude and frame data from `start`. Check the optional before using the result. An empty optional means there is no resolved local crossing.

`turnRadius` returns the Euclidean radius of a coordinated level turn under standard gravity. Speed must be positive and absolute bank strictly between zero and 90°. For a fly-by, `turnArc` fits a circle tangent to both legs in the azimuthal equidistant plane centered at the fix. A right turn has a positive `angle` and a left turn a negative one. The `length` is measured along that planar arc. The `entry`, `center` and `exit` positions are mapped back to the ellipsoid from the fix and retain its altitude and frame data.

For example, a 90° fly-by of radius 1 km starts 1 km before the fix and ends 1 km down the next leg. A fly-over must reach the fix first. Its subsequent path depends on the caller’s guidance policy. A straight course, a reversal or too little room on either leg gives an empty optional.

## When the distance model matters

Use `const auto result = start.inverseTo(end)` to obtain the distance and both forward bearings. The arrival bearing points along the direction of travel. For WGS 84 from (0°, 0°) to (0.5°, 179.5°), the shortest path measures 19,936,288.579 m and the bearings are 25.671873° and 154.327085°. A sphere of equatorial radius would add 22.505 km.

Ordinary paths use Vincenty's inverse. For oblate bodies with flattening up to 1/50, the [shared solver](../lib/geodesicdetail.h) handles the region around the antipode by bisecting the departure azimuth on the auxiliary sphere. It evaluates the distance and longitude integrals in [Karney (2013), equations 7 and 8](https://arxiv.org/abs/1109.4448) by Gauss–Legendre quadrature. This requires no extra library or data file. A sphere uses its own radius directly.

More than one shortest path can connect opposite points. The solver takes one branch, favouring the pole nearer the endpoint of larger absolute latitude, with a northward departure for tied equatorial antipodes. At coincident points a bearing is undefined. For a custom ellipsoid outside the supported region, check `result.usedSphericalFallback()`. If the inverse fails, the typed result uses the equatorial radius and reports this flag. The scalar helpers return the value alone.

On the WGS 84 equator from 0° to 179.9° longitude, the inverse now returns 20,003,008.422 m. The old spherical approximation returned 20,026,376.394 m. An application requiring ellipsoidal precision should reject any flagged result. `geodesicDirect` raises `std::runtime_error` if its iteration fails to converge.

## Model and limits

Rhumbs use the datum ellipsoid's meridian arc and isometric latitude. Local track projection finds a perpendicular foot using the library's ellipsoidal direct and inverse solvers. The search follows the nearby branch. It rejects trial separations of πb/3 or more, where b is the semi-minor axis. Along-track distances must have magnitude below πb. Route interpolation, track offsets and turns exclude legs within 2° of the antipode to keep a well-defined local route branch.

The crossing solver iterates on the ellipsoid. At each trial it uses the connecting geodesic to compare the two local headings. It requires both trial distances along the rays and the separation between points to be below πb/3 in magnitude. It returns an empty optional if a trial is outside that range, the crossing is nearly parallel (absolute sine below 10⁻⁵), the segment has zero length, or the search fails to converge. The 10 µm tolerance on separation and station corrections controls iteration only.

At coincident points, `rhumbDistance` gives zero and `rhumbBearing` has no defined answer. Asking for that bearing raises `std::domain_error`, as do pole inputs, a rhumb reaching a pole and a zero-length leg used for interpolation, track offsets or turns. A rhumb or perpendicular projection that fails to converge raises `std::runtime_error`.

The WGS84 checks in `test/suites/navigationtest.cpp` use [GeographicLib 2.5](https://github.com/geographiclib/geographiclib/tree/v2.5) [RhumbSolve](https://geographiclib.sourceforge.io/html/RhumbSolve.1.html) and [GeodSolve](https://geographiclib.sourceforge.io/html/GeodSolve.1.html) results. The oblique leg controls start at a common perpendicular foot and follow independently specified initial azimuths and signed distances. For crossings, GeodSolve starts from the known intersection in two directions. The tests send each resulting endpoint back along its reversed arrival bearing.
