#pragma once
// Commands over USB for tests and screenshots (scripts/trouter_serial.py). Never prints passwords.
namespace DebugConsole {
void begin();
void poll();  // UI task
}
