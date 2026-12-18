"""
Does main's TI/RI centering projection help the moment method?

What main changed (utils/us_solve_sim.cpp, nnls_noise_t / remove_noise_means):
the data vector b AND every simulation column of A have their per-scan means
(RI) and then their per-radius means (TI) subtracted, NNLS is solved on that
projected system, and the noise is recovered afterwards as "data mean minus
the mean of the fitted simulations".  The previous code reached the same
profiled least-squares estimate through the normal equations (small_a,
small_b); main solves the projected system directly.  Sequential
per-scan-then-per-radius centring is exactly two-way double centring, i.e.
the orthogonal projector onto the complement of the TI+RI subspace.

There are two distinct ways the moment pipeline could use this, tested here:

  (A) "centered":  apply the projector to the data and extract moments from
      the result.  This is what "centre the scans first" means if taken
      literally for moments.

  (B) "nnls-projected":  run main's projected NNLS purely as a DENOISER --
      fit a Lamm basis, recover TI and RI the way main does, subtract them
      from the raw scans, then extract moments.  The NNLS amplitudes are
      thrown away; only the noise estimate is kept.

Why they behave differently is the whole point.  The projector is unbiased
for NNLS only because it is applied to the model as well as the data, so the
estimand is unchanged.  A moment is a fixed linear functional of the scan,
with no model to project alongside it, so (A) changes the estimand; (B)
borrows the model from NNLS to put the signal's own means back.

Run:  python3 analysis/centering.py [n_mc]
"""
import os, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "forward"))
sys.path.insert(0, os.path.dirname(__file__))

import json

import numpy as np
from scipy.optimize import nnls

import lamm, models
from phaseD import monte_carlo, n_eff

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")


# --------------------------------------------------------------------------
# Faithful port of main's remove_noise_means
# --------------------------------------------------------------------------

def remove_noise_means(X, calc_ti=True, calc_ri=True):
    """
    Port of remove_noise_means() in main's utils/us_solve_sim.cpp.

    Per-scan means first (RI), then per-radius means of the result (TI).
    Returns (centred X, v_tilde = removed scan means, v_bar = removed
    radius means).  Equal to two-way double centring when both are on.
    """
    X = np.array(X, dtype=float, copy=True)
    v_tilde = np.zeros(X.shape[0])
    v_bar = np.zeros(X.shape[1])
    if calc_ri:
        v_tilde = X.mean(axis=1)
        X -= v_tilde[:, None]
    if calc_ti:
        v_bar = X.mean(axis=0)
        X -= v_bar[None, :]
    return X, v_tilde, v_bar


# --------------------------------------------------------------------------
# (A) direct centring
# --------------------------------------------------------------------------

def make_centered_denoiser():
    """Project TI and RI out of the scans themselves, nothing else."""
    def apply(noisy):
        return remove_noise_means(noisy)[0]
    return apply


# --------------------------------------------------------------------------
# (B) main's projected NNLS, used only to estimate the noise
# --------------------------------------------------------------------------

class ProjectedNNLS:
    """
    Main's nnls_noise_t on a fixed Lamm basis.

    Every basis column is centred exactly as the data is, and its removed
    means (L_tilde, L_bar) are kept so the noise can be recovered as main
    recovers it.  The projected basis is QR-factorised once; because the
    columns of Q lie in the range of the (symmetric, idempotent) projector,
    ||A_p x - P b|| = ||R x - Q^T P b|| up to a constant, so each
    realization costs one matrix-vector product and a 60x60 NNLS.  That is
    an exact rearrangement, not an approximation.
    """

    def __init__(self, geom, s_grid_sv, f_f0=1.25, n_cells=6000,
                 lo_pad=0.02, hi_pad=0.03):
        # hi_pad matches the moment windows' own 0.03 cm bottom margin.  The
        # comparator's 0.10 leaves the outer taper of late windows (out to
        # r = 7.17) with no TI estimate at all; 0.03 still clears the pellet,
        # and the fit is no worse for it (noise-free residual 1.2e-6).
        self.mask = ((geom.r > geom.meniscus + lo_pad)
                     & (geom.r < geom.bottom - hi_pad))
        grid = lamm.LammGrid(geom.meniscus, geom.bottom, n_cells)
        cols, Lt, Lb = [], [], []
        for s_sv in s_grid_sv:
            comp = models.species(s_sv, 1.0, f_f0=f_f0)
            c = lamm.solve_species(grid, comp["s"], comp["D"], geom.rpm,
                                   geom.times,
                                   c0=models.initial_condition(grid, geom, 1.0))
            prof = np.array([np.interp(geom.r, grid.r, c[i])
                             for i in range(c.shape[0])])[:, self.mask]
            pc, lt, lb = remove_noise_means(prof)
            cols.append(pc.ravel()); Lt.append(lt); Lb.append(lb)
        A = np.array(cols).T
        self.Q, self.R = np.linalg.qr(A)
        self.L_tilde = np.array(Lt)        # (n_s, n_scans)
        self.L_bar = np.array(Lb)          # (n_s, n_masked_radii)

    def noise(self, scans):
        """Return (ti on the full radial grid, ri per scan), as main does."""
        Xm = np.asarray(scans, float)[:, self.mask]
        Xc, a_tilde, a_bar = remove_noise_means(Xm)
        x, _ = nnls(self.R, self.Q.T @ Xc.ravel())
        ti_m = a_bar - x @ self.L_bar        # data mean less fitted-sim mean
        ri = a_tilde - x @ self.L_tilde
        ti = np.zeros(np.asarray(scans).shape[1])
        ti[self.mask] = ti_m                  # unfitted radii: no correction
        return ti, ri

    def denoiser(self):
        def apply(noisy):
            ti, ri = self.noise(noisy)
            return np.asarray(noisy, float) - ti[None, :] - ri[:, None]
        return apply


