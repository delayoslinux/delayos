// Exercise the config file on an isolated filesystem, with no desktop needed.
#include "core/config.h"
#include "desktop/positions.h"
#include <random>
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sys/resource.h>
#include <sys/stat.h>
#include <csignal>
static void check_positions() {
    using namespace ds::desktop;
    assert(position_key("한글.txt") == "한글.txt");
    assert(position_key("a=b") != position_key("@@613d62"));
    for (auto s : {"#name", "[text]", "x\ny", "x=y", " end", "end ", "tab\t", "@@a"})
        assert(position_key(s).starts_with("@@") && position_key(s) != s);
    int c, r;
    assert(read_cell("11,2", c, r) && c == 11 && r == 2);
    for (auto s : {"", "2,", ",3", "1.2", "2,3z", "2147483648,0", "1,-2147483649"})
        assert(!read_cell(s, c, r));

    // Differential test against a full scan, with new files and moved files.
    std::mt19937 rng(74);
    for (int i = 0; i < 1000; ++i) {
        size_t count = rng() % 70, rows = rng() % 16 + 1, cursor = rng() % 80;
        std::vector<std::string> names;
        std::map<size_t, std::string> cells;
        for (size_t n = 0; n < count + 10; ++n) {
            auto name = std::to_string(n);
            if (n < count) cells.emplace(2*n, name);
            if (rng() % 2) names.push_back(name);
        }
        std::shuffle(names.begin(), names.end(), rng);
        DropSlots slots(cursor / rows, cursor % rows, rows, names, cells.size());
        for (auto &[idx, name] : cells) slots.occupy(name, idx / rows, idx % rows);
        slots.occupy("invalid", -1, -1);
        slots.occupy("far", 2147483647, 0);
        for (auto &name : names) {
            while (cells.contains(cursor) && cells.at(cursor) != name) ++cursor;
            auto [x, y] = slots.next();
            assert(size_t(x) == cursor / rows && size_t(y) == cursor % rows);
            std::erase_if(cells, [&](const auto &e) { return e.second == name; });
            cells[cursor++] = name;
        }
    }
}

int main() {
    check_positions();
    namespace fs = std::filesystem;
    namespace c = ds::config;
    char dir[] = "/tmp/delay-config-XXXXXX";
    assert(mkdtemp(dir));
    std::string path = std::string(dir) + "/positions";
    c::Values rows;
    for (int i = 0; i < 128; i++) rows["한글-" + std::to_string(i)] = std::to_string(i) + ",1";
    assert(c::set_many(path, "Positions", rows));
    assert(c::get_group(path, "Positions") == rows);
    assert(c::set(path, "Other", "persist", "value"));
    struct stat a{}, b{};
    assert(!stat(path.c_str(), &a));
    assert(c::set_many(path, "Positions", rows));
    assert(!stat(path.c_str(), &b) && a.st_ino == b.st_ino);
    c::forget(path);
    assert(c::get_group(path, "Positions") == rows);

    // Failed flush must preserve both the on-disk file and cached options.
    struct rlimit orig{};
    assert(!getrlimit(RLIMIT_FSIZE, &orig));
    rlimit small{1, orig.rlim_max};
    std::signal(SIGXFSZ, SIG_IGN);
    assert(!setrlimit(RLIMIT_FSIZE, &small));
    assert(!c::set(path, "Other", "persist", "partial"));
    assert(!setrlimit(RLIMIT_FSIZE, &orig));
    assert(c::get(path, "Other", "persist") == "value");
    assert(c::get_group(path, "Positions") == rows);
    assert(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1);
    assert(c::set_many(path, "Positions", {{"한글-0", "1,2"}, {"new", "7,8"}}));
    c::forget(path);
    assert(c::get(path, "Positions", "한글-0") == "1,2");
    assert(c::get(path, "Other", "persist") == "value");
    assert(c::get_group(path, "Positions").size() == 129);
    fs::remove(path);
    assert(c::get_group(path, "Positions").empty());
    // Long values survive unrelated writes, and dangling links are left alone.
    std::string long_value(10000, 'x');
    assert(c::set(path, "Other", "long", long_value));
    c::forget(path);
    assert(c::get(path, "Other", "long") == long_value);
    fs::remove(path);
    fs::create_symlink("absent", path);
    assert(!c::set(path, "Other", "new", "1"));
    assert(fs::is_symlink(path));
    fs::remove(path);
    fs::remove(dir);
}
