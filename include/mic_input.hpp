#pragma once
// Which microphone input to open. Pure logic, so it is tested on its own.
#include <string>
#include <vector>

namespace fret {
// The kinds of input.
enum class MicInput { Headset, Usb, Desktop };

// The console's choice, as Settings::micDevice stores it: "" automatic (a USB
// microphone when one is listed, otherwise the headset jack), "usb" or
// "headset". USB inputs are listed by the console under names that change
// every time one is plugged in, so the choice is never a name.
struct MicChoice {
    enum Kind { Headset, Usb, NoUsb } kind = Headset;
    std::string name; // the listed USB input to open
};
inline MicChoice chooseMicInput(const std::string &setting, const std::vector<std::string> &listed) {
    std::string usb;
    for (const auto &n : listed)
        if (n.rfind("Uac_", 0) == 0) {
            usb = n;
            break;
        }
    if (setting == "headset")
        return {MicChoice::Headset, {}};
    if (!usb.empty())
        return {MicChoice::Usb, usb};
    // Asked for USB and none is there: say so, never quietly use the headset.
    return {setting == "usb" ? MicChoice::NoUsb : MicChoice::Headset, {}};
}

} // namespace fret
