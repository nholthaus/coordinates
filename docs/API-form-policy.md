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
const auto halfway = fractionAlongTrack(departure, arrival, 0.5);
```

## Changing how a value is expressed

- Use the converting constructor or assignment for a position. Supply the destination's origin and date when they matter. The [frame graph](../src/frameOfReference.h) owns the transformation.
- For ordinary units use the destination type, for example `const feet<> height = 2_m;`. Use `to<Unit>()` when intentionally removing a quantity kind. A generic `position.to<TargetFrame>()` was proposed in the [original design](https://github.com/nholthaus/coordinates/blob/e58011754e8e1cdf01a1ae5d4a8eccaa102d1ab3/docs/API-form-policy.md). The existing constructor covers the usual case.
- Use a named member when a conversion needs the position's datum, such as `departure.geocentricLatitude()` or `departure.toEllipsoidHeight()`. Preserve a missing height correction as an error.
- A free vector rotates without translating. For a velocity, distinguish [changing axes and changing observer](../README.md#motion-and-routes).

## Making the usual path short

- Carry the frame through arithmetic. A position plus a displacement reads `start + step`. Ask for `step.east()` when a component is needed.
- A station supplies its own axes in `propagate(station, drift, epoch)`. The type of `drift` distinguishes east and north rates from an Earth-fixed velocity.
- A typed position takes the endpoint of `departure.destination(bearing, distance)`. Use `auto` when the arrival bearing matters too. Preserve errors and alternative outcomes on operations such as terrain visibility.

## Measuring a relationship

Use a name that identifies the physical quantity. The straight-line chord and surface arc above are both lengths, with different [quantity kinds](ROADMAP-strong-typed-kinds.md). An AER position's `range()` simply reads its stored value.

Use `departure.inverseTo(arrival)` when several results come from the same solve. Check `route.usedSphericalFallback()` when an ellipsoidal answer is essential. Operations involving a third point or an explicit model read naturally as free functions such as `crossTrackDistance(fix, departure, arrival)` and `gravityVector(departure, model)`.

## Adding an operation

The five [position aliases](ROADMAP-coordinate-collapse.md) share [Coordinate](../src/coordinate.h). Put shared behavior there and frame-specific members in [AxisAccessors](../src/axisAccessors.h). Use the existing [vector](vectors.md), pose, entity or terrain type when it already represents the input. Keep optional readers and large datasets out of ordinary calls. Add a short usage example and test the units, frame and numeric result together.
