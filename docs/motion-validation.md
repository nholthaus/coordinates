# Choosing a motion model for a station with no history

Keep the model explicit in [predictMotion](../src/motionPrediction.h). For a station expressed in ITRF2014, assuming no motion was a poor choice in both samples. A regional model that adjusts grid velocities using earlier station histories had slightly smaller median errors than [NOAA HTDP](https://geodesy.noaa.gov/TOOLS/Htdp/Htdp.shtml). The comparison did not resolve a consistent advantage over HTDP. It does not justify a new library default.

## Same points, dates and axes

Each entry is the median / 95th percentile of horizontal error in millimetres. Both windows end on 1 July 2025. The start date is 1 July of the indicated year. Score each interval separately. Some sites occur in both.

| Start | Nominated / usable starts / paired | Stationary | HTDP 3.6.0 | Regional | Regional with local controls withheld |
| --- | --- | --- | --- | --- | --- |
| 2022 | 128 / 118 / 102 | 48.055 / 68.814 | 3.368 / 8.664 | 3.144 / 8.118 | 3.283 / 8.130 |
| 2020 | 24 / 23 / 22 | 90.202 / 93.286 | 9.063 / 12.702 | 8.252 / 12.694 | 9.048 / 12.708 |

- Start with [Nevada Geodetic Laboratory daily solutions](https://geodesy.unr.edu/PlugNPlayPortal.php) in IGS20. Transform daily XYZ to ITRF2014 at each epoch. Use the 31 days ending at each date, at least 21 usable start days and at least 21 matched calendar days. Take the starting component medians and the component medians of paired displacements. Resolve prediction minus observed displacement on the same starting east and north axes. Include all qualifying outcomes. These checks say nothing about vertical accuracy.
- Exclude the 5,952 previously used station IDs from nominations. Exclude candidates within 1 km of earlier stations and both members of nearby pairs. Check the distance again at the starting positions. Hold the test stations out of fitting and tuning. Read their endpoint displacements only after predicting. This is a retrospective test using reprocessed histories and known data availability. The reference model may have used some stations historically.
- Compare zero displacement, full HTDP 3.6.0 option 3 in ITRF2014 and a regional velocity model. The latter uses the six continental HTDP 3.2.9 velocity grids with a bounded [horizontal correction](../src/stationMotion.h) from earlier residual velocities. The 2022 starts use 2,446 controls through 2021. The 2020 starts use 1,522 through 2014. The interpolation uses a 50 km scale, a 200 km radius, a 5 km minimum distance, five iterations and a 1 mm/year cap after applying a gain of 0.4 in region 6 and 1 elsewhere. Eight and three scored sites respectively had no qualifying controls and retained the grid rate.
- Separately withhold each target's entire 2° latitude by 2° longitude cell and all controls within 50 km. Require three remaining controls within 200 km or fall back to the same grid. This sensitivity changes both geography and support requirements. The fallback counts increase to 14 of 102 and 17 of 22. No observations during the forecast interval supply corrections.

## Where the comparison is weak

The rows below use the first matching continental grid in HTDP order. Values are median / 95th percentile in millimetres over the three-year interval. All 22 five-year pairs are in region 6.

| Region | Starts / paired | HTDP | Regional | Withheld |
| --- | --- | --- | --- | --- |
| 1 | 0 / 0 | — | — | — |
| 2 | 5 / 4 | 1.555 / 3.405 | 2.774 / 4.374 | 2.371 / 4.184 |
| 3 | 6 / 2 | 3.454 / 6.113 | 3.996 / 7.100 | 4.207 / 6.540 |
| 4 | 6 / 4 | 5.589 / 8.396 | 5.048 / 6.298 | 4.497 / 6.738 |
| 5 | 21 / 17 | 4.137 / 8.617 | 3.765 / 8.387 | 3.652 / 8.692 |
| 6 | 80 / 75 | 2.986 / 8.487 | 3.058 / 8.289 | 3.129 / 8.289 |

Resampling paired 2° cells 2,000 times gives these 95% intervals for differences in error, regional minus HTDP, in millimetres. The samples cover 70 and 14 occupied cells.

| Interval | Median | 95th percentile | Median, withheld | 95th percentile, withheld |
| --- | --- | --- | --- | --- |
| Three years | −0.870 to +0.361 | −1.222 to +2.366 | −0.588 to +0.414 | −1.446 to +2.296 |
| Five years | −3.383 to +0.543 | −1.748 to +0.891 | −0.770 to +0.758 | −0.777 to +0.005 |

The regional model improved 44 of 102 three-year comparisons and worsened 58. One additional result exceeded 10 mm. With local controls withheld, only five five-year sites had enough support for a correction. Small regional groups cannot establish reliable tail behaviour. Report the fallback separately. Decline a prediction outside verified model coverage or when the input frame, epoch or continuity of the mark is unresolved. No single-site accuracy guarantee follows from these data.

This is an evaluation of a supplied model. The regional fields and station archives are separate from the library. Reproducing the exact sample requires the same frozen input tables and model vintages.
