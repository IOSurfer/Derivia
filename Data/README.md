# Reference data

## Rock compositions

compositions.json contains dimensionless modeled mass fractions derived
from the reference CSV files in [pyrolite 0.3.10](https://github.com/morganjwilliams/pyrolite)
under its [MIT license](pyrolite-LICENSE.txt). References are

- [Rudnick and Gao (2014)](https://doi.org/10.1016/B978-0-08-095975-7.00301-6)
  for UCC_RudnickGao2014 and LCC_RudnickGao2014.
- [Gale et al. (2013)](https://doi.org/10.1029/2012GC004334)
  for NMORB_Gale2013, a normal mid-ocean ridge basalt proxy.

Oxide weight percentages were split into oxygen and cation masses by
stoichiometry. FeO supplies total modeled iron. The separate Na entry in
the continental tables was excluded to avoid counting Na twice after
Na2O conversion. Trace ppm and ppb were multiplied by 1e-6 and 1e-9.
Totals before closure were 1.004134402111, 1.002444007130 and
0.994301946 respectively. Each modeled composition was divided by its
total. Missing entries remain absent. Coverage is explicit for all 73
symbols. Only 50 have data in all three reservoirs. Values describe bulk
reference mixtures and cannot establish mineral grades.

## Geomagnetic coefficients

igrf14-2025.json contains the 2025.0 main field column of the
[IAGA IGRF-14 table hosted by NOAA](https://www.ngdc.noaa.gov/IAGA/vmod/coeffs/igrf14coeffs.txt).
Rows are degree, order, g and h in nT with Schmidt semi-normalization.
There are 104 pairs, degrees 1–13. Order zero has h = 0. Secular variation
is omitted. The reference radius is 6371.2 km.

The regression values were computed with [ppigrf 2.2.0](https://github.com/IAGA-VMOD/ppigrf)
using igrf_gc for 2025-01-01 at (radius km, colatitude, east longitude)
of (6371.2, 90°, 0°) and (7000, 45°, 90°). The runtime has no Python dependency.
