#include "powermate/gesture.hpp"

#include <algorithm>
#include <cmath>

namespace powermate {

const char* to_string(const Trigger trigger) noexcept {
    switch (trigger) {
        case Trigger::RotateRight: return "rotate_right";
        case Trigger::RotateLeft: return "rotate_left";
        case Trigger::Press: return "press";
        case Trigger::DoublePress: return "double_press";
        case Trigger::TriplePress: return "triple_press";
        case Trigger::LongPress: return "long_press";
        case Trigger::PressRotateRight: return "press_rotate_right";
        case Trigger::PressRotateLeft: return "press_rotate_left";
    }
    return "unknown";
}

GestureDetector::GestureDetector(Callback callback, GestureConfig config)
    : callback_(std::move(callback)), config_(config) {
    set_config(config);
}

void GestureDetector::set_config(GestureConfig config) {
    config.multi_click_window = std::clamp(config.multi_click_window,
                                           std::chrono::milliseconds(80),
                                           std::chrono::milliseconds(1000));
    config.long_press_threshold = std::clamp(config.long_press_threshold,
                                             std::chrono::milliseconds(200),
                                             std::chrono::milliseconds(3000));
    if (!std::isfinite(config.rotation_sensitivity)) config.rotation_sensitivity = 1.0;
    config.rotation_sensitivity = std::clamp(config.rotation_sensitivity, 0.1, 5.0);
    config_ = config;
}

void GestureDetector::emit(const Trigger trigger, const int amount) {
    if (callback_) callback_(trigger, amount);
}

void GestureDetector::on_button(const bool pressed, const Clock::time_point now) {
    if (pressed == button_pressed_) return;

    if (pressed) {
        button_pressed_ = true;
        press_started_ = now;
        long_press_fired_ = false;
        press_rotate_fired_ = false;
        return;
    }

    button_pressed_ = false;
    if (press_rotate_fired_ || long_press_fired_) {
        click_count_ = 0;
        click_pending_ = false;
        return;
    }

    ++click_count_;
    click_pending_ = true;
    click_deadline_ = now + config_.multi_click_window;
}

void GestureDetector::on_rotation(const int delta, const Clock::time_point) {
    if (delta == 0) return;
    rotation_accumulator_ += static_cast<double>(delta) * config_.rotation_sensitivity;

    constexpr double threshold = 1.0;
    if (rotation_accumulator_ >= threshold) {
        const int amount = static_cast<int>(std::floor(rotation_accumulator_));
        rotation_accumulator_ -= amount;
        fire_rotation(amount);
    } else if (rotation_accumulator_ <= -threshold) {
        const int amount = static_cast<int>(std::floor(std::abs(rotation_accumulator_)));
        rotation_accumulator_ += amount;
        fire_rotation(-amount);
    }
}

void GestureDetector::fire_rotation(const int amount) {
    if (amount == 0) return;
    if (button_pressed_) {
        press_rotate_fired_ = true;
        click_pending_ = false;
        click_count_ = 0;
        emit(amount > 0 ? Trigger::PressRotateRight : Trigger::PressRotateLeft,
             std::abs(amount));
    } else {
        emit(amount > 0 ? Trigger::RotateRight : Trigger::RotateLeft,
             std::abs(amount));
    }
}

void GestureDetector::update(const Clock::time_point now) {
    if (button_pressed_ && !long_press_fired_ && !press_rotate_fired_ &&
        now - press_started_ >= config_.long_press_threshold) {
        long_press_fired_ = true;
        click_pending_ = false;
        click_count_ = 0;
        emit(Trigger::LongPress, 0);
    }

    if (click_pending_ && !button_pressed_ && now >= click_deadline_) {
        click_pending_ = false;
        switch (click_count_) {
            case 1: emit(Trigger::Press, 0); break;
            case 2: emit(Trigger::DoublePress, 0); break;
            default: if (click_count_ >= 3) emit(Trigger::TriplePress, 0); break;
        }
        click_count_ = 0;
    }
}

void GestureDetector::reset() noexcept {
    button_pressed_ = false;
    long_press_fired_ = false;
    press_rotate_fired_ = false;
    click_pending_ = false;
    click_count_ = 0;
    rotation_accumulator_ = 0.0;
    press_started_ = {};
    click_deadline_ = {};
}

} // namespace powermate
