#pragma once
// Drawn pictures and animations for the LED matrix. Show one with m_.matrix_pixels(...).

#include "fun_core/pixel_art.hpp"

namespace fun_core
{

// Waiting for keypad input: a 4x4 keypad (one square per key, 0..f) with a green snake chasing
// around its outer keys, next to a bobbing amber "?". Loops every 1.2 s.
const PixelGrid & keypad_waiting();

}  // namespace fun_core
