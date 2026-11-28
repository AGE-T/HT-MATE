#ifdef _WIN32
#include "powermate/actions_win32.hpp"

#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cwctype>
#include <iterator>
#include <sstream>
#include <vector>

namespace powermate {
std::wstring widen_utf8(const std::string& value) {
    if (value.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring result(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), size);
    return result;
}

std::string narrow_utf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), size, nullptr, nullptr);
    return result;
}

std::wstring active_process_name() {
    const HWND hwnd = GetForegroundWindow();
    if (!hwnd) return {};
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) return {};
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t path[32768]{};
    DWORD length = static_cast<DWORD>(std::size(path));
    const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    if (!ok || length == 0) return {};
    std::wstring name(path, length);
    const auto slash = name.find_last_of(L"\\/");
    if (slash != std::wstring::npos) name.erase(0, slash + 1);
    std::transform(name.begin(), name.end(), name.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return name;
}

namespace {
WORD key_code(const std::wstring& name) {
    if (name == L"space") return VK_SPACE;
    if (name == L"enter" || name == L"return") return VK_RETURN;
    if (name == L"esc" || name == L"escape") return VK_ESCAPE;
    if (name == L"tab") return VK_TAB;
    if (name == L"backspace") return VK_BACK;
    if (name == L"delete" || name == L"del") return VK_DELETE;
    if (name == L"insert") return VK_INSERT;
    if (name == L"home") return VK_HOME;
    if (name == L"end") return VK_END;
    if (name == L"pageup" || name == L"page_up") return VK_PRIOR;
    if (name == L"pagedown" || name == L"page_down") return VK_NEXT;
    if (name == L"up") return VK_UP;
    if (name == L"down") return VK_DOWN;
    if (name == L"left") return VK_LEFT;
    if (name == L"right") return VK_RIGHT;
    if (name == L"volumeup") return VK_VOLUME_UP;
    if (name == L"volumedown") return VK_VOLUME_DOWN;
    if (name == L"volumemute") return VK_VOLUME_MUTE;
    if (name == L"playpause") return VK_MEDIA_PLAY_PAUSE;
    if (name == L"medianext") return VK_MEDIA_NEXT_TRACK;
    if (name == L"mediaprev") return VK_MEDIA_PREV_TRACK;
    if (name.size() >= 2 && name[0] == L'f') {
        try {
            const int n = std::stoi(name.substr(1));
            if (n >= 1 && n <= 24) return static_cast<WORD>(VK_F1 + n - 1);
        } catch (...) {}
    }
    if (name.size() == 1) {
        const SHORT mapped = VkKeyScanW(name[0]);
        if (mapped != -1) return LOBYTE(mapped);
    }
    return 0;
}

std::vector<std::wstring> split_plus(const std::wstring& value) {
    std::vector<std::wstring> parts;
    std::wistringstream stream(value);
    std::wstring part;
    while (std::getline(stream, part, L'+')) {
        const auto begin = part.find_first_not_of(L" \t");
        if (begin == std::wstring::npos) continue;
        const auto end = part.find_last_not_of(L" \t");
        part = part.substr(begin, end - begin + 1);
        std::transform(part.begin(), part.end(), part.begin(),
                       [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        parts.push_back(std::move(part));
    }
    return parts;
}
}

void Win32Actions::send_key(const WORD virtual_key, const bool key_up) {
    if (virtual_key == 0) return;
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = virtual_key;
    input.ki.dwFlags = key_up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &input, sizeof(INPUT));
}

void Win32Actions::send_shortcut(const std::wstring& shortcut) {
    const auto parts = split_plus(shortcut);
    if (parts.empty()) return;
    std::vector<WORD> keys;
    for (const auto& part : parts) {
        WORD vk = 0;
        if (part == L"ctrl" || part == L"control") vk = VK_CONTROL;
        else if (part == L"shift") vk = VK_SHIFT;
        else if (part == L"alt") vk = VK_MENU;
        else if (part == L"win" || part == L"meta") vk = VK_LWIN;
        else vk = key_code(part);
        if (vk != 0) keys.push_back(vk);
    }
    if (keys.empty()) return;
    for (const WORD key : keys) send_key(key, false);
    for (auto it = keys.rbegin(); it != keys.rend(); ++it) send_key(*it, true);
}

void Win32Actions::execute(const nlohmann::json& action, const int amount) {
    if (!action.is_object()) return;
    const std::string kind = action.value("action", "none");
    const float scale = static_cast<float>(action.value("amount", 0.04));
    if (kind == "volume_up") {
        const float value = audio_.volume(); audio_.set_volume(value + scale * static_cast<float>(amount == 0 ? 1 : amount));
    } else if (kind == "volume_down") {
        const float value = audio_.volume(); audio_.set_volume(value - scale * static_cast<float>(amount == 0 ? 1 : amount));
    } else if (kind == "mute") {
        audio_.toggle_mute();
    } else if (kind == "mic_mute_toggle") {
        audio_.toggle_microphone_mute();
    } else if (kind == "media_play_pause") {
        send_key(VK_MEDIA_PLAY_PAUSE);
    } else if (kind == "media_next") {
        send_key(VK_MEDIA_NEXT_TRACK);
    } else if (kind == "media_prev") {
        send_key(VK_MEDIA_PREV_TRACK);
    } else if (kind == "scroll_up" || kind == "scroll_down") {
        const int lines = action.value("amount", 3);
        INPUT input{}; input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_WHEEL;
        input.mi.mouseData = static_cast<DWORD>((kind == "scroll_up" ? 1 : -1) * lines * WHEEL_DELTA * (amount == 0 ? 1 : amount));
        SendInput(1, &input, sizeof(INPUT));
    } else if (kind == "key") {
        send_shortcut(widen_utf8(action.value("keys", std::string{})));
    } else if (kind == "macro") {
        if (action.contains("sequence") && action["sequence"].is_array()) {
            for (const auto& item : action["sequence"]) {
                if (item.is_string()) {
                    send_shortcut(widen_utf8(item.get<std::string>()));
                    Sleep(50);
                }
            }
        }
    } else if (kind == "launch") {
        const auto path = widen_utf8(action.value("path", std::string{}));
        if (!path.empty()) ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}
} // namespace powermate
#endif
