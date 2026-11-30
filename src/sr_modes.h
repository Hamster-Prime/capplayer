#pragma once

namespace capui::sr {
// Stable persisted IDs. 4 was a removed, never-rendering experiment; keep the
// number reserved so an old profile maps to "not offered" instead of to NIS.
enum Mode { Off=0, EdgeBalanced=1, EdgeQuality=2, Fsr1=3, RetiredExperiment=4, Nis=5 };
constexpr bool fsrOnly(unsigned vendor) {
    return vendor==0x1002 || vendor==0x1022 || vendor==0x8086;
}
constexpr bool offered(unsigned vendor,int choice) {
    return choice==Off || choice==Fsr1 ||
           ((choice==EdgeBalanced || choice==EdgeQuality) && !fsrOnly(vendor)) ||
           (choice==Nis && vendor==0x10de);
}
constexpr int backend(bool enabled,int choice) {
    return enabled && ((choice>=EdgeBalanced && choice<=Fsr1) || choice==Nis) ? choice : Off;
}
} // namespace capui::sr
