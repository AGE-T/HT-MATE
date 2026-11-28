#pragma once
#ifdef _WIN32
#include "powermate/audio_wasapi.hpp"
#include <nlohmann/json.hpp>
#include <string>

namespace powermate {
class Win32Actions {
public:
    explicit Win32Actions(AudioWasapi& audio) : audio_(audio) {}
    void execute(const nlohmann::json& action, int amount);
private:
    void send_shortcut(const std::wstring& shortcut);
    void send_key(WORD virtual_key, bool key_up = false);
    AudioWasapi& audio_;
};
std::wstring active_process_name();
std::wstring widen_utf8(const std::string& value);
std::string narrow_utf8(const std::wstring& value);
}
#endif
