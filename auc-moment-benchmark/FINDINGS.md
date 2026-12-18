# Findings

Gate results, stated honestly, in the order the spec requires them to be
evaluated. Every number here is reproducible from `analysis/`.

## Summary

| Gate | Criterion | Result |
|---|---|---|
| **G0** | Weak-form and naive extraction agree on noise-free data | **PASS** |
| **G1** | `sigma(t)` scaling determined and reproducible | **PASS** — and the proposal's formula is wrong |
| **G2** | `N_eff >= 5` with realistic TI/RI noise | **FAIL as specified**; passes with main's projected NNLS as a noise front-end (see update below) |
| **G3** | Crossover separation above ~5% vs 2DSA | **FAIL** — no crossover at any separation tested (margin inflated; see the asymmetry note) |
| **G4** | `BROAD`/`RA-fast` do not produce false clean rank gaps | **FAIL** — both produce confident false certificates |

Re-run for **band-forming (zonal)** data as well; see "Band forming" below.
There **G2 passes** — `N_eff = 14`, `R_max = 6` with absorbance optics and an
achievable noise estimator, where SV needs an unbuildable oracle. G3 and G4
still fail, and G4 fails worse. The project verdict is unchanged but the
reason moves: the obstacle is no longer noisy moments, it is that clean
moments still lose to a direct fit and still certify ranks that do not exist.

**Update — main's centring projection** (see the section of that name below).
Used as a *denoiser* — fit main's projected NNLS, keep only the TI/RI it
recovers, subtract them, then take moments — it makes **G2 pass in both
experiments and under both optics**, interference included: `N_eff = 12`
(SV) and `14` (band), matching the unbuildable oracle. Used *directly* —
centring the scans before taking moments — it does not help at all. The
catch is that the working route needs the very model fit the moment method
was meant to sidestep, and that fit already yields the `c(s)` that wins G3.

**The spec says: stop at the first failure. That is G2, and G3 and G4 confirm
it independently.** G3 is the one that settles the project: there is no
separation at which the moment route beats a `c(s)`-style fit, even when the
moment route is handed advantages the real experiment cannot give it.

Two results are worth keeping regardless of the decision: the corrected
`sigma(t)` law (G1), and the observation that the weak form annihilates RI
noise exactly (§D.1).

---

## Before the gates: two constraints that reshape the method

### B.3 The observable window is far narrower than expected, and often empty

This is the single most consequential finding and it arrives before any noise
is injected.

The window plateau must cover the support **padded by `k sigma(t)`**, because
`g*` is the true distribution blurred by diffusion, and at realistic times
`sigma(t)` is *larger than the whole a priori support interval*. Required
`k = 4` (derivation and table in PHYSICS.md §3; `k = 2` costs 5–13% truncation
bias, `k = 4` costs <1e-3).

Sizing the window to the support alone — the obvious thing to do — is a trap:
it truncates the tails of `g*`, made our measured `sigma^2` **45x too small**,
and manufactured a spurious `rpm` dependence that looked like real physics.

Usable scans out of 100, `k = 4`, single species, `f/f0 = 1.25`:

| s \ rpm | 20k | 30k | 45k | 60k |
|---|---|---|---|---|
| 2 S | 0 | 0 | 0 | 0 |
| **4 S** | **0** | **0** | **0** | **2** |
| 7 S | 0 | 0 | 12 | 13 |
| 12 S | 0 | 16 | 16 | 12 |
| 20 S | 20 | 23 | 14 | 7 |
| 30 S | 30 | 19 | 9 | 4 |

**At 4 S there is no usable scan at any rotor speed.** The boundary never gets
4 diffusion widths clear of the meniscus before it reaches the bottom.
Lengthening the run does not help (the table is unchanged at 60 000 s).
4 S / ~52 kDa is the bread-and-butter `c(s)` case, so the method is unusable
exactly where the incumbent is most used.

Consequence for this study: the spec's 4 S test set is kept and documented as
failing, and a parallel **feasible set at 15 S** (`models.feasible_test_set`)
carries Phases C–E. Everything below is the 15 S set at 40 000 rpm, where
13–18 of 100 scans are usable. That is generous to the method.

### C.2 "Mean diffusion" is a real model error, not an approximation

Each species has its own `D` and therefore its own blur width, but the Hermite
deconvolution uses one `sigma`. On `F-M2-10` the residual against a
single-`sigma` model is **6.2% median, 8.2% max** — larger than the
white-noise moment error and comparable to the absorbance-optics error. The
proposal's "mean diffusion" assumption is in direct tension with its own claim
that each species carries its own `D` on the variety `V_q`.

---

## G0 — weak form vs naive extraction — PASS

By-parts and differentiate-then-integrate agree on noise-free `F-S1` to
**4.6e-6** at `m = 0`, rising to **2.9e-4** at `m = 8` (standard 1e-3 cm
radial sampling).

The residual is the *naive* estimator's finite-difference error, not a
weak-form error. Refining the radial sampling confirms it — the gap converges
away at close to third order, while the by-parts value is essentially
unchanged:

