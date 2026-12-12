#include "physics/flux.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace plate {

double Balance::net() const {
    return std::accumulate(edge.begin(), edge.end(), supply);
}

double Balance::defect() const {
    return stored - net();
}

bool Balance::closes(double tolerance) const {
    return std::isfinite(defect()) && std::isfinite(absolute) &&
           std::abs(defect()) <= tolerance * (1 + absolute);
}

void Balance::add(const Balance& b) {
    for (int i = 0; i < 4; ++i)
        edge[i] += b.edge[i];
    supply += b.supply;
    stored += b.stored;
    absolute += b.absolute;
}

Flux::Flux(const Grid& grid, const Phase& phase)
    : g(grid), duration(phase.duration), sourceA(g.cells()),
      sourceB(g.cells()), drain(g.cells()) {
    for (const auto& h : phase.heaters) {
        auto box = h.bounds;
        inputA += h.watts.from;
        inputB += h.watts.to;
        // The recipe specifies total power over the rectangle, even on refinement.
        double a = h.watts.from / box.count();
        double b = h.watts.to / box.count();
        for (int y = box.bottom; y < box.top; ++y) {
            for (int x = box.left; x < box.right; ++x) {
                sourceA[y * g.nx + x] += a;
                sourceB[y * g.nx + x] += b;
            }
        }
    }

    for (const Surface& face : g.perimeter) {
        const Edge& edge = phase.edges[face.side];
        double h = 0;
        double scale = face.area;
        switch (edge.mode) {
        case Mode::Bath:
            h = face.coupling;
            scale = h;
            break;
        case Mode::Flux:
            break;
        case Mode::Film:
            h = 1 / (1 / face.coupling + 1 / (edge.film * face.area));
            scale = h;
            break;
        }
        drain[face.cell] += h;
        loads.push_back({face.cell, face.side, h, scale, edge.drive});
    }
}

double Flux::fraction(double local) const {
    double f = local / duration;
    if (!(f >= -1e-12 && f <= 1 + 1e-12))
        throw std::out_of_range("load outside phase");
    return std::clamp(f, 0.0, 1.0);
}

void Flux::force(double local, Field& watts) const {
    double f = fraction(local);
    watts.resize(g.cells());
    for (int i = 0; i < g.cells(); ++i)
        watts[i] = sourceA[i] + (sourceB[i] - sourceA[i]) * f;
    for (const auto& load : loads)
        watts[load.cell] += load.scale * load.drive.at(f);
}

Balance Flux::integrate(const Field& a, const Field& b, double start, double dt) const {
    double middle = fraction(start + dt * 0.5);
    Balance balance;
    balance.stored = g.change(a, b);
    balance.supply = dt * Ramp{inputA, inputB}.at(middle);
    balance.absolute = std::abs(balance.supply);
    for (const auto& load : loads) {
        double mean = 0.5 * (a[load.cell] + b[load.cell]);
        double joules = dt * (load.scale * load.drive.at(middle) -
                              load.conductance * mean);
        balance.edge[load.side] += joules;
        balance.absolute += std::abs(joules);
    }
    return balance;
}

} // namespace plate
