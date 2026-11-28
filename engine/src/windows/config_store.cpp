#ifdef _WIN32
#include "powermate/config_store.hpp"
#include "powermate/actions_win32.hpp"

#include <windows.h>
#include <shlobj.h>
#include <fstream>
#include <cmath>
#include <set>
#include <string>

namespace powermate {
namespace {
using json = nlohmann::json;

json merge_objects(json base, const json& overlay) {
    if (!base.is_object() || !overlay.is_object()) return overlay;
    for (auto it = overlay.begin(); it != overlay.end(); ++it) {
        if (base.contains(it.key()) && base[it.key()].is_object() && it.value().is_object()) {
            base[it.key()] = merge_objects(std::move(base[it.key()]), it.value());
        } else {
            base[it.key()] = it.value();
        }
    }
    return base;
}

bool numeric_between(const json& value, const double minimum, const double maximum) {
    if (!value.is_number()) return false;
    const double number = value.get<double>();
    return std::isfinite(number) && number >= minimum && number <= maximum;
}

bool validate_config(const json& value, std::string& reason) {
    if (!value.is_object()) { reason = "Configuration root must be an object"; return false; }
    for (const char* key : {"timing", "led", "profiles"}) {
        if (!value.contains(key) || !value[key].is_object()) {
            reason = std::string("Configuration section is missing or invalid: ") + key;
            return false;
        }
    }
    if (!value["profiles"].contains("default") || !value["profiles"]["default"].is_object()) {
        reason = "A default profile is required";
        return false;
    }
    if (value.contains("start_with_windows") && !value["start_with_windows"].is_boolean()) {
        reason = "start_with_windows must be a boolean";
        return false;
    }

    const auto& timing = value["timing"];
    const auto multi_click = timing.value("multi_click_ms", json(250));
    const auto long_press = timing.value("long_press_ms", json(500));
    if (!multi_click.is_number_integer() || !long_press.is_number_integer() ||
        !numeric_between(multi_click, 80, 1000) ||
        !numeric_between(long_press, 200, 3000) ||
        !numeric_between(timing.value("rotate_sensitivity", json(1.0)), 0.1, 5.0)) {
        reason = "Timing values are outside the supported range";
        return false;
    }

    const auto& led = value["led"];
    const auto mode = led.value("mode", std::string("volume"));
    if (mode != "off" && mode != "solid" && mode != "pulse" && mode != "flash" && mode != "volume") {
        reason = "Unsupported LED mode";
        return false;
    }
    const auto pulse_speed = led.value("pulse_speed", json(255));
    const auto flash_on = led.value("flash_on_ms", json(200));
    const auto flash_off = led.value("flash_off_ms", json(800));
    if (!numeric_between(led.value("brightness", json(1.0)), 0.0, 1.0) ||
        !pulse_speed.is_number_integer() || !flash_on.is_number_integer() || !flash_off.is_number_integer() ||
        !numeric_between(pulse_speed, 0, 510) ||
        !numeric_between(led.value("fade_delay", json(1.0)), 0.0, 30.0) ||
        !numeric_between(led.value("fade_speed", json(1.0)), 0.05, 30.0) ||
        !numeric_between(flash_on, 10, 10000) ||
        !numeric_between(flash_off, 10, 10000)) {
        reason = "LED values are outside the supported range";
        return false;
    }

    static const std::set<std::string> triggers = {
        "rotate_right", "rotate_left", "press", "double_press", "triple_press",
        "long_press", "press_rotate_right", "press_rotate_left"
    };
    if (value["profiles"].size() > 128) { reason = "Too many application profiles"; return false; }

    static const std::set<std::string> actions = {
        "none", "volume_up", "volume_down", "mute", "mic_mute_toggle",
        "media_play_pause", "media_next", "media_prev", "scroll_up", "scroll_down",
        "key", "macro", "launch"
    };
    for (auto profile = value["profiles"].begin(); profile != value["profiles"].end(); ++profile) {
        if (profile.key().empty() || profile.key().size() > 260 || !profile.value().is_object()) {
            reason = "Profile name or profile structure is invalid";
            return false;
        }
        if (profile.value().size() > 8) { reason = "A profile contains too many bindings"; return false; }
        for (auto binding = profile.value().begin(); binding != profile.value().end(); ++binding) {
            if (!triggers.contains(binding.key()) || !binding.value().is_object() ||
                !binding.value().contains("action") || !binding.value()["action"].is_string()) {
                reason = "A profile binding has an invalid trigger or action structure";
                return false;
            }
            const std::string action = binding.value()["action"].get<std::string>();
            if (!actions.contains(action)) { reason = "Unsupported action: " + action; return false; }
            const auto& item = binding.value();
            if (action == "volume_up" || action == "volume_down") {
                if (!numeric_between(item.value("amount", json(0.04)), 0.001, 1.0)) {
                    reason = "Volume action amount must be between 0.001 and 1.0"; return false;
                }
            } else if (action == "scroll_up" || action == "scroll_down") {
                const auto scroll_amount = item.value("amount", json(3));
                if (!scroll_amount.is_number_integer() || !numeric_between(scroll_amount, 1, 100)) {
                    reason = "Scroll action amount must be between 1 and 100"; return false;
                }
            } else if (action == "key") {
                if (!item.contains("keys") || !item["keys"].is_string() || item["keys"].get<std::string>().empty() || item["keys"].get<std::string>().size() > 128) {
                    reason = "Keyboard shortcut is missing or too long"; return false;
                }
            } else if (action == "macro") {
                if (!item.contains("sequence") || !item["sequence"].is_array() || item["sequence"].size() > 3) {
                    reason = "Macro must contain no more than three steps"; return false;
                }
                for (const auto& step : item["sequence"]) {
                    if (!step.is_string() || step.get<std::string>().empty() || step.get<std::string>().size() > 128) {
                        reason = "Macro contains an invalid shortcut"; return false;
                    }
                }
            } else if (action == "launch") {
                if (!item.contains("path") || !item["path"].is_string() || item["path"].get<std::string>().size() > 2048) {
                    reason = "Launch target is missing or too long"; return false;
                }
            }
        }
    }
    return true;
}

std::filesystem::path config_path() {
    // Use the user-scoped environment path so initialization does not depend on
    // COM apartment state or the process working directory (which may be System32).
    const DWORD required = GetEnvironmentVariableW(L"APPDATA", nullptr, 0);
    if (required > 1 && required < 32768) {
        std::wstring roaming(static_cast<size_t>(required), L'\0');
        const DWORD written = GetEnvironmentVariableW(L"APPDATA", roaming.data(), required);
        if (written > 0 && written < required) {
            roaming.resize(written);
            return std::filesystem::path(roaming) / L"GriffinPowerMate" / L"config.json";
        }
    }
    return std::filesystem::temp_directory_path() / L"GriffinPowerMate" / L"config.json";
}
}

nlohmann::json ConfigStore::defaults() {
    return nlohmann::json{
        {"schema_version", 1},
        {"timing", {{"multi_click_ms", 250}, {"long_press_ms", 500}, {"rotate_sensitivity", 1.0}}},
        {"led", {{"mode", "volume"}, {"brightness", 1.0}, {"pulse_speed", 255},
                  {"flash_on_ms", 200}, {"flash_off_ms", 800}, {"fade_speed", 1.0}, {"fade_delay", 1.0}}},
        {"start_with_windows", false},
        {"profiles", {
            {"default", {
                {"rotate_right", {{"action", "volume_up"}, {"amount", 0.04}}},
                {"rotate_left", {{"action", "volume_down"}, {"amount", 0.04}}},
                {"press", {{"action", "mute"}}},
                {"double_press", {{"action", "media_play_pause"}}},
                {"triple_press", {{"action", "media_next"}}},
                {"long_press", {{"action", "mic_mute_toggle"}}},
                {"press_rotate_right", {{"action", "scroll_down"}, {"amount", 3}}},
                {"press_rotate_left", {{"action", "scroll_up"}, {"amount", 3}}}
            }},
            {"spotify.exe", {
                {"press", {{"action", "key"}, {"keys", "space"}}},
                {"double_press", {{"action", "key"}, {"keys", "ctrl+right"}}},
                {"triple_press", {{"action", "key"}, {"keys", "ctrl+left"}}}
            }}
        }}
    };
}

ConfigStore::ConfigStore() : path_(config_path()), config_(defaults()) { load_or_create(); }

bool ConfigStore::load_or_create() {
    std::error_code ec;
    std::filesystem::create_directories(path_.parent_path(), ec);
    if (ec) return false;
    if (!std::filesystem::exists(path_, ec)) {
        std::string error;
        return save_atomic(config_, error);
    }
    try {
        const auto file_size = std::filesystem::file_size(path_, ec);
        if (ec || file_size > 1024 * 1024) throw std::runtime_error("Configuration file exceeds the 1 MiB safety limit");
        std::ifstream input(path_, std::ios::binary);
        if (!input) throw std::runtime_error("Configuration file could not be opened");
        nlohmann::json loaded;
        input >> loaded;
        std::string reason;
        auto normalized = merge_objects(defaults(), loaded);
        if (!validate_config(normalized, reason)) throw std::runtime_error(reason);
        const bool migrated = normalized != loaded;
        {
            std::lock_guard lock(mutex_);
            config_ = std::move(normalized);
        }
        if (migrated) {
            std::string error;
            if (!save_atomic(config_, error)) return false;
        }
        return true;
    } catch (...) {
        // Preserve the malformed file for diagnosis and recreate safe defaults.
        const auto bad_path = path_.wstring() + L".invalid";
        MoveFileExW(path_.c_str(), bad_path.c_str(), MOVEFILE_REPLACE_EXISTING);
        config_ = defaults();
        std::string error;
        return save_atomic(config_, error);
    }
}

nlohmann::json ConfigStore::snapshot() const {
    std::lock_guard lock(mutex_);
    return config_;
}

bool ConfigStore::save_atomic(const nlohmann::json& value, std::string& error) const {
    try {
        std::error_code ec;
        std::filesystem::create_directories(path_.parent_path(), ec);
        if (ec) { error = "Cannot create application data folder"; return false; }
        auto temp = path_; temp += L".tmp";
        {
            std::ofstream output(temp, std::ios::binary | std::ios::trunc);
            output << value.dump(2) << '\n';
            output.flush();
            if (!output.good()) { error = "Cannot write configuration"; return false; }
        }
        if (!MoveFileExW(temp.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            error = "Atomic configuration replacement failed: " + std::to_string(GetLastError());
            return false;
        }
        return true;
    } catch (const std::exception& ex) { error = ex.what(); return false; }
}

bool ConfigStore::replace(nlohmann::json value, std::string& error) {
    if (!value.is_object()) { error = "Invalid configuration payload"; return false; }
    if (value.dump().size() > 1024 * 1024) { error = "Configuration exceeds the 1 MiB safety limit"; return false; }
    auto normalized = merge_objects(defaults(), value);
    if (!validate_config(normalized, error)) return false;
    if (!save_atomic(normalized, error)) return false;
    std::lock_guard lock(mutex_);
    config_ = std::move(normalized);
    return true;
}

nlohmann::json ConfigStore::effective_profile(const std::wstring& process_name) const {
    const auto name = narrow_utf8(process_name);
    std::lock_guard lock(mutex_);
    const auto profiles = config_.value("profiles", nlohmann::json::object());
    nlohmann::json result = profiles.value("default", nlohmann::json::object());
    if (!result.is_object()) result = nlohmann::json::object();
    if (!name.empty() && profiles.contains(name) && name != "default" && profiles[name].is_object()) {
        for (auto it = profiles[name].begin(); it != profiles[name].end(); ++it) result[it.key()] = it.value();
    }
    return result;
}
}
#endif