| radial resolution | 2.0e-3 | 1.0e-3 | 5.0e-4 |
|---|---|---|---|
| max rel. difference (m = 0..8) | 4.3e-3 | 2.9e-4 | 4.0e-5 |

So the by-parts algebra in PHYSICS.md §2 is right. The gap grows with `m`
because higher moments weight the steep part of the boundary more heavily,
which is exactly where a central difference is least accurate — another way
of saying the naive route is the one that fails first.

Supporting validation:

* **A.1** The finite-volume Lamm solver agrees with Faxén to 1.5e-2 at
  t = 2000 s falling to 5.8e-3 at t = 8000 s, on a plateau of ~0.95 (i.e.
  1.5% → 0.6%). The discrepancy *decreases* as the boundary clears the
  meniscus, which is the signature of Faxén's own error, not the solver's.
* **A.2** Mass is conserved to 5e-14. Time-step refinement converges cleanly
  (4e-3 → 4e-4 → 2.7e-5 → 1.6e-6 as `cfl` halves); the production setting
  sits at 1.6e-6, four orders below the 8e-3 white-noise floor.
* **A.2 against the real solver** — see the cross-validation section below.
  UltraScan's ASTFEM and `forward/lamm.py` agree to 0.01% of plateau, and
  their moment vectors agree to 1e-7 (`m=0`) through 6.6e-4 (`m=12`),
  which is >100x below the noise-induced error at every order. The spec
  asked for 10x. **A.2 passes.**
* Scharfetter–Gummel face fluxes are used rather than upwinding. Plain upwind
  injects numerical diffusion of order `v*dr/2`, which is indistinguishable
  from real diffusion and would corrupt every second and higher moment — the
  exact failure the spec warns about.

## Cross-validation against UltraScan's own solver

The Layer-1 generator was built and run (see "How Layer 1 was built" below),
so every result here now rests on two independent solvers rather than one.
`analysis/crossvalidate.py` reproduces this.

Concentration profiles, inside the observable window:

| model | usable scans | max abs difference | relative to plateau |
|---|---|---|---|
| F-S1 | 18 | 5.0e-5 | 0.01% |
| F-M2-10 | 15 | 4.4e-5 | 0.01% |
| F-M3 | 14 | 4.5e-5 | 0.01% |

Moment vectors, which is what actually propagates:

| model | m=0 | m=4 | m=8 | m=12 |
|---|---|---|---|---|
| F-S1 | 1.0e-7 | 4.9e-5 | 2.5e-4 | 6.6e-4 |
| F-M2-10 | 7.1e-8 | 5.0e-5 | 2.6e-4 | 6.6e-4 |
| F-M3 | 6.9e-8 | 5.1e-5 | 2.6e-4 | 6.8e-4 |

Against a white-noise relative error of ~7e-2 at `m=12`, solver disagreement
is more than **100x below the noise floor at every order**.

And G1 reproduces on ASTFEM output with a completely different numerical
method — finite element with a moving grid, against the finite-volume
Scharfetter-Gummel scheme in `lamm.py`:

| | exponent of `sigma^2` | measured / vHW prefactor |
|---|---|---|
| `forward/lamm.py` | -1.073 +- 0.004 | 1.090 |
| **UltraScan ASTFEM** | **-1.071 +- 0.003** | **1.087** |
| proposal | -3 | — |

No conclusion in this document is a solver artefact.

## G1 — the `sigma(t)` scaling — PASS, and the proposal is wrong

Measured exponent of `sigma^2` vs `t`, over 18 combinations of
`s in {10,15,22} S`, `f/f0 in {1.1,1.25,1.6}`, `rpm in {30,40,50} k`:

```
  exponent  =  -1.073 +- 0.004     (sd across all 18 conditions: 0.004)
  proposal  =  -3
```

The prefactor ratio to the `s*`-transform law

```
sigma^2(t) = 2 D / ( w^4 t r_b(t)^2 ),    r_b(t) = r_m e^{s w^2 t}
```

is **1.090**, stable over the whole grid (range 1.087–1.109). The residual 9%
is the sector-dilution/Faxén correction.

The proposal's `sigma^2 = 2D/(w^4 t^3)` is wrong by a factor `t^2/r_b^2`,
i.e. **4–6 orders of magnitude** at realistic times, and has the wrong
exponent. The measured `-1.073` rather than exactly `-1` is the exponential
growth of `r_b(t)`, predicted as `-1 - 2 s w^2 t`.

**WP1's "regression across `t^-3`" deliverable must be rewritten before a
mathematician builds a Hermite inversion on top of it.** The correct law is
the one van Holde–Weischet extrapolation already relies on.

## G2 — `N_eff >= 5` under realistic noise — FAIL as specified

`N_eff` here is the largest `m` for which the **total** relative error
`sqrt(Sigma_mm + bias_m^2)/|y_m|` stays under 10%. Quoting the standard
deviation alone is how a badly biased estimator looks excellent; see the
time-mean row below.

