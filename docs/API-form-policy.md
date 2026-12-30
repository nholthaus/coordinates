# Choosing a Coordinates interface

Start with the expression a caller would write. Prefer assignment, construction and arithmetic. If the caller needs a calculation, aim for one function call. When the example extracts components, changes their units and rebuilds an object, check whether the types already supply those choices. Keep one implementation of the calculation.

```cpp
#include <coordinates.h>
using namespace units::literals;

const LLA departure(42_deg, -71_deg, 23_m), arrival(42_deg, -70_deg, 12_m);
const ECEF earthFixed = departure;
const LLA next = departure.destination(90_deg, 1_km);
const ENU offset(arrival, departure);
const NED northEastDown = offset;
const auto chord = departure.slantRangeTo(arrival);
const auto arc = departure.geodesicDistanceTo(arrival);
const auto route = departure.inverseTo(arrival);
const auto halfway = departure.fractionAlongTrack(arrival, 0.5);
```

## Changing how a value is expressed

- Use the converting constructor or assignment for a position. Supply the destination's origin and date when they matter. The [frame graph](../src/frameOfReference.h) owns the transformation.
- For ordinary units use the destination type, for example `const feet<> height = 2_m;`. Use `to<Unit>()` when intentionally removing a quantity kind. A generic `position.to<TargetFrame>()` was proposed in the [original design](https://github.com/nholthaus/coordinates/blob/e58011754e8e1cdf01a1ae5d4a8eccaa102d1ab3/docs/API-form-policy.md). The existing constructor covers the usual case.
- Use a named member when a conversion needs the position's datum, such as `departure.geocentricLatitude()` or `departure.toEllipsoidHeight()`. Preserve a missing height correction as an error.
- A free vector rotates without translating. For a velocity, distinguish [changing axes and changing observer](../README.md#motion-and-routes).

## Making the usual path short

- Carry the frame through arithmetic. A position plus a displacement reads `start + step`. Ask for `step.east()` when a component is needed.
- A station supplies its own axes in `station.propagated(drift, epoch)`. The type of `drift` distinguishes east and north rates from an Earth-fixed velocity.
- A typed position takes the endpoint of `departure.destination(bearing, distance)`. A bearing from `bearingTo` and a distance from `geodesicDistanceTo` work directly. Supplying a slant range here is a compile-time error. Use `auto` when the arrival bearing matters too. Preserve errors and alternative outcomes on operations such as terrain visibility.

## Changes, copies and updates

For a state change, name the physical difference with a noun, the new value with a past participle and the in-place action with a verb. Offer the forms that have a distinct use. Prefer `+` and `+=` when ordinary arithmetic already says everything.

| Result | Dated station | Rigid assembly |
| --- | --- | --- |
| Translation vector in the starting axes | `station.displacement(v, epoch)` | `body.displacement(dt)` |
| Independent result, original unchanged | `station.propagated(v, epoch)` | `body.propagated(dt)` |
| Update the original, return `void` | `station.propagate(v, epoch)` | `body.propagate(dt)` |

A station advances to a decimal epoch. A body steps through a duration and updates its attitude along with its position. Its displacement describes translation alone. See [station motion](../README.md#station-motion) and [assembly motion](../README.md#motion-and-routes).

Make both queries `const` and `[[nodiscard]]`. Give each spelling one meaning on mutable and const objects. Share one implementation. Keep the older free `propagate(station, v, epoch)` as a value-returning compatibility function.

## Measuring a relationship

Use a name that identifies the physical quantity. The straight-line chord and surface arc above are both lengths, with different [quantity kinds](ROADMAP-strong-typed-kinds.md). An AER position's `range()` simply reads its stored value.

Use `departure.inverseTo(arrival)` when several results come from the same solve. Check `route.usedSphericalFallback()` when an ellipsoidal answer is essential. Let the point supply the context even for more than two arguments. Use `fix.crossTrackDistance(departure, arrival)` or `departure.gravityVector(model)`. For all three [track projection](navigation.md) results in one solve, write `const auto [along, across, foot] = fix.projectOntoTrack(departure, arrival);`.

## Reusing the frame graph

Before adding a shortcut, trace the two types to their least common ancestor in the [frame graph](../src/frameOfReference.h). For example, `const AER look = offset;` takes an ENU offset through NED to azimuth, elevation and range when the origin is shared. The [axis shortcuts](../src/frameAxes.h) use those same edges. Changing the origin, even by height alone, requires a translation through Earth-fixed axes. A mount inherits the origin of its parent.

[Equality](../src/point.h), [scalar tolerances, distances and cross products](../src/algorithm.h) need a Cartesian frame. They use the nearest common Cartesian ancestor for matching frame data. Otherwise each point reaches the root with its own origin and date. Per-axis tolerances supply their own axes.

A point dot product measures both positions from the origin of the left point's nearest Cartesian frame. Expressing the right point in ECEF leaves that origin unchanged. Swapping the operands can change the origin and the result. To use a specific origin for both orders, convert both positions to that frame first.

[Free vectors](../src/vector.h) rotate only as far as a shared mount parent when its frame data agree. Conversions between local and Earth-fixed axes apply datum rotations and scales at the observation dates and omit translations. Custom affine frames can use the difference between the transformed vector and the transformed zero. A change of observer also needs relative motion.

## Adding an operation

The five [position aliases](ROADMAP-coordinate-collapse.md) share [Coordinate](../src/coordinate.h). Put shared behavior there and frame-specific members in [AxisAccessors](../src/axisAccessors.h). When an algorithm already exists, expose it through a constrained member on the type that supplies its physical context. For example, `spin.tangentialVelocity(offset)` uses the same calculation as `tangentialVelocity(spin, offset)`. Keep independent calculations such as `turnRadius(speed, bank)` available without constructing an unrelated object.

Use the existing [vector](vectors.md), pose, entity or terrain type when it already represents the input. Keep optional readers and large datasets out of ordinary calls. Add a short usage example and test the units, frame and numeric result together.
