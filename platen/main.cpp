#include "platen/run.hpp"
#include <charconv>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
struct Options {
    std::string file;
    std::string output;
    std::string restart;
    size_t stop = 0;
    long limit = 0;
    bool inspect = false;
};

long number(const std::string& text) {
    long n = 0;
    auto end = text.data() + text.size();
    auto parsed = std::from_chars(text.data(), end, n);
    if (parsed.ec != std::errc{} || parsed.ptr != end || n <= 0)
        throw std::invalid_argument("expected positive integer");
    return n;
}

Options arguments(int argc, char** argv) {
    if (argc < 2)
        throw std::invalid_argument("usage: platen PLAN [--stop N] [--resume FILE] "
                                    "[--out DIR] [--limit-kib N] [--inspect]");
    Options opt;
    opt.file = argv[1];
    std::set<std::string> keys;
    for (int i = 2; i < argc; ++i) {
        std::string key = argv[i];
        if (!keys.insert(key).second)
            throw std::invalid_argument("repeated option " + key);
        if (key == "--inspect") {
            opt.inspect = true;
            continue;
        }
        if (++i == argc || !*argv[i])
            throw std::invalid_argument("missing value for " + key);
        if (key == "--out")
            opt.output = argv[i];
        else if (key == "--resume")
            opt.restart = argv[i];
        else if (key == "--stop")
            opt.stop = static_cast<size_t>(number(argv[i]));
        else if (key == "--limit-kib")
            opt.limit = number(argv[i]);
        else
            throw std::invalid_argument("unknown option " + key);
    }
    if (opt.inspect && (opt.restart.empty() || opt.stop))
        throw std::invalid_argument("--inspect requires --resume, excludes --stop");
    return opt;
}
}

int main(int argc, char** argv) {
    try {
        auto options = arguments(argc, argv);
        plate::Press press(plate::load(options.file));
        if (!options.restart.empty())
            plate::resume(press, options.restart);
        if (!options.inspect) {
            size_t end = options.stop ? options.stop : press.plan().stages.size();
            press.until(end);
        }
        press.check(press.state());
        if (!options.output.empty())
            plate::exportRun(press, options.output);
        plate::report(std::cout, press);
        if (options.limit) {
            long peak = plate::peakMemory();
            std::cout << "MEMORY peak_KiB=" << peak << " limit_KiB=" << options.limit << '\n';
            if (peak > options.limit)
                return 3;
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "platen: " << e.what() << '\n';
        return 2;
    }
}