`m_max = 14`, 400 Monte Carlo realizations:

| model | white-only | absorbance | interference, TI left in | interference, **oracle** TI removal | interference, time-mean projection |
|---|---|---|---|---|---|
| F-S1 | 12 | 5 | **-1** | 12 | **-1** |
| F-M2-15 | 12 | 3 | **-1** | 12 | — |
| F-M2-10 | 12 | 4 | **-1** | 12 | **-1** |
| F-M2-05 | 12 | 5 | **-1** | 12 | — |
| F-M3 | 11 | 3 | **-1** | 12 | — |
| F-M2+AGG | 2 | 2 | **-1** | 2 | — |

`N_eff = -1` means even `m = 0` — the total loading concentration — is wrong
by more than 10%. With interference optics and TI noise left in, the relative
error at `m = 0` is **57–77%**. The method does not fail gracefully at high
moment order; it fails at order zero.

### D.1 Where the systematics actually go

* **RI noise is annihilated exactly.** The kernel integrates to zero because
  `W Phi_m` vanishes at both ends of the window, so any additive function of
  `t` alone drops out. Verified to 5e-10 relative. This is a genuinely nice
  property of the weak form and is worth keeping.
* **TI noise is not, and this is structural.** Subtracting the time-mean of
  the scans annihilates TI exactly and the *scatter* then looks superb — the
  same 8e-4 relative sd as white-noise-only. But it also removes part of the
  signal, so the estimand shifts: measured bias is **60% at `m=0` rising to
  ~2000% at `m=14`**. The estimator is precise and wrong.

  Removing TI without biasing the estimate requires estimating `psi(r)`
  (~1300 free parameters) from the data, which is only well-determined
  against the full 2-D scan set — i.e. it requires a model fit to all
  `n_t x n_r` points. That is precisely the inverse problem the moment route
  was supposed to sidestep. **TI removal cannot be done at the moment level.**

  The `oracle` column above subtracts the true TI vector. It is not
  achievable; it is the upper bound on what any TI-removal scheme could
  deliver, and it is quoted so the decision is made against the method's best
  possible case rather than its worst.

### D.2 The covariance is nearly rank-one

Across every model and noise case, the maximum absolute off-diagonal
correlation of `Sigma` is **0.997–1.000**. The moment errors are almost
perfectly correlated, because every moment order is computed from the same
handful of scans through kernels that differ only by a smooth power of `u`.

**An SDP or projection formulation assuming i.i.d. moment errors is solving a
different problem.** This is the strongest argument for handing over `Sigma`
rather than a scalar noise level, and it is the one thing in this package a
mathematician cannot reconstruct from the proposal.

### D.4 Contamination crossover

Fraction of `y_m` contributed by a 1% w/w aggregate:

| m | 0 | 2 | 4 | 6 | 8 | 10 |
|---|---|---|---|---|---|---|
| 4 S set, 20 S aggregate (5.0x) | 1.0% | 18.6% | 83.7% | 99.1% | 100% | 100% |
| 15 S set, 37.5 S aggregate (2.5x) | 1.0% | 5.4% | 24.3% | 64.0% | 90.7% | 98.2% |

The aggregate dominates from **m = 3** (5x separation) or **m = 6** (2.5x) —
at or below the low end of the spec's expected 5–8. Correspondingly
`F-M2+AGG` has `N_eff = 2` *even with white noise only*: 1% of contaminant
destroys everything above the second moment. Real samples are not pristine,
and `R_max = 0` is not a usable analysis.

## G3 — crossover vs `c(s)`/2DSA — FAIL

Median relative error in recovered `(s1, s2)`, 12 realizations, **absorbance
optics and oracle TI removal** — the moment route's best case. The comparator
is a `c(s)`-style NNLS fit over an s-grid of Lamm solutions at fixed `f/f0`
with TI/RI eliminated analytically (spec E.1 item 2).

| delta-s/s | c(s) NNLS `s1` | `s2` | Prony-from-moments `s1` | `s2` |
|---|---|---|---|---|
| 15% | 0.06% | 0.04% | 2.48% | 1.72% |
| 10% | 0.11% | 0.09% | 2.46% | 2.81% |
| 5% | 0.31% | 0.42% | 1.58% | 3.19% |
| 3% | 0.91% | 0.94% | 1.51% | 1.56% |

**The comparator wins at every separation** — by ~40x at 15%, ~25x at 10%,
~5x at 5%, ~1.6x at 3%. The gap narrows as the problem gets harder but never
closes, and the moment route's error is roughly flat at 1.5–3% because it is
limited by the blur model and the window, not by the separation.

There is no crossover above 5%, and none at 3%. Per the spec's gate table:
*no competitive advantage.*

### The comparison is not symmetric, and the asymmetry favours the comparator

This must be stated plainly, because it is the main threat to the conclusion
above.

**The NNLS comparator commits an inverse crime.** Its basis is built from
`lamm.solve_species` — the *same solver that generated the data*. It is
therefore fitting with a forward model that is exactly correct, which no real
analysis ever has. Its 0.06–0.9% errors are a floor no instrument could
reproduce.

