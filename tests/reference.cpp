#include "tests/check.hpp"
#include <algorithm>
#include <numeric>

using namespace plate;

namespace {

// Continuous eigenfunctions, evaluated without the finite-volume stencil.
// The second case combines insulated horizontal edges and vertical baths.
double modeError(int n, bool mixed) {
    auto r = fixture(n, n);
    auto& phase = r.stages[0];
    phase.duration = 0.05;
    Edge bath{Mode::Bath, {20, 20}, 0};
    if (mixed) {
        phase.edges[West] = bath;
        phase.edges[East] = bath;
    }
    const double pi = std::acos(-1.0);
    const double ky = mixed ? 2 * pi : pi;
    const double rate = (2 * pi * pi + ky * ky) / 5;
    auto exact = [&](int x, int y, double t) {
        double u = (x + 0.5) / n;
        double v = (y + 0.5) / n;
        double xx = mixed ? std::sin(pi * u) : std::cos(pi * u);
        return 20 + 4 * xx * std::cos(ky * v) * std::exp(-rate * t);
    };
    Grid grid(r);
    Field initial(r.size());
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            initial[r.id(x, y)] = exact(x, y, 0);
    Flux flux(grid, phase);
    r.control.step = 0.02 / n;
    March march(grid, flux, r.control);
    auto result = march.solve(initial, phase.duration);
    double worst = 0;
    double wall = 0;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            double error = std::abs(result.last[r.id(x, y)] - exact(x, y, phase.duration));
            worst = std::max(worst, error);
            if (x == 0 || y == 0 || x + 1 == n || y + 1 == n)
                wall = std::max(wall, error);
        }
    }
    near(result.heat.stored, 0, 2e-9, "integrated zero-mean mode");
    near(result.heat.defect(), 0, 1e-9, "mode closure");
    check(wall < 24.0 / (n * n), "boundary error");
    std::cout << "MODE mixed=" << mixed << " n=" << n
              << " Linf=" << worst << " wall=" << wall << '\n';
    return worst;
}

void convergence() {
    for (bool mixed : {false, true}) {
        double coarse = modeError(12, mixed);
        double middle = modeError(24, mixed);
        double fine = modeError(48, mixed);
        check(coarse / middle > 3.65 && middle / fine > 3.85, "spatial rate");
        check(fine < 0.0025, "fine spatial error");
        std::cout << "ORDER space=" << std::log2(middle / fine) << '\n';
    }
}

// A single finite volume has heat capacity 5 J/K and a conductance of
// 4 W/K to its west bath. The exact lumped response isolates time error.
double timeError(double step) {
    auto r = fixture(1, 1);
    auto& phase = r.stages[0];
    phase.duration = 1;
    phase.edges[West] = {Mode::Bath, {50, 50}, 0};
    r.control = {step, step, 1, 4};
    Press press(r);
    press.advance();
    const auto& state = press.state();
    double expected = 50 - 30 * std::exp(-0.8);
    double error = std::abs(state.temperature.front() - expected);
    near(state.heat().edge[West], 5 * (state.temperature[0] - 20), 1e-10,
         "bath energy");
    check(state.work().retries == 0, "fixed step rejected");
    std::cout << "TIME dt=" << step << " error=" << error << '\n';
    return error;
}

void temporal() {
    double coarse = timeError(0.25);
    double mid = timeError(0.125);
    double fine = timeError(0.0625);
    check(coarse / mid > 3.95 && mid / fine > 3.95, "time order");
    check(fine < 0.0007, "time error");
}

void singleCell() {
    auto r = fixture(1, 1);
    auto& p = r.stages.front();
    p.duration = 2;
    p.edges[South] = {Mode::Flux, {-3, 9}, 0};
    p.edges[North] = {Mode::Flux, {1, 1}, 0};
    p.heaters.push_back({{0, 0, 1, 1}, {0, 10}});
    p.heaters.push_back({{0, 0, 1, 1}, {-1, -1}});
    Press press(r);
    press.advance();
    const auto& state = press.state();
    auto heat = state.heat();
    near(heat.edge[South], 6, 1e-12, "ramped flux");
    near(heat.edge[North], 2, 1e-12, "constant flux");
    near(heat.edge[West], 0, 0, "insulation");
    near(heat.supply, 8, 1e-12, "overlap power");
    near(heat.stored, 16, 1e-10, "cell energy");
    near(state.temperature[0], 23.2, 1e-11, "cell rise");
}

