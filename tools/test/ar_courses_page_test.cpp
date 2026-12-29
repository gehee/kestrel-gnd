// The Companion's courses (hud/ar_courses_page, ar/library's put): listed, read, written and deleted
// through the same files the updater uses, what is refused, and what a best lap leaves of a file.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "hud/ar_courses_page.hpp"
#include "ui/model.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::string slurp(const std::string& f) { std::ifstream in(f); return std::string((std::istreambuf_iterator<char>(in)), {}); }
static void write(const std::string& f, const std::string& s) { std::ofstream(f) << s; }
static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }

static const char* kMeadow =
    "# name Meadow loop\n# recorded 1796441912\n# best 9.000\n# class wing\n# takeoff 10.00000000 20.00000000\n"
    "# lat lon height heading size, and over the ground (degrees, metres)\n"
    "10.00010000 20.00000000 10.0 0.0 15.0\n10.00100000 20.00050000 12.5 90.0 15.0 11.25\n";

int main() {
    char tmp[] = "/tmp/ar_courses_XXXXXX";
    const std::string root = mkdtemp(tmp), dir = root + "/courses", rc = root + "/rc";
    write(root + "/conf", "");
    Settings s;
    s.load(root + "/conf");
    ArCoursesPage page(dir);
    std::string why_not, now, seen;
    page.busy = [&] { return why_not; };
    page.chosen = [&] { return now; };
    page.changed = [&](const std::string& id, bool gone) { seen = id + (gone ? " gone" : " written"); };
    kestrel_ui::remote_config::Watcher w(s, rc);
    w.add_files(&page);
    w.publish(kestrel_ui::UiPreferences());
    const std::string usual = slurp(rc + "/current");
    CHECK(has(usual, "\npages: courses\n") && usual.size() < 4000);
    uint64_t at = 1000000;
    auto ask = [&](const std::string& req) {
        unlink((rc + "/result").c_str());
        write(rc + "/set", req);
        at += 300000;
        CHECK(!w.poll(at));   // (no setting changed)
        const std::string a = slurp(rc + "/result");
        CHECK(a.size() > 2 && a.size() < 64 + 8);   // the updater passes 63 on, without "error: "
        return a;
    };
    auto shown = [&](const std::string& what) {
        std::string all;
        for (int part = 1, of = 1; part <= of; part++) {
            const std::string id = what.empty() ? "courses" : "courses/" + what;
            const std::string said = ask("show: " + id + " " + std::to_string(part) + "\n");
            if (said != "ok\n") return said;
            const std::string cur = slurp(rc + "/current"), head = "format: 1\npage: " + id + " " + std::to_string(part) + " ";
            CHECK(cur.size() <= 4000 && cur.compare(0, head.size(), head) == 0);
            of = std::atoi(cur.c_str() + head.size());
            all += cur.substr(cur.find('\n', head.size()) + 1);
        }
        return all;
    };
    auto mark = [&](const std::string& id) { return ar::Library::mark(slurp(dir + "/" + id + ".txt")); };

    // None yet; one sent, listed without its place, and read back.
    CHECK(shown("").empty());
    CHECK(ask(std::string("courses: save new\n") + kMeadow) == "ok\n" && seen == "course-1 written" && slurp(rc + "/current") == usual);
    CHECK(shown("") == "course.course-1: 2 1796441912 0.000 " + mark("course-1") + "\nname.course-1: Meadow loop\n");
    CHECK(!has(shown(""), "10.0") && !has(shown(""), "20.0"));
    const std::string file = shown("course-1");
    CHECK(file == slurp(dir + "/course-1.txt"));
    // (as sent, but for the best lap: it was not flown on these goggles)
    CHECK(file == [] { std::string t = kMeadow; t.erase(t.find("# best"), 13); return t; }());
    now = "course-1";
    CHECK(has(shown(""), "\nnow: course-1\n"));

    // A best lap flown here: in the list, and the other comment lines are still there.
    ar::Library lib(dir);
    CHECK(lib.set_best("course-1", 41.2) && lib.set_best("course-1", 40.5));
    std::string f = slurp(dir + "/course-1.txt");
    CHECK(has(f, "# best 40.500\n") && !has(f, "41.2") && has(f, "\n# class wing\n") && has(f, "\n# takeoff 10.00000000 20.00000000\n"));
    CHECK(std::count(f.begin(), f.end(), '#') == 6);
    // What was read before that lap is out of date, and left alone.
    CHECK(has(ask("courses: save course-1 " + ar::Library::mark(file) + "\n" + kMeadow), "error: it has changed"));
    CHECK(has(ask("courses: delete course-1 " + ar::Library::mark(file) + "\n"), "error: it has changed") && slurp(dir + "/course-1.txt") == f);
    // The same gates under another name: its best lap stays. Another gate: it goes.
    std::string t = kMeadow;
    t.replace(t.find("Meadow loop"), 11, "Meadow two");
    CHECK(ask("courses: save course-1 " + mark("course-1") + "\n" + t) == "ok\n");
    f = slurp(dir + "/course-1.txt");
    CHECK(has(f, "# name Meadow two\n") && has(f, "# best 40.500\n"));
    t.replace(t.find("12.5"), 4, "13.5");
    CHECK(ask("courses: save course-1 " + mark("course-1") + "\n" + t) == "ok\n" && !has(slurp(dir + "/course-1.txt"), "best"));

    // Armed, or busy: read, but not changed.
    why_not = "not while the aircraft is armed";
    seen.clear();
    CHECK(ask(std::string("courses: save new\n") + kMeadow) == "error: not while the aircraft is armed\n");
    CHECK(ask("courses: delete course-1 " + mark("course-1") + "\n") == "error: not while the aircraft is armed\n");
    CHECK(has(shown("course-1"), "Meadow two") && seen.empty() && lib.list().size() == 1);
    why_not.clear();

    // What is no course, or no request, changes nothing and says why.
    const std::string g = "10 20 10 0 6\n";
    const std::string bad[] = { "", "# name x\n", "10 20 10\n", "10 20 10 0 6m\n", "10 20 10 0 6 0 1\n", "nan 20 10 0 6\n", "10 20 inf 0 6\n", "91 20 10 0 6\n",
                                "10 181 10 0 6\n", "10 20 118 0 6\n", "10 20 -501 0 6\n", "10 20 10 0 0\n", "10 20 10 0 101\n", "10 20 10 0 6 -1\n", "10 20 10 0 6 200\n",
                                "hello\n", g + "../../etc\n", g + "12 20 10 0 6\n", "# marker 1 nan 10 20 1 1 0 0 0\n" + g, "# " + std::string(260, 'x') + "\n" + g,
                                "# name \x01\n" + g, "10,20,10,0,6\n" };
    for (const std::string& b : bad) {
        const std::string a = ask("courses: save new\n" + b);
        if (a.compare(0, 7, "error: ") || lib.list().size() != 1) { fails++; std::printf("FAIL took: %s", b.c_str()); }
    }
    std::string many;
    for (int i = 0; i < 33; i++) many += g;
    CHECK(ask("courses: save new\n" + many) == "error: more than 32 gates\n");
    for (const char* q : { "courses:\n", "courses: save\n", "courses: save ../x 1\n", "courses: delete new\n", "courses: delete course-1\n", "courses: delete course-1 1 2\n",
                           "courses: wipe course-1 1\n", "courses: save new x\n", "courses: delete /etc/passwd 1\n", "courses: delete course-9 1\n" })
        CHECK(ask(std::string(q) + g).compare(0, 7, "error: ") == 0);
    CHECK(ask("show: courses/course-9 1\n").compare(0, 7, "error: ") == 0 && ask("show: courses/../rc/x 1\n").compare(0, 7, "error: ") == 0 &&
          ask("show: courses/course-1 2\n").compare(0, 7, "error: ") == 0 && ask("show: courses/ 2\n").compare(0, 7, "error: ") == 0);
    CHECK(slurp(rc + "/current") == usual || has(slurp(rc + "/current"), "page: "));

    // The largest there is: 32 gates with everything, 16 markers. It goes in one request, and comes back as it went.
    std::string big = "# name ABCDEFGHIJKLMNOPQRSTUVWX\n# recorded 1796441912\n# class quad\n# takeoff -10.12345678 -120.12345678\n";
    char l[200];
    for (int i = 0; i < 16; i++) { std::snprintf(l, sizeof(l), "# marker %d 0.2000 -10.1234%04d -120.12345678 -1.234 -0.123456 0.923456 -0.123456 0.341234\n", 100 + i, i); big += l; }
    big += "# lat lon height heading size, and over the ground (degrees, metres)\n";
    for (int i = 0; i < 32; i++) { std::snprintf(l, sizeof(l), "-10.1234%04d -120.12345678 100.5 359.5 15.0 100.25\n", i); big += l; }
    std::printf("the largest course: %zu bytes\n", big.size());
    CHECK(big.size() + 40 < 4000);
    CHECK(ask("courses: save new\n" + big) == "ok\n" && seen == "course-2 written" && shown("course-2") == big);
    std::vector<ar::Gate> gates;
    std::vector<ar::MarkerGeo> markers;
    CHECK(lib.load("course-2", &gates, &markers) && gates.size() == 32 && markers.size() == 16);

    // Many: the list in parts, whole. The course chosen, deleted.
    for (int i = 0; i < 120; i++) CHECK(lib.put("", kMeadow, 5).empty());
    const std::string all = shown("");
    CHECK(all.size() > 6000 && std::count(all.begin(), all.end(), '\n') == 122 * 2 + 1 && has(all, "course.course-122: "));
    CHECK(ask("courses: delete course-1 " + mark("course-1") + "\n") == "ok\n" && seen == "course-1 gone" && lib.list().size() == 121);
    CHECK(ask("courses: delete course-1 0\n") == "error: that course is not on the goggles\n");
    // Full.
    for (int i = (int)lib.list().size(); i < ar::Library::kMost; i++) CHECK(lib.put("", kMeadow, 5).empty());
    CHECK(ask(std::string("courses: save new\n") + kMeadow) == "error: 200 courses are kept: delete one first\n");
    // One with no name of its own, over one that has: that name; new: its number's.
    CHECK(lib.put("course-2", g, 5).empty() && has(slurp(dir + "/course-2.txt"), "# name ABCDEFGHIJKLMNOPQRSTUVWX\n# recorded 5\n"));

    if (std::system(("rm -rf " + root).c_str())) fails++;
    std::printf("%s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
