#pragma once
#include "physics/grid.hpp"

namespace plate {

struct Balance {
    std::array<double, 4> edge{};
    double supply = 0;
    double stored = 0;
    double absolute = 0;
    double net() const;
    double defect() const;
    void add(const Balance& b);
    bool closes(double tolerance) const;
};

struct BoundaryLoad {
    int cell;
    int side;
    double conductance;
    double scale;
    Ramp drive;
};

class Flux {
    const Grid& g;
    double duration;
    Field sourceA;
    Field sourceB;
    std::vector<BoundaryLoad> loads;
    double inputA = 0;
    double inputB = 0;

    double fraction(double local) const;
public:
    Field drain;
    Flux(const Grid& grid, const Phase& phase);
    void force(double local, Field& watts) const;
    Balance integrate(const Field& a, const Field& b, double start, double dt) const;
};

} // namespace plate
