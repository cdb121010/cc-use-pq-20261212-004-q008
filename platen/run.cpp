#include "platen/run.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace plate {

double State::time() const {
    return completed.empty() ? 0 : completed.back().seconds;
}

Work State::work() const {
    Work total;
    for (const Summary& row : completed)
        total.merge(row.work);
    return total;
}

Balance State::heat() const {
    Balance total;
    for (const Summary& row : completed)
        total.add(row.balance);
    return total;
}

namespace {

Recipe validated(Recipe r) {
    r.validate();
    return r;
}

void ensure(bool condition, const std::string& reason) {
    if (!condition)
        throw std::invalid_argument("inconsistent state: " + reason);
}

bool close(double a, double b) {
    double scale = std::max(std::abs(a), std::abs(b));
    return std::isfinite(scale) && std::abs(a - b) <= 1e-10 * (1 + scale);
}

void checkExtremes(const Recipe& r, const Extremes& e, Box box) {
    for (int cell : {e.coldCell, e.hotCell}) {
        ensure(cell >= 0 && cell < r.size() && box.contains(cell % r.nx, cell / r.nx),
               "extrema position");
    }
    ensure(e.cold >= -273.15 && e.cold <= e.mean + 1e-10 &&
           e.mean <= e.hot + 1e-10 && e.hot <= 1e6, "extrema range");
}

void compare(const Extremes& a, const Extremes& b) {
    ensure(close(a.hot, b.hot) && close(a.cold, b.cold) && close(a.mean, b.mean) &&
           a.coldCell == b.coldCell && a.hotCell == b.hotCell, "field statistics");
}

}

Press::Press(Recipe input)
    : recipe(validated(std::move(input))), grid(recipe), current(initial()) {}

State Press::initial() const {
    State s;
    s.identity = recipe.identity;
    s.temperature = grid.start;
    s.history = Inspection(recipe, grid.start).history;
    return s;
}

const Recipe& Press::plan() const {
    return recipe;
}

const State& Press::state() const {
    return current;
}

void Press::check(const State& s) const {
    ensure(s.identity == recipe.identity && !s.identity.empty(), "recipe identity");
    ensure(s.completed.size() <= recipe.stages.size(), "phase count");
    ensure(s.history.size() == recipe.rules.size(), "zone count");
    grid.check(s.temperature);
    Box whole{0, 0, recipe.nx, recipe.ny};
    double end = 0;
    double exposure = 0;
    for (size_t j = 0; j < s.completed.size(); ++j) {
        const auto& item = s.completed[j];
        const auto& phase = recipe.stages[j];
        end += phase.duration;
        if (phase.inspect)
            exposure += phase.duration;
        ensure(close(item.seconds, end), "phase timestamp");
        const auto& w = item.work;
        ensure(w.accepted > 0 && w.accepted <= 2000000 &&
               w.retries <= 2000000 - w.accepted, "step count");
        ensure(w.minStep > 0 && w.minStep <= recipe.control.step * (1 + 1e-9) &&
               w.maxError >= 0 && w.maxError <= recipe.control.tolerance, "step control");
        ensure(item.balance.absolute >= 0 && item.balance.closes(1e-6), "phase energy");
        double expected = 0;
        for (const auto& heater : phase.heaters)
            expected += phase.duration * heater.watts.at(0.5);
        ensure(std::abs(expected - item.balance.supply) <= 1e-7 *
               (1 + item.balance.absolute), "phase supply");
        ensure(item.zones.size() == recipe.rules.size(), "zone statistics count");
        checkExtremes(recipe, item.plate, whole);
        for (size_t i = 0; i < item.zones.size(); ++i) {
            checkExtremes(recipe, item.zones[i], recipe.rules[i].bounds);
            ensure(item.zones[i].hot <= s.history[i].peak, "lost peak");
        }
    }

    double slop = 1e-9 * (1 + end);
    for (size_t i = 0; i < s.history.size(); ++i) {
        const Zone& z = s.history[i];
        const Rule& rule = recipe.rules[i];
        ensure(z.streak >= 0 && z.streak <= z.longest + slop &&
               z.longest <= z.total + slop && z.total <= exposure + slop, "dwell order");
        ensure(z.peakTime >= 0 && z.peakTime <= end + slop, "peak time");
        ensure(z.peakCell >= 0 && z.peakCell < grid.cells() &&
               rule.bounds.contains(z.peakCell % grid.nx, z.peakCell / grid.nx), "peak location");
        ensure(z.worstSpread >= 0 && z.excess >= 0 && std::isfinite(z.excess) &&
               std::isfinite(z.worstSpread), "temperature exposure");
        ensure(z.peak >= sample(recipe, rule.bounds, grid.start).hot && z.peak <= 1e6,
               "initial peak");
        if (z.firstPass == -1)
            ensure(z.longest < rule.required, "missing pass");
        else
            ensure(z.firstPass + slop >= rule.required && z.firstPass <= end + slop &&
                   z.longest + slop >= rule.required, "invalid pass");
    }
    Balance total = s.heat();
    double difference = grid.change(grid.start, s.temperature);
    ensure(std::abs(difference - total.stored) <= 1e-6 * (1 + total.absolute),
           "field energy");
    if (s.completed.empty()) {
        ensure(s.temperature == grid.start, "initial field");
    } else {
        const auto& last = s.completed.back();
        compare(last.plate, sample(recipe, whole, s.temperature));
        for (size_t i = 0; i < recipe.rules.size(); ++i)
            compare(last.zones[i], sample(recipe, recipe.rules[i].bounds, s.temperature));
    }
}

void Press::restore(State saved) {
    check(saved);
    current = std::move(saved);
}

Summary Press::summarize(const Evolution& result, double stop) const {
    Summary row;
    row.seconds = stop;
    row.work = result.work;
    row.balance = result.heat;
    row.plate = sample(recipe, {0, 0, grid.nx, grid.ny}, result.last);
    for (const auto& rule : recipe.rules)
        row.zones.push_back(sample(recipe, rule.bounds, result.last));
    return row;
}

void Press::advance() {
    size_t index = current.completed.size();
    if (index == recipe.stages.size())
        throw std::logic_error("all phases already completed");
    const auto& phase = recipe.stages[index];
    Flux flux(grid, phase);
    March march(grid, flux, recipe.control);
    Inspection audit(recipe, current.temperature);
    audit.history = current.history;
    const double offset = current.time();
    auto accept = [&](const Field& a, const Field& b, double t, double dt) {
        audit.observe(a, b, offset + t, dt, phase.inspect);
    };

    Evolution result = march.solve(current.temperature, phase.duration, accept);
    if (!result.heat.closes(1e-6))
        throw std::runtime_error("phase balance outside tolerance");
    auto row = summarize(result, offset + phase.duration);
    // No public changes until every trial and every inspection has succeeded.
    current.completed.push_back(std::move(row));
    current.temperature.swap(result.last);
    current.history.swap(audit.history);
}

void Press::until(size_t target) {
    if (target < current.completed.size() || target > recipe.stages.size())
        throw std::invalid_argument("invalid stop phase");
    while (current.completed.size() < target)
        advance();
}

std::string Press::verdict() const {
    if (current.completed.size() != recipe.stages.size())
        return "PENDING";
    bool shortfall = false;
    for (size_t i = 0; i < recipe.rules.size(); ++i) {
        auto status = current.history[i].status(recipe.rules[i]);
        if (status == "OVERHEAT")
            return "OVERHEAT";
        shortfall |= status == "SHORT";
    }
    return shortfall ? "SHORT" : "PASS";
}

} // namespace plate
