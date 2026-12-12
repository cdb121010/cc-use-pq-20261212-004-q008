#include "physics/grid.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace plate {

Grid::Grid(const Recipe& r)
    : nx(r.nx), ny(r.ny), dx(r.width / nx), dy(r.height / ny),
      thickness(r.depth), mass(r.size()), start(r.size()),
      right(r.size()), up(r.size()), diagonal(r.size()) {
    Field kx(r.size(), r.base.kx);
    Field ky(r.size(), r.base.ky);
    std::fill(start.begin(), start.end(), r.base.initial);
    const double volume = dx * dy * thickness;
    std::fill(mass.begin(), mass.end(), volume * r.base.capacity);
    for (const auto& patch : r.inserts) {
        auto b = patch.bounds;
        for (int y = b.bottom; y < b.top; ++y) {
            for (int x = b.left; x < b.right; ++x) {
                int i = r.id(x, y);
                start[i] = patch.stock.initial;
                mass[i] = patch.stock.capacity * volume;
                kx[i] = patch.stock.kx;
                ky[i] = patch.stock.ky;
            }
        }
    }

    // Each internal face is assembled once, using the two half-cell resistances.
    auto join = [&](int i, int j, double areaOverLength, const Field& k) {
        double g = 2 * areaOverLength / (1 / k[i] + 1 / k[j]);
        diagonal[i] += g;
        diagonal[j] += g;
        return g;
    };
    double ax = dy * thickness;
    double ay = dx * thickness;
    for (int y = 0; y < ny; ++y) {
        for (int x = 0; x < nx; ++x) {
            int i = r.id(x, y);
            if (x + 1 < nx)
                right[i] = join(i, i + 1, ax / dx, kx);
            else
                perimeter.push_back({i, East, ax, 2 * kx[i] * ax / dx});
            if (x == 0)
                perimeter.push_back({i, West, ax, 2 * kx[i] * ax / dx});
            if (y + 1 < ny)
                up[i] = join(i, i + nx, ay / dy, ky);
            else
                perimeter.push_back({i, North, ay, 2 * ky[i] * ay / dy});
            if (y == 0)
                perimeter.push_back({i, South, ay, 2 * ky[i] * ay / dy});
        }
    }
}

int Grid::cells() const {
    return nx * ny;
}

void Grid::check(const Field& field) const {
    if (field.size() != mass.size())
        throw std::invalid_argument("temperature field has wrong extent");
    for (double v : field)
        if (!std::isfinite(v) || v < -273.15 || v > 1e6)
            throw std::domain_error("unphysical temperature");
}

double Grid::stored(const Field& t) const {
    check(t);
    long double energy = 0;
    for (int i = 0; i < cells(); ++i)
        energy += mass[i] * t[i];
    return static_cast<double>(energy);
}

double Grid::change(const Field& a, const Field& b) const {
    check(a);
    check(b);
    long double delta = 0;
    for (int i = 0; i < cells(); ++i)
        delta += mass[i] * (b[i] - a[i]);
    return static_cast<double>(delta);
}

void Grid::diffusion(const Field& t, Field& result) const {
    result.assign(cells(), 0);
    for (int i = 0; i < cells(); ++i) {
        if (right[i] != 0) {
            double q = right[i] * (t[i] - t[i + 1]);
            result[i] += q;
            result[i + 1] -= q;
        }
        if (up[i] != 0) {
            double q = up[i] * (t[i] - t[i + nx]);
            result[i] += q;
            result[i + nx] -= q;
        }
    }
}

} // namespace plate