The moment route does not commit that crime: `estimate_moments` touches the
solver nowhere. It applies the weak form to the raw scans and deconvolves
with the analytic blur law, so its 1.5–3% error is intrinsic to the method
rather than inherited from a perfect model.

Running against that, the moment route was given two pieces of oracle
knowledge the comparator was not:

* the true `D` values, used both to place the observable window
  (`windowing.observable_window` reads `D_max` from the truth) and to set the
  deconvolution width (`_representative` reads the concentration-weighted
  mean `D`). In practice both would have to be iterated;
* exact removal of the dominant systematic (the `oracle` TI mode), and
  absorbance rather than interference optics.

So neither side is being judged fairly, and the errors run in opposite
directions. What can and cannot be concluded:

* **Not trustworthy:** the *size* of the gap. A 40x margin at 15% separation
  is certainly inflated by the comparator's perfect forward model.
* **Still supported:** the *direction*. For the comparator to lose, model
  mismatch alone would have to degrade it by 3–25x, and `c(s)`/2DSA is known
  to resolve 10–15% separations routinely on real data. Meanwhile the moment
  route's 1.5–3% is set by the blur model and window truncation — both
  measured independently in C.2 and §B.3 — so it does not improve if the
  simulator improves.

An earlier draft of this document claimed the fix was to generate the data
with UltraScan's ASTFEM instead, so the comparator would no longer be fitting
its own solver's output. **That has now been tested, and it is not the fix.**
Re-running E.1 on ASTFEM-generated scans, with the NNLS basis still built
from `lamm.py`, leaves the comparator essentially unchanged:

| delta-s/s | c(s) on lamm data | c(s) on ASTFEM data |
|---|---|---|
| 10% | 0.11% / 0.09% | 0.10% / 0.08% |
| 5% | 0.31% / 0.42% | 0.31% / 0.35% |

The reason is the cross-validation above: the two solvers agree to ~1e-5 in
concentration, far below the noise, so which one generated the data is
immaterial. Swapping generators does not relieve the inverse crime.

The crime is therefore not "the comparator's Lamm solver wrote the data". It
is that **both solvers produce idealised Lamm solutions with no physical
model error** — no rotor wobble, no temperature drift, no non-ideality or
concentration-dependent `s`, no optical distortion. A basis built from clean
Lamm solutions matches such data almost exactly, and no amount of
cross-solver work changes that.

Settling the margin therefore needs one of: real experimental data, or
simulation with deliberate physical model error injected. Until then, **G3
should be read as "no evidence of an advantage", not as a measured margin.**
Note that the moment route is *not* similarly flattered — it never fits a
forward model at all — so model error would, if anything, widen the gap
rather than close it.

Note also that the proposal's Phase-1 milestone (15%, <1% error) is met by the
comparator at **0.06%**, and missed by the moment route at 2.5%.

## G4 — false rank certificates — FAIL

Hankel singular-value spectra, moments rescaled so `s` is in units of the
support midpoint (a pure scaling; shifting to `[-1,1]` needs a binomial
transform that loses ~14 digits and manufactures spurious singular values).

Noise-free truths behave exactly as they should: `F-S1` drops to 4.7e-17 after
`sigma_1`, `F-M2-10` after `sigma_2`, `F-M3` after `sigma_3`, and the
non-atomic `F-BROAD` decays smoothly with no gap at all.

The estimated spectra do not. Largest gap ratio `sigma_k/sigma_{k+1}`, and the
`k` at which it falls — that is, the rank you would certify:

| model | true R | certified R | gap |
|---|---|---|---|
| F-S1 | 1 | **1** | 937x |
| F-M2-10 | 2 | 5 | 888x |
| F-M3 | 3 | 5 | 376x |
| **F-BROAD** | **none** | **2** | **144x** |
| **F-RA-fast** | **none** | **3** | **260x** |

Four of five are wrong. Both non-atomic distributions return a *confident*
rank certificate — `F-BROAD`'s apparent rank-2 gap (144x) is larger than the
genuinely rank-2 `F-M2-10`'s gap at `k = 2` (32x). A log-normal peak and a
rapid monomer–dimer equilibrium — the system people most want to analyse —
both certify a rank they do not have.

This is the method's worst failure mode and it is not a corner case.

---

---

# Band forming (zonal) run

The whole study re-run with the sample layered as a lamella rather than
filling the cell. Derivations in PHYSICS.md §7; everything below is
reproducible from `forward/band.py` and the same analysis scripts with
`models.band_run_geometry()`.

## The run schedule has to change first

A band pellets the moment it reaches the bottom, and every scan after that is
useless — for moments, and for the band-gated noise estimate whose whole
premise is that most radii are empty. Inheriting the SV schedule
(600–22000 s) leaves only 19 of 100 scans usable. Scheduling to the band's
transit time (300–6000 s at 40 krpm) gives:

