#pragma once
#include "ui.h"
#include <filesystem>

namespace app {
// Per-user profiles keyed by the capture device path and a human-readable
// source profile (Switch, 电视盒子...). Small values live in HKCU; Veyra's full
// EnhancementSettings use its own versioned preset codec (PresetStore) in
// %LOCALAPPDATA%\CapPlayer\profiles. User strings never become path components.
class Config {
public:
    explicit Config(std::wstring root=L"Software\\CapPlayer\\v2",std::filesystem::path data={});
    std::wstring lastDevice() const;
    std::wstring lastProfile(const std::wstring& id) const;
    capui::Options load(const std::wstring& id, std::wstring profile) const;
    bool save(const capui::Options& options) const;
    std::wstring folder() const;
    bool folder(const std::wstring&) const;
    const std::filesystem::path& dataDirectory() const { return data_; }
private:
    std::wstring root_;
    std::filesystem::path data_;
    std::filesystem::path presetFile(const std::wstring& id,const std::wstring& profile) const;
};
}
