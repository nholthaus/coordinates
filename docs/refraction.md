# Effective Earth radius for a terrain sightline

For two known positions, compare the geometric result with a constant-refraction assumption. Use the same `LineOfSight` and terrain dataset for both queries.

```cpp
const LineOfSight view(observer, terrain);
const auto geometric = view.visibility(target);
const auto refracted = view.visibility(target, EarthRadiusFactor{4.0 / 3.0});

if (!refracted)
    throw TerrainException(refracted.error());
if (refracted->status == Visibility::BlockedByTerrain) {
    const auto& point = *refracted->obstruction;
    const auto chord = refracted->slantRange;
}
```

The factor applies to this call only. A factor of one preserves the ordinary geometric result. With default options that uses the exact ECEF chord for the ellipsoid test and the existing parabolic terrain profile. A larger factor extends the modeled horizon. A smaller positive factor shortens it. Choose the factor for your conditions. The example value is an assumption.

## What changes

The [ITU-R equivalent Earth radius method](https://www.itu.int/dms_pubrec/itu-r/rec/p/R-REC-P.526-16-202511-I%21%21PDF-E.pdf#page=5) represents mean refraction by adjusting Earth's curvature in a path profile. For a non-unity factor this implementation uses a short-path, parabolic approximation. The effective radius is `R = k a`, where `a` is the datum ellipsoid's semimajor axis. The ground track stays on the original ellipsoid.

For surface distance `D` and endpoint heights `h0` and `h1` above the ellipsoid, the modeled height at distance `s` is

```text
h(s) = h0 + (h1 - h0) s / D - s (D - s) / (2 R)
```

The opaque reference surface blocks the path when the distance exceeds `sqrt(2 R h0) + sqrt(2 R h1)`. This test is independent of sample spacing. With `preferFastEarlyOut` disabled, the search reports any sampled terrain obstruction first and still checks the effective limb before declaring the path clear. Use the model for sites at or above the reference ellipsoid. An endpoint below that surface counts as blocked on a nonvertical profile.

Terrain samples use the same modeled height, converted to the terrain's vertical reference at each sample. Choose a sampling step small enough to resolve the obstructions of interest. A gap between samples can hide a ridge. An unavailable sample, missing height conversion or incomplete search can leave the decision unresolved. A reported slant range is the straight ECEF distance to the obstruction.

The geometric path also uses ellipsoidal heights for the curved profile. At each sample, the local geoid height connects that profile to terrain elevations. In flat mode the entire profile stays in the terrain's height reference. For a ray aimed straight down, a hit directly below the observer has zero surface range. Use the slant range to measure the vertical separation.

## Numerical checks

On a synthetic WGS 84 equatorial track with both endpoints 10 m above the ellipsoid, a 24 km path over level ground is blocked geometrically and clear at `k = 4/3`. Over 20 km the midpoint height rises from 2.16 m to 4.12 m. A 3 m ridge spanning km 9 to 11 then clears the profile. With a continuous 5 m plateau the first crossing moves from 3,981.81 m to 6,132.42 m along the track.

For a separate 10 m to 40 m case at `k = 4/3`, the exact tangent arcs on a sphere of radius `R` sum to 39,124.78 m. The parabolic model predicts 39,124.84 m. The tests check both sides of that horizon. These figures test the geometry under the stated assumptions. Actual refraction depends on atmospheric conditions.

## Limits

The approximation assumes heights and distances small compared with the effective radius. It does not predict launch angles, trace curved rays through a varying atmosphere or model diffraction. Rays, field-of-view tests and terrain masks retain their geometric meaning. Nonpositive or nonfinite factors and non-unity factors combined with `useEarthCurvature = false` throw `std::invalid_argument`.