| model | SV usable scans | band usable scans |
|---|---|---|
| F-S1 | 18 | **63** |
| F-M2-15 | 13 | **45** |
| F-M2-10 | 15 | **51** |
| F-M2-05 | 17 | **57** |
| F-M3 | 14 | **48** |
| F-BROAD | 9 | **28** |
| F-RA-fast | 4 | **12** |

3–4x more data in every case. This is the one unambiguous win.

## Cross-validation (band)

`generate --band` produces band data through `US_Astfem_RSA`, and it agrees
with `forward/lamm.py` to the same standard as SV: **0.03% of band peak**
inside the observable window, and moment vectors agreeing from 4.0e-6 (`m=0`)
to 5.9e-4 (`m=12`). The lamella initial condition matches exactly.

## G0 — does not arise

There is nothing to check. The SV gate existed because the moments are a
functional of `da/dr` and the by-parts rearrangement had to be verified.
In band mode the estimator is a direct weighted integral of the raw scan
(PHYSICS.md §7.2) — no derivative, no rearrangement. Noise-free bias runs
from 1.6e-6 at `m=0` to 2.7e-2 at `m=10`, comparable to SV's 1.1e-5 to 3.5e-2.

Band mode also removes the **lamella** blur exactly rather than approximating
it, because its shape is fixed by the band volume and known before the run
(PHYSICS.md §7.3, round-trip error 0.0). Only diffusion is left to the
Gaussian Hermite step. SV has no equivalent — its entire blur is approximated.

## G1 — blur scaling — PASS, with a different exponent

| | exponent of `sigma^2` | measured / predicted prefactor |
|---|---|---|
| SV | -1.073 +- 0.004 | 1.090 |
| **band** | **-1.175 +- 0.001** | **1.093** (lamella + diffusion law) |
| proposal | -3 | — |

Equation (11) of PHYSICS.md fits band mode with the *same* ~9% sector
correction as SV. I expected the lamella to make the exponent run visibly
from -2 to -1 across the window; it does not — early half -1.178, late half
-1.176 — because the lamella supplies only ~10% of the variance there. The
net effect is a modest steepening, not a transition. Either way the
proposal's `-3` is wrong in both modes.

## G2 — `N_eff >= 5` — **PASS**, with absorbance optics

This is the one gate band forming moves, and it moves it from fail to pass.

`N_eff` (`R_max` in brackets), 300-realization Monte Carlo, `m_max = 14`:

| model | white only | absorbance raw | **absorbance + band-gated** | interference raw | interference + band-gated | interference + oracle |
|---|---|---|---|---|---|---|
| F-S1 | 14 (6) | -1 | **14 (6)** | -1 | -1 | -1 |
| F-M2-15 | 14 (6) | -1 | **14 (6)** | -1 | -1 | -1 |
| F-M2-10 | 14 (6) | -1 | **14 (6)** | -1 | -1 | -1 |
| F-M2-05 | 14 (6) | -1 | **14 (6)** | -1 | -1 | -1 |
| F-M2-03 | 14 (6) | -1 | **14 (6)** | -1 | -1 | -1 |
| F-M3 | 14 (6) | -1 | **14 (6)** | -1 | -1 | -1 |
| F-BROAD | 11 (5) | -1 | 11 (5) | -1 | -1 | -1 |
| F-M2+AGG | 2 (0) | -1 | 2 (0) | -1 | -1 | -1 |
| F-RA-fast | 0 | -1 | 0 | -1 | -1 | -1 |

Relative error at `m = 0` under absorbance optics, before and after
band-gated removal:

| model | raw | band-gated |
|---|---|---|
| F-S1 | 0.181 | **0.0025** |
| F-M2-10 | 0.211 | **0.0031** |
| F-M3 | 0.218 | **0.0032** |

A **70x** reduction, which recovers essentially the white-noise-only result.

**`N_eff = 14`, `R_max = 6`, with an achievable estimator and a standard
detector. G2 passes in band mode.** Compare SV, where the same gate needs an
oracle that cannot be built (D.1).

(I missed this in the first pass: the initial Phase D sweep paired band-gated
removal only with interference optics and left absorbance raw, so the one
combination that works was never run. The full benchmark matrix caught it.)

### Why absorbance and not interference

Three quantities decide it. At equal optical peak a band integrates
`mu_0 = c Phi' = 0.022` against `0.5` for SV -- **23x less signal**
(PHYSICS.md §7.5). Absorbance optics carries TI ~0.02 and no RI;
interference carries TI ~0.25 and RI ~0.07 per scan. Against a 23x smaller
signal, absorbance systematics are removable and interference systematics
are not.

The band-gated estimator removes what it can see. Its TI residual is
0.017 RMS against an injected 0.25 -- a 14x reduction -- but 0.017 is still
comparable to the band's own integrated signal, so interference stays out of
reach. Under absorbance the residual falls below the white-noise floor and
the gate is met.

### The achievable estimator beats the oracle