void layeredSteady() {
    // Series resistances: film 1/8, left 0.5/2, right 0.5/8.
    // Incoming flux from a bath at 55 emerges into a bath at 20.
    auto r = fixture(12, 3);
    r.inserts.push_back({{6, 0, 12, 3}, {8, 3, 7, 20}});
    auto& phase = r.stages[0];
    phase.edges[West] = {Mode::Film, {55, 55}, 8};
    phase.edges[East] = {Mode::Bath, {20, 20}, 0};
    Grid g(r);
    Flux f(g, phase);
    March m(g, f, r.control);
    const double flow = 35.0 / (0.125 + 0.25 + 0.0625);
    Field steady(r.size());
    for (int x = 0; x < r.nx; ++x) {
        double pos = (x + 0.5) / r.nx;
        double resistance = 0.125 + std::min(0.5, pos) / 2 +
                            std::max(0.0, pos - 0.5) / 8;
        for (int y = 0; y < r.ny; ++y)
            steady[r.id(x, y)] = 55 - flow * resistance;
    }
    auto result = m.solve(steady, phase.duration);
    for (int i = 0; i < r.size(); ++i)
        near(result.last[i], steady[i], 2e-10, "two-material steady profile");
    near(result.heat.edge[West], flow * phase.duration, 1e-10, "film heat");
    near(result.heat.edge[East], -flow * phase.duration, 1e-10, "opposite heat");
    near(result.heat.stored, 0, 1e-10, "steady inventory");
    std::cout << "INTERFACE W=" << flow << " defect=" << result.heat.defect() << '\n';
}

void reciprocity() {
    auto r = fixture(7, 5);
    r.inserts.push_back({{3, 0, 6, 3}, {7, 10, 4, 60}});
    Grid grid(r);
    Field a(r.size());
    Field b(r.size());
    for (int i = 0; i < r.size(); ++i) {
        a[i] = std::sin(i * 0.7);
        b[i] = std::cos(i * 1.2);
    }
    Field da, db;
    grid.diffusion(a, da);
    grid.diffusion(b, db);
    auto product = [](const Field& x, const Field& y) {
        return std::inner_product(x.begin(), x.end(), y.begin(), 0.0);
    };
    near(product(da, b), product(db, a), 1e-11, "reciprocity");
    check(product(da, a) > 0, "dissipation");
    near(std::accumulate(da.begin(), da.end(), 0.0), 0, 1e-11, "internal balance");
    Field ones(r.size(), 1);
    grid.diffusion(ones, da);
    for (double v : da)
        near(v, 0, 0, "constant nullspace");
    Press press(r);
    press.advance();
    near(grid.stored(grid.start), grid.stored(press.state().temperature), 1e-9,
         "isolated heterogeneous inventory");
}

void symmetry() {
    for (int n : {1, 2, 13}) {
        auto a = fixture(1, n);
        auto b = fixture(n, 1);
        b.base = {1, 2, 5, 20};
        Edge e{Mode::Film, {54, 10}, 3};
        a.stages[0].edges[North] = e;
        b.stages[0].edges[East] = e;
        a.stages[0].edges[West] = {Mode::Flux, {4, -2}, 0};
        b.stages[0].edges[South] = {Mode::Flux, {4, -2}, 0};
        Press x(a), y(b);
        x.advance();
        y.advance();
        for (int i = 0; i < n; ++i)
            near(x.state().temperature[i], y.state().temperature[i], 1e-10, "rotation");
        near(x.state().heat().edge[North], y.state().heat().edge[East], 1e-10,
             "rotated film");
    }
}

void retries() {
    auto r = fixture(8, 3);
    r.stages.front().edges[West] = {Mode::Bath, {50, 50}, 0};
    r.control.step = 0.1;
    Grid g(r);
    Flux f(g, r.stages[0]);
    March m(g, f, r.control);
    double cursor = 0;
    size_t visits = 0;
    auto run = m.solve(g.start, 0.1, [&](const Field&, const Field&, double t, double dt) {
        near(cursor, t, 1e-12, "visit continuity");
        cursor += dt;
        ++visits;
    });
    check(run.work.retries > 0, "need temporal rejection");
    check(visits == 2 * run.work.accepted, "trial exposed");
    near(cursor, 0.1, 1e-12, "phase truncated");
    check(run.work.maxError <= r.control.tolerance, "accepted error");
    check(run.work.minStep < 0.1, "refinement");
    rejects([&] { Field w; f.force(-0.1, w); }, "outside");
    rejects([&] { g.stored({}); }, "extent");
    auto bad = g.start;
    bad.front() = std::nan("");
    rejects([&] { m.solve(bad, 0.1); }, "unphysical");
}

}

int main() {
    try {
        convergence();
        temporal();
        singleCell();
        layeredSteady();
        reciprocity();
        symmetry();
        retries();
        std::cout << "PASS references\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
