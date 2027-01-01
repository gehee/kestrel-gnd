#pragma once
// The maps the pilot made for the mods (armod/content.hpp), kept on the recordings partition beside what is chosen
// for each game, where an update of fpvOS does not reach:
//
//   fpvos/mod-content/<mod id>/<which of its maps>/<map>.json      the Map Editor's file
//   fpvos/mod-content/<mod id>/<which of its maps>/chosen          the one it is played on: its name here
//
// A file put there by hand counts too. Each is checked as it is read, as the mod declares it now: one that is not
// right is listed with why, and never played. What was read stays as it is (All) for whoever holds it: the thread
// that draws in flight never waits for the card.
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "ar/game_map.hpp"
#include "armod/library.hpp"

class ArMaps {
public:
    struct One {
        std::string id, name, mark, problem;     // mark: of its file as it is, another when that is changed
        int things = 0;
        std::shared_ptr<const armod::MapFile> map;   // null: it has a problem
    };
    struct Kind {                                // one of a mod's "content"
        std::vector<One> maps;                   // 1, 2, ... 10
        std::string chosen;                      // "": none
        const One* find(const std::string& id) const;
        const One* on() const { const One* m = find(chosen); return m && m->map ? m : nullptr; }
        int at() const;                          // which of them is chosen, from 1; 0: none
    };
    using All = std::map<std::string, Kind>;     // by "<mod id>.<content id>": one for each a mod declares
    static const Kind* of(const All* all, const std::string& mod, const std::string& content);
    // The chosen maps of a mod, as the session takes them.
    static std::vector<ar::GameMap> chosen(const All* all, const armod::Manifest& m);

    // Where they are kept ("": nowhere now, and there are none) and the mods they are for: read again if either is another.
    void keep_in(const std::string& dir, std::shared_ptr<const armod::Library> mods);
    std::shared_ptr<const All> all() const;

    // The changes; "": done, else why not. id "": a new one, and *to says which it became.
    std::string put(const std::string& mod, const std::string& content, const std::string& id, const std::string& text, std::string* to);
    std::string remove(const std::string& mod, const std::string& content, const std::string& id);
    std::string choose(const std::string& mod, const std::string& content, const std::string& id);   // "": none
    // A map's file as it is; "": there is none.
    std::string file(const std::string& mod, const std::string& content, const std::string& id) const;
    static bool id_ok(const std::string& id);

private:
    const armod::ContentMap* declared(const std::string& mod, const std::string& content) const;   // null: it is no such mod's
    std::string dir_of(const std::string& mod, const std::string& content) const;
    void read();
    void give(std::shared_ptr<const All> all);
    mutable std::mutex mu_;                      // held while the files are read and written: a card can take its time
    std::string dir_;
    std::shared_ptr<const armod::Library> mods_;
    mutable std::mutex all_mu_;                  // held for a moment only: the thread that draws asks for all_ in every picture
    std::shared_ptr<const All> all_ = std::make_shared<const All>();   // (changed with both held)
};