Band-gated removal (0.13 at `m=0`, interference) is **4.5x better than exact
TI removal** (0.59). The reason is structural: the SV weak-form kernel
integrates to zero and annihilates RI exactly, and the band kernel does not
(PHYSICS.md §7.5). An oracle that removes TI perfectly still leaves RI, which
is then dominant. The band-gated estimator removes both, because in band mode
each scan has band-free radii to read RI from.

### Lamella volume is a real but bounded lever

At equal peak concentration a larger lamella carries more material, and its
extra blur is exactly deconvolvable (PHYSICS.md §7.3) rather than a cost:

| band volume | lamella width | `Phi'` | usable scans | rel. err at `m=0` (interference) |
|---|---|---|---|---|
| 0.015 mL | 0.048 cm | 0.044 | 51 | 0.13 |
| **0.030 mL** | 0.096 cm | 0.088 | 41 | **0.11** |
| 0.060 mL | 0.191 cm | 0.176 | 14 | 0.67 |
| 0.100 mL | — | — | 0 | no window |

The optimum is near 0.03 mL; beyond it the window requirement grows faster
than the signal and the observable window collapses. Not enough to rescue
interference optics.

## G3 — crossover — FAIL

Absorbance optics with band-gated removal, i.e. the achievable configuration:

| delta-s/s | c(s) NNLS `s1` | `s2` | Prony `s1` | `s2` |
|---|---|---|---|---|
| 10% | 0.12% | 0.09% | 2.91% | 0.90% |
| 5% | 0.46% | 0.27% | 5.86% | 0.94% |

This is the configuration that passes G2, so the comparison is being made
where the moment route is at its best. The comparator still wins at both
separations, and the same caveat about its inverse crime applies unchanged.
No crossover.

## G4 — false rank certificates — FAIL, and worse than SV

Largest Hankel gap and the rank it would certify:

| model | true R | SV certifies | band certifies | band gap |
|---|---|---|---|---|
| F-S1 | 1 | 1 | **1** | 477x |
| F-M2-10 | 2 | 5 | 1 | 117x |
| F-M3 | 3 | 5 | 2 | 200x |
| **F-BROAD** | **none** | 2 (144x) | **4** | **492x** |
| **F-RA-fast** | **none** | 3 (260x) | **3** | **217x** |

Four of five wrong again, and `F-BROAD` — a smooth unimodal measure with no
atomic decomposition — now returns a 492x rank-4 gap, more confident than SV's
already-false 144x. More data does not make the rank certificate safer; it
makes the wrong answer look better supported.

## Band forming: verdict

**Band forming moves G2 from fail to pass, and leaves G3 and G4 failing.**

Gained, and these are real:

* `N_eff = 14`, `R_max = 6` with absorbance optics and an **achievable**
  systematic-noise estimator. SV reaches that only with an oracle that cannot
  be built. This was the structural blocker in SV and band forming removes it.
* No derivative of the data anywhere — the integration-by-parts machinery of
  §2 is unnecessary.
* The instrument's contribution to the blur is known a priori and removed
  **exactly**; only diffusion is approximated. SV approximates all of it.
* 3–4x more usable scans, once the run is scheduled to the band's transit.

Not gained:

* 23x less integrated signal at equal optical peak, which is fundamental and
  keeps interference optics out of reach whatever the lamella volume.
* Loss of the exact RI annihilation the SV weak form provides.
* **G3 unchanged**: no separation at which the moment route beats `c(s)`,
  even in the configuration where G2 passes.
* **G4 worse**: `F-BROAD`, a smooth measure with no atomic decomposition,
  returns a 492x rank-4 gap against SV's already-false 144x. More and better
  data makes the wrong rank certificate look *better* supported, not safer.

So the project verdict is unchanged, but the reason is now sharper. The
objection is no longer "the moments are too noisy to invert" — with band
forming and absorbance optics they are not. It is that **even clean moments
do not beat a direct fit (G3), and the rank certificate is unsafe on exactly
the samples people care about (G4)**. Those are properties of the inverse
problem, not of the instrument, and no experimental redesign addresses them.

If any part of this continues, band forming is the experiment to build it on.

---

# Main's centring projection (TI/RI noise)

Evaluated against `origin/main` at the time of writing. Reproduce with
`python3 analysis/centering.py 120`; raw numbers in
`analysis/centering_results.json`.

## What main changed

`nnls_noise_t` in `utils/us_solve_sim.cpp` now subtracts the per-scan means
(RI) and then the per-radius means (TI) from the data **and from every
simulation column**, solves NNLS on that projected system, and recovers the
noise afterwards as "data mean minus mean of the fitted simulations".

Two things to be precise about:

* **It is the same estimator as before, solved differently.** The previous
  code built `small_a`, `small_b` from the same centred quantities —
  `small_b[c] = sum (data - a_bar)(A_c - L_bar_c)` — i.e. the normal
  equations of the same projected least-squares problem. Main now solves the
  projected system directly, which avoids forming the Gram matrix and
  squaring its condition number.
