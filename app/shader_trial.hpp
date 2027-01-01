#pragma once
// A mod's shaders (armod/shader) built and timed in a process of their own, started by the goggles' program as
// "kestrel-gnd --try-shaders": what breaks the driver, or never ends, does it here. They come on the standard input.
namespace render {
int shader_trial();
}
