# Datum transform validation

[Integration roadmap](ROADMAP-modernization.md) · [Transform sources and reference results](transform-sources-audit.md#oracle-validation-completed-proj-971-offline-epsg-dataset) · [Original reproduction instructions](https://github.com/nholthaus/coordinates/blob/e58011754e8e1cdf01a1ae5d4a8eccaa102d1ab3/docs/oracle-worklist.md)

## Reference cases in the test suite

The three time-dependent comparisons now have independent PROJ results and [C++ assertions](../test/positionECEFTest.h).
These are checks at specific coordinates and epochs. They do not establish accuracy across a region.

| Conversion | Operation | Coordinate epoch | Evidence |
| --- | --- | --- | --- |
| ITRF2014 to GDA2020 | EPSG 8049 | 2030.0 | PROJ 9.7.1 near Canberra |
| ITRF2014 to ETRF2014 | EPSG 8366 | 2020.0 | PROJ 9.7.1 in Europe |
| ITRF2008 to NAD83(2011) | EPSG 7807 | 2010.0 | PROJ 9.7.1 in the continental US |

## Separate direct transformation

A direct GDA94 to GDA2020 static conformal transformation (EPSG 8048) remains optional.
The source audit compares formulas. The original worksheet contains no independent output for that row.
Before adding a direct edge, record the exact selected operation and output in metres for GDA94 ECEF
`(-4052051.7643, 4212836.2017, -2545106.0245)`. Verify that the chosen tool used the conformal
transformation without a deformation grid. Check the sign convention against the published parameters.

## Adding a check

Record the input, units, frame realization, epoch, parameters, tool version, operation and expected
output. Disable independent velocity interpolation when testing a frame tie alone. Use the external
result in a forward assertion. A round trip can conceal the same mistake in both directions.