* **Sequential per-scan-then-per-radius centring is exactly two-way double
  centring** — the orthogonal projector onto the complement of the TI+RI
  subspace. This branch's G3 comparator (`phaseE.double_center`) already
  applied it to data and basis alike; the two agree to 4e-16. **G3 is
  therefore already a test against main's method and does not change.**

So the question for the moment method is whether the *idea* — project TI and
RI out by centring — transfers. There are two ways it could, and they behave
oppositely.

## (A) Centring the scans directly: does not help

Apply the projector to the scans, then extract moments. 120 realizations,
`m_max = 14`, total relative error at `m = 0`:

| model | SV, absorbance | SV, interference | band, absorbance | band, interference |
|---|---|---|---|---|
| F-S1 | 0.13 | 0.13 | 0.51 | 0.51 |
| F-M2-10 | 0.15 | 0.15 | 0.57 | 0.57 |
| F-M3 | 0.15 | 0.15 | 0.58 | 0.58 |

`N_eff = -1` in every cell. The diagnostic is that absorbance and
interference give **identical** errors: the projector removes the noise
*perfectly*, and everything left is deterministic signal loss.

The reason is structural. The projector is unbiased for NNLS only because it
is applied to the model as well as the data, so the fitted amplitudes do not
care that both lost their TI/RI-subspace component. A moment has no model to
project alongside it: it is a fixed linear functional of the scan, and the
TI/RI-subspace component of the *signal* — its time-mean at each radius and
its mean over each scan — is exactly where much of `mu_0` lives. Centring
discards it.

In SV the per-scan (RI) half of the projector is a no-op for moments — the
weak-form kernel already integrates to zero against any per-scan constant
(D.1) — so (A) reduces to the time-mean subtraction measured in D.1, and is
biased for the same reason. In band mode neither half is harmless, which is
why band is worse (51–58% against 13–15%).

## (B) Main's projected NNLS as a noise front-end: works

Fit main's projected NNLS on an s-grid Lamm basis, **discard the amplitudes,
keep only the TI and RI it recovers**, subtract those from the raw scans,
then run the unchanged moment pipeline. The fit range extends to the moment
windows' own 0.03 cm bottom margin (the comparator's 0.10 leaves late windows'
outer tapers, out to r = 7.17, with no TI estimate at all).

TI recovery, F-M2-10, interference optics:

| | rms error of recovered TI | vs injected TI (0.249) |
|---|---|---|
| band-gated (band mode, previous best) | 0.017 | 14x |
| **main's projection, SV and band** | **0.0008** | **300x** |

0.0008 is the white-noise floor averaged over 100 scans (0.008/sqrt(100)):
the recovery is noise-limited. Noise-free data recovers spurious noise of
~1e-6, confirming the port.

`N_eff` (total-error definition, 120 realizations):

| model | SV interf. **before** | SV interf. **after** | SV oracle | band interf. **before** (band-gated) | band interf. **after** | band white-only |
|---|---|---|---|---|---|---|
| F-S1 | -1 | **12** | 12 | -1 | **14** | 14 |
| F-M2-10 | -1 | **12** | 12 | -1 | **14** | 14 |
| F-M3 | -1 | **11** | 12 | -1 | **14** | 14 |

Absorbance optics gives the same `N_eff` in every case. Relative error at
`m = 0` falls to 8.7e-4 (SV) and 1.2e-3 (band) — the white-noise-only values.

**This makes G2 pass in both experiments and under both optics, with an
achievable estimator.** It is the largest single change to G2 in this study:
the unbuildable SV oracle is now buildable, and band mode no longer depends
on favourable optics.

### Robustness to the wrong basis

The denoiser only has to reproduce the signal's time- and scan-means, not the
right distribution, so the inverse-crime concern is much weaker here than for
G3. Tested by building the basis at f/f0 = 1.50 against a truth of 1.25:

| | SV, `N_eff` | SV, err at `m=0` | band, `N_eff` | band, err at `m=0` |
|---|---|---|---|---|
| matched f/f0 = 1.25 | 12 / 12 / 11 | 8.7e-4 | 14 / 14 / 14 | 1.2e-3 |
| mismatched f/f0 = 1.50 | 12 / 12 / 11 | 8.7e-4 | 14 / 14 / 13 | **6.5e-3** |

SV is unaffected. Band picks up a small (<1%) bias at `m = 0`. On clean data
the mismatched basis produces spurious noise of:

| | spurious TI rms | spurious RI rms |
|---|---|---|
| SV | 1.8e-5 | 2.4e-4 |
| band | 1.4e-4 | 2.1e-4 |

The spurious RI is the same size in both, but SV's weak form annihilates it
and band's kernel does not; band also carries 8x more spurious TI; and band
integrates ~23x less signal, so the same absolute error weighs more. All
three compound. (The mismatched band run's *lower* error at `m = 8` is a
coincidental partial cancellation against the pipeline's own deconvolution
bias, not an improvement.)

The data here still carry no physical model error, so this shows robustness
to a wrong `D`, not to non-ideality or optical artefacts.

## What it means for the project

