#include "platen/run.hpp"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace plate {
namespace fs = std::filesystem;

namespace {
void emit(std::ostream& out, const Extremes& e) {
    out << e.cold << ' ' << e.hot << ' ' << e.coldCell << ' '
        << e.hotCell << ' ' << e.mean << '\n';
}

void emit(std::ostream& out, const Summary& s) {
    const Work& w = s.work;
    out << s.seconds << ' ' << w.accepted << ' ' << w.retries << ' '
        << w.iterations << ' ' << w.minStep << ' ' << w.maxError << '\n';
    const Balance& b = s.balance;
    out << b.stored << ' ' << b.supply << ' ' << b.absolute;
    for (double v : b.edge)
        out << ' ' << v;
    out << '\n';
    emit(out, s.plate);
    for (auto& e : s.zones)
        emit(out, e);
}

void decode(std::istream& in, Extremes& e) {
    in >> e.cold >> e.hot >> e.coldCell >> e.hotCell >> e.mean;
}

void decode(std::istream& in, Summary& s, size_t count) {
    auto& w = s.work;
    in >> s.seconds >> w.accepted >> w.retries >> w.iterations >> w.minStep >> w.maxError;
    auto& b = s.balance;
    in >> b.stored >> b.supply >> b.absolute;
    for (double& v : b.edge)
        in >> v;
    decode(in, s.plate);
    s.zones.resize(count);
    for (auto& e : s.zones)
        decode(in, e);
}

std::string payload(const State& s) {
    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    out << s.identity << ' ' << s.completed.size() << ' ' << s.history.size()
        << ' ' << s.temperature.size() << '\n';
    for (const auto& row : s.completed)
        emit(out, row);
    for (const auto& z : s.history) {
        out << z.streak << ' ' << z.longest << ' ' << z.total << ' '
            << z.firstPass << ' ' << z.peak << ' ' << z.peakTime << ' '
            << z.peakCell << ' ' << z.excess << ' ' << z.worstSpread << '\n';
    }
    for (double value : s.temperature)
        out << value << '\n';
    if (!out)
        throw std::runtime_error("cannot format checkpoint");
    return out.str();
}

void verify(bool condition, const std::string& message) {
    if (!condition)
        throw std::runtime_error("checkpoint: " + message);
}
}

void writeState(std::ostream& out, const State& s) {
    if (s.identity.empty())
        throw std::invalid_argument("checkpoint requires file-based recipe");
    std::string body = payload(s);
    out << "PLATE1 " << digest(body) << ' ' << body.size() << '\n';
    out.write(body.data(), static_cast<std::streamsize>(body.size()));
    verify(out.good(), "write failed");
}

State readState(std::istream& in, const Recipe& recipe) {
    std::string tag;
    std::string sum;
    size_t bytes = 0;
    in >> tag >> sum >> bytes;
    verify(in && tag == "PLATE1" && in.get() == '\n', "header");
    verify(bytes > 0 && bytes <= 64 * 1024 * 1024, "length");
    std::string body(bytes, '\0');
    in.read(body.data(), static_cast<std::streamsize>(bytes));
    verify(in && in.peek() == std::char_traits<char>::eof(), "truncated or appended");
    verify(digest(body) == sum, "checksum");

    std::istringstream data(body);
    size_t phases = 0;
    size_t zones = 0;
    int cells = 0;
    State s;
    data >> s.identity >> phases >> zones >> cells;
    verify(data && s.identity == recipe.identity, "recipe mismatch");
    verify(phases <= recipe.stages.size() && zones == recipe.rules.size() &&
           cells == recipe.size(), "layout");

    s.completed.resize(phases);
    for (Summary& row : s.completed) {
        decode(data, row, zones);
        verify(data.good(), "phase summary");
    }
    s.history.resize(zones);
    for (auto& z : s.history) {
        data >> z.streak >> z.longest >> z.total >> z.firstPass >> z.peak
             >> z.peakTime >> z.peakCell >> z.excess >> z.worstSpread;
        verify(data.good(), "inspection history");
    }
    s.temperature.resize(cells);
    for (double& value : s.temperature)
        data >> value;
    verify(!data.fail(), "field values");
    data >> std::ws;
    verify(data.eof(), "extra values");
    return s;
}

void resume(Press& press, const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    verify(file.good(), "cannot open " + path);
    press.restore(readState(file, press.plan()));
}

void saveCheckpoint(const Press& press, const std::string& path) {
    press.check(press.state());
    fs::path location(path);
    fs::path stage = location;
    stage += ".writing";
    verify(!fs::exists(location), "destination already exists");
    verify(fs::create_directory(stage), "staging path busy");
    try {
        std::ofstream out(stage / "state", std::ios::binary);
        writeState(out, press.state());
        out.close();
        verify(!out.fail(), "close failed");
        fs::create_hard_link(stage / "state", location);
    } catch (...) {
        fs::remove_all(stage);
        throw;
    }
    fs::remove_all(stage);
}

} // namespace plate
