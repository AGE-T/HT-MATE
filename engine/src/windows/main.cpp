#ifdef _WIN32
#include "powermate/actions_win32.hpp"
#include "powermate/audio_wasapi.hpp"
#include "powermate/config_store.hpp"
#include "powermate/gesture.hpp"
#include "powermate/usb_winusb.hpp"

#include <windows.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

class Runtime {
public:
    Runtime() = default;

    int run() {
        emit({{"type", "status"}, {"state", "starting"}, {"message", "Native engine starting"}});
        worker_ = std::thread([this] { worker_loop(); });
        ipc_loop();
        running_.store(false);
        if (worker_.joinable()) worker_.join();
        return 0;
    }

private:
    void emit(const json& value) {
        const std::string line = value.dump() + "\n";
        std::lock_guard lock(output_mutex_);
        DWORD written = 0;
        const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        if (output != nullptr && output != INVALID_HANDLE_VALUE) {
            WriteFile(output, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
        }
    }

    void ipc_loop() {
        const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
        if (input == nullptr || input == INVALID_HANDLE_VALUE) {
            running_.store(false);
            return;
        }
        std::string pending;
        char buffer[1024];
        while (running_.load()) {
            DWORD read = 0;
            if (!ReadFile(input, buffer, sizeof(buffer), &read, nullptr) || read == 0) break;
            pending.append(buffer, buffer + read);
            size_t newline = 0;
            while ((newline = pending.find('\n')) != std::string::npos) {
                std::string line = pending.substr(0, newline);
                pending.erase(0, newline + 1);
                handle_command(line);
            }
            if (pending.size() > 1024 * 1024) {
                pending.clear();
                emit({{"type", "error"}, {"message", "IPC message exceeded 1 MiB limit"}});
            }
        }
        running_.store(false);
    }

    void handle_command(const std::string& line) {
        try {
            const auto command = json::parse(line);
            const std::string type = command.value("type", std::string{});
            if (type == "get_config") {
                // The UI may subscribe after the engine's initial startup events.
                // Include a fresh device status with every config response so the
                // frontend can recover the current state after its listeners are ready.
                emit({{"type", "config"}, {"config", config_.snapshot()}});

                const bool is_connected = device_connected_.load();
                emit({
                    {"type", "status"},
                    {"state", is_connected ? "connected" : "searching"},
                    {"message", is_connected
                        ? "Griffin PowerMate connected using WinUSB"
                        : "Searching for Griffin PowerMate / WinUSB"}
                });
            } else if (type == "set_config") {
                std::string error;
                if (command.contains("config") && config_.replace(command["config"], error)) {
                    config_version_.fetch_add(1);
                    emit({{"type", "config_saved"}});
                    emit({{"type", "status"}, {"state", device_connected_.load() ? "connected" : "searching"},
                          {"message", "Configuration saved"}});
                    emit({{"type", "config"}, {"config", config_.snapshot()}});
                } else {
                    emit({{"type", "error"}, {"message", error.empty() ? "Missing config object" : error}});
                }
            } else if (type == "command") {
                const std::string value = command.value("command", std::string{});
                if (value == "pause") {
                    paused_.store(true);
                    emit({{"type", "status"}, {"state", "paused"}, {"message", "PowerMate paused"}});
                } else if (value == "resume") {
                    paused_.store(false);
                    emit({{"type", "status"}, {"state", device_connected_.load() ? "connected" : "searching"},
                          {"message", "PowerMate resumed"}});
                } else if (value == "shutdown") {
                    running_.store(false);
                } else if (value == "reconnect") {
                    reconnect_requested_.store(true);
                }
            } else if (type == "test_led") {
                const double level = std::clamp(command.value("brightness", 0.5), 0.0, 1.0);
                test_led_brightness_.store(static_cast<int>(std::lround(level * 255.0)));
                test_led_until_ms_.store(GetTickCount64() + 1500);
            }
        } catch (const std::exception& ex) {
            emit({{"type", "error"}, {"message", std::string("Invalid IPC message: ") + ex.what()}});
        }
    }

    void emit_status(const std::string& state, const std::string& message) {
        emit({{"type", "status"}, {"state", state}, {"message", message}});
    }

    void on_gesture(powermate::AudioWasapi& audio, powermate::Win32Actions& actions,
                    const powermate::Trigger trigger, const int amount) {
        if (paused_.load()) return;
        const auto process = powermate::active_process_name();
        const auto profile = config_.effective_profile(process);
        const std::string key = powermate::to_string(trigger);
        json action = json::object();
        if (profile.is_object() && profile.contains(key) && profile[key].is_object()) {
            action = profile[key];
        }
        std::string action_name = "none";
        if (action.contains("action") && action["action"].is_string()) {
            action_name = action["action"].get<std::string>();
        }
        try {
            actions.execute(action, amount);
        } catch (const std::exception& error) {
            emit({{"type", "warning"}, {"message", std::string("Action failed: ") + error.what()}});
        }
        if (action_name == "volume_up" || action_name == "volume_down" || action_name == "mute") {
            volume_changed_at_ = Clock::now();
        }
        emit({{"type", "gesture"}, {"trigger", key}, {"amount", amount},
              {"process", powermate::narrow_utf8(process)}, {"action", action_name},
              {"timestamp", GetTickCount64()}});
    }

    unsigned char calculate_led(powermate::AudioWasapi& audio, const json& config, const Clock::time_point now) {
        const auto led = config.value("led", json::object());
        const std::string mode = led.value("mode", "volume");
        const double brightness = std::clamp(led.value("brightness", 1.0), 0.0, 1.0);
        if (mode == "off") return 0;
        if (mode == "solid") return static_cast<unsigned char>(std::lround(brightness * 255.0));
        const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
        if (mode == "pulse") {
            const double speed = std::clamp(led.value("pulse_speed", 255), 0, 510);
            const double period = std::max(0.25, 3.0 - (speed / 510.0) * 2.75);
            const double phase = std::fmod(seconds, period) / period;
            const double value = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * phase);
            return static_cast<unsigned char>(std::lround(value * brightness * 255.0));
        }
        if (mode == "flash") {
            const double on_ms = std::max(10, led.value("flash_on_ms", 200));
            const double off_ms = std::max(10, led.value("flash_off_ms", 800));
            const double phase = std::fmod(seconds * 1000.0, on_ms + off_ms);
            return phase < on_ms ? 255 : 0;
        }
        // Volume tracking is deliberately best-effort: audio endpoint failures never stop USB.
        const double volume = audio.volume();
        const double delay = std::max(0.0, led.value("fade_delay", 1.0));
        const double speed = std::max(0.1, led.value("fade_speed", 1.0));
        const double elapsed = std::chrono::duration<double>(now - volume_changed_at_).count();
        const double fade = elapsed <= delay ? 1.0 : std::clamp(1.0 - (elapsed - delay) / speed, 0.0, 1.0);
        return static_cast<unsigned char>(std::lround(volume * fade * 255.0));
    }

