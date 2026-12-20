// The 3DS lower screen: game artwork, a control guide and two touch buttons.
#pragma once
#include "midp.h"

namespace lower {
// Draws into a 320x240 image; `held` is the pressed button or -1.
void render(javax::microedition::lcdui::Image* target, int held, const char* notice);
int button_at(int x, int y);  // -1 if the point is on no button
int key_of(int button);       // Nokia key code the button sends
}
