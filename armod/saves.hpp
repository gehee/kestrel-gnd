#pragma once
// What the mods keep from one flight to the next: what each script has in its table "saved" (so many bytes to the
// goggles, which never look into them), and its best results. A file or two for each mod, by its id: they outlive an
// update of the mod, and the mod itself.
//
// The games read and write only what is here in memory; the files are read and written by a thread that may wait for
// a card (load, write).
#include <map>
#include <mutex>
#include <string>

namespace armod {

class Saves {
public:
    static constexpr size_t kMost = 256u << 10;        // of one mod's
    struct One {
        std::string saved;
        std::map<std::string, double> best;            // by name, as armod/script_game has them
        bool there = false;                            // it has been looked for
        int changed = 0, written = 0;
    };
    static constexpr double kBetweenMs = 2000;         // from one writing to the next: a script may have a new best in every picture, and the card is the recording's too
    static Saves& instance();
    // Where the files are ("": nowhere, kept in memory). What was read from another place is let go of; what is not
    // written yet is written there first, or kept, if there was no place.
    void keep_in(const std::string& dir);
    int place() const;                                 // another number for each place there was: a game that began with what another place has must begin again
    void load(const std::string& id);                  // its files, if they have not been read yet
    One get(const std::string& id) const;
    void put_saved(const std::string& id, std::string text);
    void put_best(const std::string& id, const std::map<std::string, double>& best);
    bool waiting() const;                              // something is not written yet, and the last writing is long enough ago
    void write();                                      // now, whenever that was
    void forget(const std::string& id);                // its files go too

private:
    void write_all();                                  // (files_ is held)
    mutable std::mutex mu_;
    std::mutex files_;                                 // one at the files at a time
    std::string dir_;
    int place_ = 0;
    double wrote_ = -1e18;                             // when, ms
    std::map<std::string, One> all_;
};

}  // namespace armod
