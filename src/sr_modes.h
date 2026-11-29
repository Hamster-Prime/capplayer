#pragma once

namespace capui::sr {
// Stable persisted IDs. Experiment is a preference, never a renderer backend.
enum Mode { Off=0, EdgeBalanced=1, EdgeQuality=2, Fsr1=3, Dlss5Experiment=4, Nis=5 };
constexpr bool fsrOnly(unsigned vendor) {
    return vendor==0x1002 || vendor==0x1022 || vendor==0x8086;
}
constexpr bool offered(unsigned vendor,int choice) {
    return choice==Off || choice==Fsr1 ||
           ((choice==EdgeBalanced || choice==EdgeQuality) && !fsrOnly(vendor)) ||
           ((choice==Nis || choice==Dlss5Experiment) && vendor==0x10de);
}
constexpr int backend(bool enabled,int choice) {
    return enabled && ((choice>=EdgeBalanced && choice<=Fsr1) || choice==Nis) ? choice : Off;
}
} // namespace capui::sr
