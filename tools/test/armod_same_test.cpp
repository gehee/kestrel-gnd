// Host test of the games that came as C++ and are now a mod's script (mods/<id>/main.luau, with
// the kinds of thing in armod/kind_<game>.cpp): each is flown beside the built-in one, and nothing
// they say, put up or draw may differ. A part for each game; with no part named, all of them.
//
//   armod_same_test snake
#include "tools/test/armod_same.hpp"

void snake_same();
void coins_same();
void playground_same();
void race_same();
void lockdown_same();
void lockdown_button_same();
void lockdown_aim_same();
void bando_same();
void island_same();
void canyon_same();
void worlds_turns();
void gates_same();

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    auto run = [&](const char* name, void (*fn)()) {
        if (!only.empty() && only != name) return;
        const int before = fails;
        fn();
        std::printf("%s: %s\n", name, fails == before ? "ok" : "FAILED");
    };
    run("snake", snake_same);
    run("coins", coins_same);
    run("playground", playground_same);
    run("race", race_same);
    run("lockdown", lockdown_same);
    run("lockdown-button", lockdown_button_same);
    run("lockdown-aim", lockdown_aim_same);
    run("bando", bando_same);
    run("island", island_same);
    run("canyon", canyon_same);
    run("worlds", worlds_turns);
    run("gates", gates_same);
    if (fails) std::printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
