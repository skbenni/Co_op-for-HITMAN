// HITMAN Co-op by Jordan Rodrigues, changed version "Story-Koop". GPL-3.0 with additional terms, see LICENSE.
#pragma once

// The game keeps the mouse inside its window, every frame and whichever window is in front: with
// it in a window beside Discord, the pointer couldn't leave its half of the screen. With this it
// does so only while it is the one in front.
namespace MouseLock {
bool Install();
void Release();
}