    void worker_loop() {
        // WASAPI COM interfaces are created, used and released on this one worker
        // thread. COM apartment objects must not be destroyed on the host/main thread.
        powermate::AudioWasapi audio;
        audio.initialize();
        powermate::Win32Actions actions(audio);
        powermate::GestureDetector gesture(
            [this, &audio, &actions](powermate::Trigger trigger, int amount) {
                on_gesture(audio, actions, trigger, amount);
            });
        powermate::WinUsbDevice device;
        bool connected = false;
        auto retry_delay = std::chrono::milliseconds(500);
        auto last_led_update = Clock::now();
        int last_led_value = -1;
        auto last_config_version = config_version_.load();
        auto current_config = config_.snapshot();
        volume_changed_at_ = Clock::now();

        while (running_.load()) {
            if (config_version_.load() != last_config_version) {
                current_config = config_.snapshot();
                last_config_version = config_version_.load();
                const auto timing = current_config.value("timing", json::object());
                powermate::GestureConfig cfg;
                cfg.multi_click_window = std::chrono::milliseconds(std::clamp(timing.value("multi_click_ms", 250), 80, 1000));
                cfg.long_press_threshold = std::chrono::milliseconds(std::clamp(timing.value("long_press_ms", 500), 200, 3000));
                cfg.rotation_sensitivity = timing.value("rotate_sensitivity", 1.0);
                gesture.set_config(cfg);
            }

            if (!device.is_open()) {
                std::wstring diagnostic;
                if (device.open(diagnostic)) {
                    connected = true;
                    search_announced_ = false;
                    device_connected_.store(true);
                    gesture.reset();
                    retry_delay = std::chrono::milliseconds(500);
                    last_led_value = -1;
                    emit_status("connected", "Griffin PowerMate connected");
                } else {
                    if (connected) {
                        emit_status("disconnected", "PowerMate disconnected; reconnecting");
                    } else if (!search_announced_) {
                        const auto detail = powermate::narrow_utf8(diagnostic);
                        emit_status("searching", detail.empty() ? "Looking for Griffin PowerMate / WinUSB" : detail);
                        search_announced_ = true;
                    }
                    connected = false;
                    device_connected_.store(false);
                    // Interruptible retry delay so a parent shutdown never waits
                    // through the full exponential backoff period.
                    const auto until = Clock::now() + retry_delay;
                    while (running_.load() && Clock::now() < until) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    }
                    retry_delay = std::min(retry_delay * 2, std::chrono::milliseconds(5000));
                    continue;
                }
            }

            if (reconnect_requested_.exchange(false)) {
                device.close();
                gesture.reset();
                connected = false;
                device_connected_.store(false);
                search_announced_ = true;
                emit_status("searching", "Reconnecting to Griffin PowerMate");
                continue;
            }

            const auto result = device.read_report(50);
            const auto now = Clock::now();
            if (result.kind == powermate::UsbReadKind::Data) {
                const bool button = (result.report[0] & 0x01U) != 0;
                int delta = static_cast<int>(result.report[1]);
                if (delta > 127) delta -= 256;
                gesture.on_button(button, now);
                gesture.on_rotation(delta, now);
            } else if (result.kind == powermate::UsbReadKind::Disconnected || result.kind == powermate::UsbReadKind::Error) {
                const auto error = result.error_code;
                device.close();
                gesture.reset(); // Avoid ghost clicks after unplug/replug.
                connected = false;
                device_connected_.store(false);
                last_led_value = -1;
                emit_status("disconnected", "USB transfer failed; reconnecting (Win32 error " + std::to_string(error) + ")");
                search_announced_ = true;
                continue;
            }
            gesture.update(now);

            if (now - last_led_update >= std::chrono::milliseconds(50)) {
                int led_value = -1;
                if (GetTickCount64() < test_led_until_ms_.load()) led_value = test_led_brightness_.load();
                else led_value = static_cast<int>(calculate_led(audio, current_config, now));
                if (led_value != last_led_value) {
                    if (!device.write_led(static_cast<unsigned char>(std::clamp(led_value, 0, 255)), 500)) {
                        device.close();
                        gesture.reset();
                        connected = false;
                        device_connected_.store(false);
                        last_led_value = -1;
                        emit_status("disconnected", "LED write failed; reconnecting");
                        search_announced_ = true;
                        continue;
                    }
                    last_led_value = led_value;
                }
                last_led_update = now;
            }
        }

        device.close();
        device_connected_.store(false);
        emit_status("stopped", "Native engine stopped");
    }

    powermate::ConfigStore config_;
    std::atomic<bool> running_{true};
    std::atomic<bool> paused_{false};
    std::atomic<bool> device_connected_{false};
    std::atomic<bool> reconnect_requested_{false};
    std::atomic<unsigned long long> test_led_until_ms_{0};
    std::atomic<int> test_led_brightness_{0};
    std::atomic<unsigned long long> config_version_{0};
    std::mutex output_mutex_;
    std::thread worker_;
    Clock::time_point volume_changed_at_{Clock::now()};
    bool search_announced_{false};
};
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    try {
        Runtime runtime;
        return runtime.run();
    } catch (...) {
        return 1;
    }
}
#endif
