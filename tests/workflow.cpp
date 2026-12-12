#include "tests/check.hpp"
#include "inspection/regions.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>

using namespace plate;
namespace fs = std::filesystem;

namespace {
std::string root;

Recipe from(const std::string& text) {
    std::istringstream in(text);
    return parse(in);
}

const std::string tiny =
    "mesh 2 1 1 1 1\n"
    "control 0.2 0.00001 0.00001 100\n"
    "base 2 1 5 20\n"
    "zone both 0 0 2 1 21 23 1 25\n"
    "phase ramp 2 hold\n"
    "power 0 0 2 1 5 5\n"
    "end\n"
    "phase finish 2 hold\n"
    "power 0 0 2 1 5 5\n"
    "end\n";

std::string replace(std::string text, const std::string& old, const std::string& value) {
    auto pos = text.find(old);
    check(pos != std::string::npos, "bad test replacement");
    return text.replace(pos, old.size(), value);
}

void invalidInput() {
    auto bad = [&](std::string old, std::string value, std::string error) {
        rejects([&] { from(replace(tiny, old, value)); }, error);
    };
    bad("mesh", "shape", "line 1");
    bad("mesh 2", "mesh 0", "grid");
    bad("mesh 2 1", "mesh 4096 4096", "grid");
    bad("mesh 2 1", "mesh 2 -5", "grid");
    bad("2 1 5 20", "-1 1 5 20", "kx");
    bad("2 1 5 20", "2 1 0 20", "capacity");
    bad("base", "base 1 1 1 1\nbase", "duplicate");
    bad("0.2 0.00001", "0.2 0.3", "minimum");
    bad("0.2", "nan", "line");
    bad("100\n", "100 extra\n", "extra");
    bad("both", "bad,name", "name");
    bad("21 23", "24 23", "upper");
    bad("1 25", "1 22", "ceiling");
    bad("2 hold", "0 hold", "duration");
    bad("ramp", "finish", "duplicate");
    bad("2 hold", "2 HOLD", "hold or idle");
    bad("power", "edge north film 0 0 0\npower", "film");
    bad("power", "edge south flux 1 2\nedge south bath 4 5\npower", "repeated");
    bad("power", "edge front flux 0 0\npower", "unknown");
    bad("power", "edge west water 30 30\npower", "bath");
    bad("power 0", "power -1", "outside");
    bad("power 0 0", "power 2 0", "outside");
    bad("zone", "insert 0 0 2 1 4 1 2 0\ninsert 0 0 1 1 3 3 3 0\nzone", "overlap");
    rejects([&] { from(tiny.substr(0, tiny.size() - 4)); }, "unterminated");
    rejects([&] { from(tiny + "base 2 3 4 5\n"); }, "after phases");
    rejects([&] { from(""); }, "missing mesh");
    std::string windows;
    for (char c : tiny) {
        if (c == '\n')
            windows.push_back('\r');
        windows.push_back(c);
    }
    check(from(windows).identity == from(tiny).identity, "line ending");
    check(from("# comment\n" + tiny).identity != from(tiny).identity, "identity binding");
}

void dwell() {
    auto r = from(tiny);
    Press p(r);
    check(p.verdict() == "PENDING", "premature verdict");
    p.advance();
    check(p.verdict() == "PENDING", "phase incomplete");
    near(p.state().temperature[0], 22, 1e-10, "first stage");
    near(p.state().history[0].longest, 1, 1e-10, "first dwell");
    p.advance();
    near(p.state().temperature[1], 24, 1e-10, "second stage");
    near(p.state().history[0].longest, 2, 1e-10, "joined dwell");
    near(p.state().history[0].firstPass, 2, 1e-10, "pass time");
    near(p.state().history[0].streak, 0, 0, "outside resets");
    check(p.verdict() == "PASS", "hold verdict");
    near(p.state().heat().supply, 20, 1e-12, "heater supply");
    rejects([&] { p.advance(); }, "already");
    rejects([&] { p.until(1); }, "stop");
    rejects([&] { p.until(3); }, "stop");
}

void intersection() {
    auto r = from(tiny);
    Inspection audit(r, {20, 22});
    audit.observe({20, 22}, {24, 22}, 0, 4, true);
    near(audit.history[0].total, 2, 1e-12, "both cross");
    near(audit.history[0].streak, 0, 0, "exit resets");
    check(audit.passes(), "crossings lost");
    audit.observe({24, 22}, {26, 22}, 4, 2, false);
    near(audit.history[0].peak, 26, 0, "idle overheat");
    near(audit.history[0].excess, 0.25, 1e-12, "area-normalized exposure");
    check(!audit.passes(), "overheat wins");
    check(audit.history[0].peakCell == 0, "peak coordinate");
    near(audit.history[0].peakTime, 6, 0, "peak time");
    auto b = sample(r, r.rules[0].bounds, {22, 22});
    check(b.coldCell == 0 && b.hotCell == 0, "ties retain first cell");

    Inspection split(r, {21, 23});
    split.observe({21, 23}, {23, 21}, 0, 0.75, true);
    split.observe({23, 21}, {23, 21}, 0.75, 1, false);
    split.observe({23, 21}, {21, 23}, 1.75, 0.75, true);
    near(split.history[0].total, 1.5, 0, "disjoint total");
    near(split.history[0].longest, 0.75, 0, "disjoint longest");
    check(!split.passes(), "wrongly concatenated");
    Inspection empty(r, {20, 24});
    empty.observe({20, 24}, {20, 24}, 0, 10, true);
    near(empty.history[0].total, 0, 0, "mean cannot qualify");
    rejects([&] { empty.observe({20, 24}, {20, 24}, 0, 0, true); }, "interval");
}

std::string encoded(const State& s) {
    std::ostringstream stream;
    writeState(stream, s);
    return stream.str();
}

void recovery() {
    auto recipe = load(root + "/laminate.plate");
    Press one(recipe);
    one.until(3);
    one.check(one.state());
    check(one.verdict() == "PASS", "laminate");
    check(one.state().completed[1].work.retries > 0, "expected boundary trials");
    near(one.state().history[0].firstPass, 14, 1e-9, "rim");
    near(one.state().history[1].firstPass, 15, 1e-9, "core");
    check(one.state().history[1].peakTime > 18, "post-soak diffusion");
    near(one.state().heat().supply, 524, 1e-8, "ramp and soak input");
    near(one.state().heat().defect(), 0, 1e-7, "total balance");
    Press partial(recipe);
    partial.until(1);
    auto data = encoded(partial.state());
    std::istringstream in(data);
    Press resumed(recipe);
    resumed.restore(readState(in, recipe));
    check(resumed.verdict() == "PENDING", "resume status");
    resumed.until(3);
    check(encoded(resumed.state()) == encoded(one.state()), "not identical after restart");

    auto corrupt = [&](std::string broken) {
        std::istringstream source(broken);
        rejects([&] { partial.restore(readState(source, recipe)); }, "checkpoint");
        check(data == encoded(partial.state()), "corruption changed press");
    };
    corrupt(data + "x");
    corrupt(data.substr(0, data.size() - 1));
    corrupt(replace(data, "PLATE1", "PLATE2"));
    corrupt(replace(data, recipe.identity, "abcd"));
    corrupt("PLATE1 0000 999999999\n");
    auto different = load(root + "/idle.plate");
    std::istringstream incompatible(data);
    rejects([&] { readState(incompatible, different); }, "recipe mismatch");

    auto invalid = partial.state();
    invalid.temperature.front() += 2;
    rejects([&] { partial.restore(invalid); }, "energy");
    invalid = partial.state();
    invalid.history[0].total = 100;
    rejects([&] { partial.restore(invalid); }, "dwell");
    invalid = partial.state();
    invalid.completed.front().seconds += 1;
    rejects([&] { partial.restore(invalid); }, "timestamp");
    invalid = partial.state();
    invalid.completed.front().zones.front().hotCell = -1;
    rejects([&] { partial.restore(invalid); }, "position");
    invalid = partial.state();
    invalid.temperature.back() = std::numeric_limits<double>::infinity();
    rejects([&] { partial.restore(invalid); }, "unphysical");
    check(encoded(partial.state()) == data, "restore lost current work");
}

void failureIsolation() {
    auto recipe = from(tiny);
    recipe.stages.back().edges[West] = {Mode::Bath, {80, 80}, 0};
    recipe.control.floor = recipe.control.step;
    recipe.control.tolerance = 1e-8;
    Press p(recipe);
    p.advance();
    auto saved = encoded(p.state());
    rejects([&] { p.advance(); }, "temporal tolerance");
    check(saved == encoded(p.state()), "temporal failure committed");
    recipe.control.iterations = 1;
    Press q(recipe);
    q.advance();
    auto before = encoded(q.state());
    rejects([&] { q.advance(); }, "linear solve");
    check(encoded(q.state()) == before, "linear failure committed");
}

std::string contents(const fs::path& path) {
    std::ifstream in(path);
    check(in.good(), "missing " + path.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void spatialAudit() {
    auto r = fixture(4, 3);
    r.width = 8;
    r.height = 3;
    auto rule = r.rules.front();
    rule.low = 10;
    rule.high = 30;
    rule.ceiling = 40;
    Field values{41, 41, 30, 9,
                 40, 20, 9, 10,
                 10, 20, 5, 2};
    auto groups = regions(r, rule, values);
    check(groups.size() == 4, "diagonal must not connect");
    const auto& severe = groups[0];
    check(severe.severity == Severity::AboveCeiling, "hot priority");
    check(severe.worst == 0 && severe.size == 2, "ties in severe patch");
    near(severe.centerX, 2, 0, "physical centroid");
    near(severe.centerY, 0.5, 0, "physical row");
    near(severe.perimeter, 10, 0, "non-square perimeter");
    near(severe.area, 4, 0, "physical area");
    check(groups[1].severity == Severity::Hot, "ceiling equality");
    check(groups[2].size == 3 && groups[2].worst == 11, "integrated cold ordering");
    near(groups[2].integral, 28, 0, "cold integral");
    check(groups[2].touchesPlate, "plate-edge flag");
    rule.bounds = {1, 1, 3, 2};
    auto clipped = regions(r, rule, values);
    check(clipped.size() == 1 && !clipped[0].touchesPlate, "zone edge vs plate edge");
    near(clipped[0].perimeter, 6, 0, "zone clip");
    check(regions(r, rule, Field(12, 30)).empty(), "in-band field");
    rejects([&] { regions(r, rule, {}); }, "extent");
}

void delivery() {
    auto recipe = load(root + "/hotspot.plate");
    auto output = fs::current_path() / "workflow-results";
    check(!fs::exists(output), "test output already exists");
    Press run(recipe);
    run.until(3);
    check(run.verdict() == "OVERHEAT", "hotspot verdict");
    check(run.state().history[1].excess > 90, "missing hot region exposure");
    check(run.state().history[0].status(recipe.rules[0]) == "PASS", "rim unaffected");
    exportRun(run, output.string());
    auto text = contents(output / "report.txt");
    check(text.find("RESULT OVERHEAT") != std::string::npos, "missing verdict");
    check(contents(output / "zones.csv").find("core,OVERHEAT") != std::string::npos, "zones");
    check(contents(output / "energy.csv").find("soak,10,18") != std::string::npos, "energy");
    check(contents(output / "endpoints.csv").find("rest,rim,23") != std::string::npos, "ends");
    check(contents(output / "temperature.csv").find("39,19,") != std::string::npos, "field");
    check(contents(output / "regions.csv").find("core,ABOVE_CEILING") != std::string::npos, "patch");
    auto restart = (output / "restart.plate").string();
    Press next(recipe);
    resume(next, restart);
    check(encoded(run.state()) == encoded(next.state()), "disk round trip");
    rejects([&] { exportRun(next, output.string()); }, "must be new");
    rejects([&] { saveCheckpoint(next, restart); }, "already exists");
    check(contents(output / "report.txt") == text, "duplicate changed report");
    fs::remove_all(output);
    Press idle(load(root + "/idle.plate"));
    idle.until(3);
    check(idle.verdict() == "SHORT", "short soak");
    near(idle.state().history[0].longest, 3, 1e-9, "short history");
    rejects([&] { resume(idle, restart); }, "cannot open");
}

}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "supply case directory");
        root = argv[1];
        invalidInput();
        dwell();
        intersection();
        recovery();
        failureIsolation();
        spatialAudit();
        delivery();
        std::cout << "PASS workflow\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
