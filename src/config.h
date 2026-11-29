#pragma once
#include "ui.h"

namespace app {
// Per-user registry, keyed by device symbolic link and human-readable source profile.
// User-provided strings never become directory or registry path components.
class Config {
public:
    explicit Config(std::wstring root=L"Software\\CapPlayer") : root_(std::move(root)) {}
    std::wstring lastDevice() const;
    std::wstring lastProfile(const std::wstring& id) const;
    capui::Options load(const std::wstring& id, std::wstring profile) const;
    bool save(const capui::Options& options) const;
    std::wstring folder() const;
    bool folder(const std::wstring&) const;
private:
    std::wstring root_;
};
}
