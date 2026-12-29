#include "hud/ar_courses_page.hpp"

#include <cstdio>
#include <ctime>
#include <sstream>

bool ArCoursesPage::text(const std::string& which, std::string* out) {
    out->clear();
    if (!which.empty()) {
        *out = library_.file(which);
        for (char& c : *out) if (c != '\n' && (c < 0x20 || c > 0x7e)) c = ' ';   // (somebody's own file)
        return !out->empty();
    }
    for (const ar::CourseInfo& c : library_.list()) {
        if (!ar::Library::id_ok(c.id)) continue;
        std::string name;
        for (char x : c.name) if (x >= 0x20 && x <= 0x7e && name.size() < 40) name += x;
        char s[160];
        std::snprintf(s, sizeof(s), "course.%s: %d %lld %.3f %s\n", c.id.c_str(), c.gates, (long long)c.recorded, c.best_s,
                      ar::Library::mark(library_.file(c.id)).c_str());
        *out += s;
        *out += "name." + c.id + ": " + name + "\n";
    }
    const std::string now = chosen ? chosen() : "";
    if (ar::Library::id_ok(now)) *out += "now: " + now + "\n";
    return true;
}

std::string ArCoursesPage::change(const std::string& what, const std::string& body) {
    std::istringstream in(what);
    std::string word, id, mark, more;
    in >> word >> id >> mark;
    const bool fresh = word == "save" && id == "new" && mark.empty();
    if ((word != "save" && word != "delete") || in >> more || (!fresh && (!ar::Library::id_ok(id) || mark.empty())))
        return "the goggles do not know that request";
    const std::string why = busy ? busy() : "";
    if (!why.empty()) return why;
    if (!fresh) {
        const std::string now = library_.file(id);
        if (now.empty()) return "that course is not on the goggles";
        if (ar::Library::mark(now) != mark) return "it has changed on the goggles: read the list again";
    }
    std::string to = id;
    if (word == "delete") {
        if (!library_.remove(id)) return "it could not be deleted";
    } else {
        const std::string wrong = library_.put(fresh ? "" : id, body, (int64_t)std::time(nullptr), &to);
        if (!wrong.empty()) return wrong;
    }
    if (changed) changed(to, word == "delete");
    return "";
}
