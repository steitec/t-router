#include "BatteryGauge.h"

namespace battery {
namespace {
struct Point {
    int mv;
    int pct;
};

// Typical single-cell LiPo curve, shifted ~50 mV down from the open-circuit values
// because the T-Deck always draws current (display, backlight, radio) while measuring.
// The flat part between 3.75 and 3.85 V holds roughly a third of the capacity.
constexpr Point kCurve[] = {
    {3300, 0},  {3560, 5},  {3640, 10}, {3660, 15}, {3680, 20}, {3700, 25}, {3720, 30},
    {3740, 35}, {3750, 40}, {3770, 45}, {3790, 50}, {3800, 55}, {3820, 60}, {3860, 65},
    {3900, 70}, {3930, 75}, {3970, 80}, {4030, 85}, {4060, 90}, {4100, 95}, {4150, 100},
};
constexpr int kCurveLen = sizeof(kCurve) / sizeof(kCurve[0]);

// Smoothing per sample (status bar samples every 2 s: time constant ~12 s).
// Long enough to hide WiFi bursts, short enough to follow a real drop.
constexpr float kAlpha = 0.15f;
// The shown value goes down freely but only goes up by at least this many points,
// so it does not creep up and down when the load changes.
constexpr int kRiseHysteresis = 3;
// Above 100 % on the curve the battery can only be on a charger (or just off one).
constexpr int kChargeMv = 4180;
}  // namespace

int percentFromMv(int mv) {
    if (mv <= kCurve[0].mv) return kCurve[0].pct;
    for (int i = 1; i < kCurveLen; ++i) {
        if (mv <= kCurve[i].mv) {
            const Point& a = kCurve[i - 1];
            const Point& b = kCurve[i];
            return a.pct + (mv - a.mv) * (b.pct - a.pct) / (b.mv - a.mv);
        }
    }
    return kCurve[kCurveLen - 1].pct;
}

void Gauge::addSample(int mv, bool usbPlugged) {
    const bool usbUnplugged = usb_ && !usbPlugged;
    usb_ = usbPlugged;
    if (usbUnplugged) {
        // The charger is gone for sure. A freshly charged battery stays above the
        // charge threshold for a while, so the voltage must not count as charging
        // until it has been below the threshold once.
        voltageArmed_ = false;
        valid_ = false;
    }

    if (!valid_) {
        valid_ = true;
        filtered_ = static_cast<float>(mv);
        if (mv < kChargeMv) voltageArmed_ = true;
        charging_ = usbPlugged || (voltageArmed_ && mv >= kChargeMv);
        shown_ = percentFromMv(mv);
        return;
    }

    filtered_ += kAlpha * (static_cast<float>(mv) - filtered_);
    if (filtered_ < kChargeMv) voltageArmed_ = true;
    const bool nowCharging = usbPlugged || (voltageArmed_ && filtered_ >= kChargeMv);

    if (charging_ && !nowCharging) {
        // Charger removed: the filtered voltage is inflated by the charge current
        // and the battery level has changed, so start over from this reading.
        valid_ = false;
        addSample(mv, usbPlugged);
        return;
    }
    charging_ = nowCharging;

    const int pct = percentFromMv(filteredMv());
    if (charging_ || pct < shown_ || pct >= shown_ + kRiseHysteresis) shown_ = pct;
}
}  // namespace battery
