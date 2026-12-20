#pragma once

// Battery level from the T-Deck's voltage divider. The board has no fuel gauge and
// no charge-status pin, so everything here is derived from the voltage alone.
namespace battery {
// LiPo discharge curve, measured under typical T-Deck load. Clamped to 0..100.
int percentFromMv(int mv);

class Gauge {
public:
    // One averaged reading. usbPlugged: a USB host is attached (the board then charges).
    void addSample(int mv, bool usbPlugged);
    bool valid() const { return valid_; }
    int percent() const { return valid_ ? shown_ : -1; }  // -1 = no reading yet
    bool charging() const { return charging_; }
    int filteredMv() const { return static_cast<int>(filtered_ + 0.5f); }

private:
    bool valid_ = false;
    bool charging_ = false;
    bool usb_ = false;           // USB host attached at the last sample
    bool voltageArmed_ = true;   // voltage above the threshold may signal a charger
    float filtered_ = 0;
    int shown_ = 0;
};
}  // namespace battery
