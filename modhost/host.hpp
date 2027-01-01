#pragma once
// The program a mod's script is run by when it has a process of its own ("api": "2.0"): the script engine, the
// reading of its models and pictures, and the list of what it has put into the world. It is started by the goggles in
// the box of armod/program.hpp, with the mod's files (4) and the common memory of armod/scene_wire.hpp (5), and
// speaks as a mod's own program does (modkit/sdk/fpvos_mod.h): what a script calls goes over a line to the goggles,
// and is looked at there. Nothing here keeps anything safe: the box does, and armod/scene.
namespace modhost {
int run();
}