# --------------------------------------------------------------------------
# Experiment
# --------------------------------------------------------------------------

MODELS = ("F-S1", "F-M2-10", "F-M3")


def reference(datadir, mid, case):
    """N_eff and per-order error from the committed 400/300-realization runs."""
    p = os.path.join(ROOT, datadir, f"{mid}__{case}", "truth.json")
    if not os.path.exists(p):
        return None
    d = json.load(open(p))
    return d["N_eff"], d["rel_error_by_order"]


def run(n_mc=120, m_max=14):
    s0 = models.S0_FEASIBLE
    s_grid = np.linspace(s0 * 0.85, s0 * 1.35, 60)
    out = {}
    for mode, geom, datadir, ref_cases in (
        ("SV", models.RunGeometry(rpm=40000), "data",
         ("absorbance-none", "interference-none", "interference-oracle")),
        ("band", models.band_run_geometry(), "data-band",
         ("absorbance-band-gated", "interference-band-gated",
          "interference-oracle")),
    ):
        t0 = time.time()
        bases = {"matched f/f0=1.25": ProjectedNNLS(geom, s_grid, f_f0=1.25),
                 "mismatched f/f0=1.50": ProjectedNNLS(geom, s_grid, f_f0=1.50)}
        print(f"\n[{mode}] bases built in {time.time() - t0:.0f} s", flush=True)

        for mid in MODELS:
            model = models.feasible_test_set()[mid]
            clean = models.simulate(model, geom)
            for case in ref_cases:
                ref = reference(datadir, mid, case)
                if ref:
                    out[(mode, mid, case + " (committed)")] = ref
            for preset in ("absorbance", "interference"):
                trials = [("centered", make_centered_denoiser())]
                trials += [(f"nnls-projected, {k}", b.denoiser())
                           for k, b in bases.items()]
                for name, den in trials:
                    res = monte_carlo(model, geom, m_max=m_max, n_mc=n_mc,
                                      preset=preset, clean=clean,
                                      denoiser=den)
                    N, rel = n_eff(res)
                    out[(mode, mid, f"{preset}-{name}")] = (N, list(rel))
                    print(f"  {mode:4s} {mid:8s} {preset:12s} {name:34s} "
                          f"N_eff={N:3d}  m0={rel[0]:.1e}  m4={rel[4]:.1e}  "
                          f"m8={rel[8]:.1e}", flush=True)
    return out


def ti_recovery(geom, model, s_grid, f_f0, preset="interference", seed=0):
    """How well does main's projection recover the injected TI vector?"""
    import noise as nz
    clean = models.simulate(model, geom)
    gen = nz.NoiseGenerator(geom.r, len(geom.times), preset=preset, seed=seed)
    noisy, ti_true = gen.draw(clean, return_parts=True)
    b = ProjectedNNLS(geom, s_grid, f_f0=f_f0)
    ti, _ = b.noise(noisy)
    m = b.mask
    # TI is only defined up to a constant once RI is also free, so compare
    # after removing the mean of each over the fitted range
    e = (ti[m] - ti[m].mean()) - (ti_true[m] - ti_true[m].mean())
    return np.sqrt((e ** 2).mean()), np.sqrt(((ti_true[m] - ti_true[m].mean()) ** 2).mean())


if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 120
    res = run(n_mc=n)
    with open(os.path.join(HERE, "centering_results.json"), "w") as f:
        json.dump({" | ".join(k): v for k, v in res.items()}, f, indent=1)
