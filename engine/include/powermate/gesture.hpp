#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

namespace powermate {

enum class Trigger {
    RotateRight,
    RotateLeft,
    Press,
    DoublePress,
    TriplePress,
    LongPress,
    PressRotateRight,
    PressRotateLeft
};

const char* to_string(Trigger trigger) noexcept;

struct GestureConfig {
    std::chrono::milliseconds multi_click_window{250};
    std::chrono::milliseconds long_press_threshold{500};
    double rotation_sensitivity{1.0};
};

class GestureDetector {
public:
    using Clock = std::chrono::steady_clock;
    using Callback = std::function<void(Trigger, int)>;

    explicit GestureDetector(Callback callback, GestureConfig config = {});

    void set_config(GestureConfig config);
    void on_button(bool pressed, Clock::time_point now = Clock::now());
    void on_rotation(int delta, Clock::time_point now = Clock::now());
    void update(Clock::time_point now = Clock::now());
    void reset() noexcept;

private:
    void fire_rotation(int amount);
    void emit(Trigger trigger, int amount = 0);

    Callback callback_;
    GestureConfig config_;
    bool button_pressed_{false};
    bool long_press_fired_{false};
    bool press_rotate_fired_{false};
    bool click_pending_{false};
    unsigned click_count_{0};
    double rotation_accumulator_{0.0};
    Clock::time_point press_started_{};
    Clock::time_point click_deadline_{};
};

} // namespace powermate