* **G2: now passes**, both experiments, both optics.
* **G3: unchanged, and sharper.** The working route requires running the
  NNLS/2DSA fit first. That is the model fit the moment method was proposed
  to sidestep — and once it has been run, its amplitudes *are* the `c(s)`
  that beats the moment route at every separation tested. The moment method
  now depends on the method it is competing against.
* **G4: unchanged.** The false rank certificates are a property of clean
  moments; better denoising cannot remove them, and band-mode G4 already
  showed that cleaner data makes the false gaps more confident, not less.

**If any of this continues, use main's projected NNLS as the noise front-end.
Do not centre the scans directly before taking moments.**

## Open items

Things this prototype did **not** do, which a reader should not assume were
done:

1. **Layer 1 is built, run, and cross-validated. (Closed.)**
   `generate/generate.cpp` now compiles against real UltraScan `libus_utils`
   and `US_Astfem_RSA`, and the data it produces agrees with
   `forward/lamm.py` to >100x below the noise floor at every moment order
   (see the cross-validation section). Compiling it caught a member this file
   had invented from memory (`US_Model::compressibility`, which does not
   exist) and a speed-profile setup that left `avg_speed`, `set_speed` and
   the omega^2t values unpopulated, which made the solver emit NaNs and write
   nothing.

   Two caveats on the build, both recorded in `generate/CMakeLists.txt`:
   it builds only `libus_utils` in the no-database configuration rather than
   going through the top-level CMakeLists (which pulls in OpenGL, qwt,
   qwtplot3d and X11 for the GUI); and it was built against Ubuntu's Qt 6.4.2
   rather than the Qt 6.9 the project pins, which needs the small shim in
   `generate/qt_compat.h`. The pinned toolchain image
   (`ghcr.io/ehb54/us3-toolchain-ubuntu2404`) could not be pulled here:
   `ghcr.io` is reachable but the layer host
   `pkg-containers.githubusercontent.com` is refused by this environment's
   egress policy. Building inside that image would remove the shim.

2. **The 2DSA comparator is a stand-in**, not `us_2dsa`. It is the right
   *kind* of baseline (the `c(s)` analogue with TI/RI eliminated, recovering
   both peaks of `F-M2-10` to 0.02% on noise-free data) and it now runs
   against ASTFEM-generated data, but it is still NNLS over a Lamm basis
   rather than UltraScan's own 2DSA implementation, and it still fits data
   that carries no physical model error (see the G3 asymmetry note). Running
   the real `us_2dsa`, `us_dcdt` and `us_vhw_enhanced` on the `.auc` files
   the generator now writes is the remaining unfinished comparison.

3. **TI/RI vectors are synthetic.** They are built to have the right character
   — smooth window distortion plus narrow scratches, not white — but real
   vectors harvested from instrument runs via `US_Noise` would make the study
   materially more defensible. `noise.load_us_noise` reads them; it has not
   been exercised against a real file.
4. **`B.4`, the exact Lamm weak form**, is derived in PHYSICS.md §6 but not
   implemented as a running estimator.
5. `F-RA-fast` has only 4 usable scans, so its Phase-D numbers are thin. Its
   G4 result does not depend on that (it is a single-realization spectrum).

## How Layer 1 was built

For the record, since the environment mattered:

* The pinned toolchain image `ghcr.io/ehb54/us3-toolchain-ubuntu2404` is
  public and its manifest resolves, but its layers are served from
  `pkg-containers.githubusercontent.com`, which this environment's egress
  policy refuses (403 at CONNECT). The image could not be pulled.
* The generator was instead built against Ubuntu 24.04's Qt 6.4.2, compiling
  only `libus_utils` with `NO_DB` (the HPC profile's subset), which avoids
  the GUI dependency chain entirely.
* UltraScan targets Qt 6.9. The one incompatibility that bites under 6.4 is
  comparing the `QStringView` from `QXmlStreamReader::name()` against a
  string literal, which the utils XML readers do in ~146 places.
  `generate/qt_compat.h` supplies the missing operator and is force-included
  into the `us_utils` compilation only, so **no upstream source file was
  modified**. It compiles to nothing on Qt >= 6.5.

Reproduce with:

```
cd generate && cmake -S . -B build && cmake --build build -j
./build/generate /tmp/us3out
python3 ../analysis/crossvalidate.py /tmp/us3out
```

## What is worth keeping

If the project stops here, three things are still worth writing up:

* The corrected `sigma(t)` law, measured to 0.4% across 18 conditions.
* The exact annihilation of radially-invariant noise by any compactly
  supported weak form — useful to anyone computing moment-like functionals of
  AUC scans, independently of this inversion scheme.
* The cross-validation itself: an independent, dependency-free reference
  solver that agrees with ASTFEM to 0.01% of plateau is a useful regression
  check for UltraScan in its own right.
* The observable-window constraint of §B.3, which applies to *any* method
  that works in `s*`-space and needs unbiased high moments, and which appears
  not to be stated anywhere in the `g*(s)` literature.
