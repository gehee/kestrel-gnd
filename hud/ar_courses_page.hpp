#pragma once
// The AR courses kept on the goggles, for the fpvOS Companion's Course Builder: ui/remote_config's
// files "courses".
//
// The list, a course a line, with nothing of where any of them is:
//     course.ID: gates recorded best mark      best: seconds, 0: none; mark: of the file as it is now
//     name.ID: Meadow loop
//     now: ID                                  the one chosen to race, if there is one
// One of them: its file's text (ar/library.hpp), its places too, so only when it is asked for.
// Changes, on the request's first line:
//     courses: save new                        the file's text follows
//     courses: save ID MARK                    likewise, in that one's place
//     courses: delete ID MARK
// MARK is what the list or the file said: one that has changed since (a new best lap, a course recorded
// under a number that was free) is left alone. Nothing is changed while the aircraft is armed.
#include <functional>
#include <string>

#include "ar/library.hpp"
#include "ui/remote_config.hpp"

class ArCoursesPage : public kestrel_ui::remote_config::Files {
public:
    explicit ArCoursesPage(std::string dir) : library_(std::move(dir)) {}
    // Why nothing may be changed now ("": it may), after what is on its way to the files is there.
    std::function<std::string()> busy;
    std::function<std::string()> chosen;                 // the course raced ("": none)
    std::function<void(const std::string& id, bool gone)> changed;   // one was written, or deleted

    std::string id() const override { return "courses"; }
    bool text(const std::string& which, std::string* out) override;
    std::string change(const std::string& what, const std::string& body) override;

private:
    ar::Library library_;
};
