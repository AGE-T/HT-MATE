#pragma once
#ifdef _WIN32
#include <nlohmann/json.hpp>
#include <filesystem>
#include <mutex>
#include <string>

namespace powermate {
class ConfigStore {
public:
    ConfigStore();
    nlohmann::json snapshot() const;
    bool replace(nlohmann::json value, std::string& error);
    nlohmann::json effective_profile(const std::wstring& process_name) const;
    const std::filesystem::path& path() const noexcept { return path_; }
private:
    static nlohmann::json defaults();
    bool load_or_create();
    bool save_atomic(const nlohmann::json& value, std::string& error) const;
    mutable std::mutex mutex_;
    nlohmann::json config_;
    std::filesystem::path path_;
};
}
#endif
