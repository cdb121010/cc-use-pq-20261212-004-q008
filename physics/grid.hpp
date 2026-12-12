#pragma once
#include "platen/recipe.hpp"

namespace plate {

struct Surface {
    int cell;
    int side;
    double area;
    double coupling;
};

class Grid {
public:
    int nx;
    int ny;
    double dx;
    double dy;
    double thickness;
    Field mass;
    Field start;
    Field right;
    Field up;
    Field diagonal;
    std::vector<Surface> perimeter;

    explicit Grid(const Recipe& r);
    int cells() const;
    double stored(const Field& field) const;
    double change(const Field& before, const Field& after) const;
    void diffusion(const Field& t, Field& result) const;
    void check(const Field& t) const;
};

} // namespace plate
