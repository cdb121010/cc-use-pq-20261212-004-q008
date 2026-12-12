#pragma once
#include "platen/recipe.hpp"

namespace plate {

enum class Severity { InBand, Cold, Hot, AboveCeiling };

struct Region {
    Severity severity;
    int first;
    int size = 0;
    int worst = -1;
    double departure = 0;
    double area = 0;
    double perimeter = 0;
    double centerX = 0;
    double centerY = 0;
    double integral = 0;
    bool touchesPlate = false;
};

std::string label(Severity value);
std::vector<Region> regions(const Recipe& r, const Rule& rule, const Field& data);

} // namespace plate
