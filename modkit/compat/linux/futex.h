// Only for building the mod checker where there is no Linux (macOS): the goggles' thread waker
// (base/bus.hpp) comes in with a header and is never run by the checker.
#pragma once
#define FUTEX_WAKE_PRIVATE 0
#define FUTEX_WAIT_PRIVATE 0
#ifndef SYS_futex
#define SYS_futex 0
#endif
