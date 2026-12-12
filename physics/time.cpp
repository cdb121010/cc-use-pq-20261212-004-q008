#include "physics/time.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace plate {

void Work::merge(const Work& other) {
    iterations += other.iterations;
    accepted += other.accepted;
    retries += other.retries;
    maxError = std::max(maxError, other.maxError);
    if (minStep == 0 || (other.minStep > 0 && other.minStep < minStep))
        minStep = other.minStep;
}

March::March(const Grid& mesh, const Flux& drive, Controls controls)
    : g(mesh), flux(drive), cfg(controls), r(g.cells()), p(g.cells()),
      z(g.cells()), product(g.cells()), inverse(g.cells()) {}

static double dot(const Field& a, const Field& b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.0);
}

void March::multiply(const Field& x, double half, Field& y) const {
    g.diffusion(x, y);
    for (int i = 0; i < g.cells(); ++i)
        y[i] = g.mass[i] * x[i] + half * (y[i] + flux.drain[i] * x[i]);
}

double March::condition() {
    for (int i = 0; i < g.cells(); ++i)
        z[i] = inverse[i] * r[i];
    return dot(r, z);
}

bool March::step(const Field& start, double t, double dt, Field& out, Work& work) {
    // Solve for the increment, not the absolute temperature. This avoids
    // subtracting the large stored energy twice in nearly steady regions.
    double half = dt * 0.5;
    out = start;
    flux.force(t + half, r);
    g.diffusion(start, product);
    for (int i = 0; i < g.cells(); ++i) {
        inverse[i] = 1 / (g.mass[i] + half * (g.diagonal[i] + flux.drain[i]));
        r[i] = dt * (r[i] - product[i] - flux.drain[i] * start[i]);
    }
    double initial = dot(r, r);
    if (initial == 0)
        return true;
    double target = initial * 1e-24;
    double rho = condition();
    p = z;
    for (int iter = 0; iter < cfg.iterations; ++iter) {
        ++work.iterations;
        multiply(p, half, product);
        double norm = dot(p, product);
        if (!(norm > 0) || !std::isfinite(norm))
            return false;
        double alpha = rho / norm;
        for (int i = 0; i < g.cells(); ++i) {
            out[i] += alpha * p[i];
            r[i] -= alpha * product[i];
        }
        if (dot(r, r) <= target)
            return true;
        double next = condition();
        double beta = next / rho;
        for (int i = 0; i < g.cells(); ++i)
            p[i] = z[i] + beta * p[i];
        rho = next;
    }
    return false;
}

static double estimate(const Field& full, const Field& split) {
    double error = 0;
    for (size_t i = 0; i < full.size(); ++i) {
        double diff = std::abs(full[i] - split[i]);
        if (!std::isfinite(diff))
            throw std::runtime_error("nonfinite temporal estimate");
        error = std::max(error, diff / 3);
    }
    return error;
}

Evolution March::solve(const Field& initial, double duration, const Visit& visit) {
    g.check(initial);
    Evolution run;
    run.last = initial;
    Work& work = run.work;
    Field full, midpoint, next;
    double t = 0;
    double proposal = cfg.step;
    while (t < duration) {
        if (work.accepted + work.retries >= 2000000)
            throw std::runtime_error("time step budget exceeded");
        double remaining = duration - t;
        double h = std::min(proposal, remaining);
        if (remaining - h < 1e-14 * duration)
            h = remaining;
        double half = 0.5 * h;
        bool ok = step(run.last, t, h, full, work) &&
                  step(run.last, t, half, midpoint, work) &&
                  step(midpoint, t + half, half, next, work);
        double error = ok ? estimate(full, next) : 0;
        if (!ok || error > cfg.tolerance) {
            ++work.retries;
            if (h <= cfg.floor || t + half == t)
                throw std::runtime_error(ok ? "temporal tolerance at step floor" :
                                              "linear solve at step floor");
            proposal = std::max(cfg.floor, half);
            continue;
        }

        auto first = flux.integrate(run.last, midpoint, t, half);
        auto second = flux.integrate(midpoint, next, t + half, half);
        if (!first.closes(1e-7) || !second.closes(1e-7))
            throw std::runtime_error("energy closure failure");
        if (visit) {
            visit(run.last, midpoint, t, half);
            visit(midpoint, next, t + half, half);
        }
        run.heat.add(first);
        run.heat.add(second);
        run.last.swap(next);
        ++work.accepted;
        if (work.minStep == 0 || h < work.minStep)
            work.minStep = h;
        work.maxError = std::max(work.maxError, error);
        t = h == remaining ? duration : t + h;

        double factor = error > 0 ? 0.9 * std::cbrt(cfg.tolerance / error) : 2.0;
        proposal = std::clamp(h * std::clamp(factor, 0.5, 2.0), cfg.floor, cfg.step);
    }
    return run;
}

} // namespace plate
