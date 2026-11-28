#include "powermate/gesture.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using namespace std::chrono_literals;
using powermate::GestureDetector;
using powermate::GestureConfig;
using powermate::Trigger;

struct Event { Trigger trigger; int amount; };

static void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

int main() {
    std::vector<Event> events;
    GestureDetector detector([&](Trigger t, int n) { events.push_back({t, n}); });
    auto t = GestureDetector::Clock::time_point{};

    detector.on_rotation(2, t);
    require(events.size() == 1 && events.back().trigger == Trigger::RotateRight && events.back().amount == 2,
            "clockwise rotation is emitted with accumulated delta");
    events.clear();

    detector.on_rotation(-3, t);
    require(events.size() == 1 && events.back().trigger == Trigger::RotateLeft && events.back().amount == 3,
            "counter-clockwise rotation is emitted");
    events.clear();

    detector.on_button(true, t);
    detector.on_button(false, t + 30ms);
    detector.update(t + 281ms);
    require(events.size() == 1 && events[0].trigger == Trigger::Press, "single press detected after click window");
    events.clear();

    detector.on_button(true, t + 400ms);
    detector.on_button(false, t + 430ms);
    detector.on_button(true, t + 500ms);
    detector.on_button(false, t + 530ms);
    detector.update(t + 781ms);
    require(events.size() == 1 && events[0].trigger == Trigger::DoublePress, "double press detected");
    events.clear();

    detector.on_button(true, t + 900ms);
    detector.on_button(false, t + 920ms);
    detector.on_button(true, t + 970ms);
    detector.on_button(false, t + 990ms);
    detector.on_button(true, t + 1040ms);
    detector.on_button(false, t + 1060ms);
    detector.update(t + 1311ms);
    require(events.size() == 1 && events[0].trigger == Trigger::TriplePress, "triple press detected");
    events.clear();

    detector.on_button(true, t + 1500ms);
    detector.update(t + 2001ms);
    require(events.size() == 1 && events[0].trigger == Trigger::LongPress, "long press detected");
    detector.on_button(false, t + 2010ms);
    detector.update(t + 2300ms);
    require(events.size() == 1, "long press release does not become click");
    events.clear();

    detector.on_button(true, t + 2500ms);
    detector.on_rotation(2, t + 2520ms);
    detector.on_button(false, t + 2540ms);
    detector.update(t + 2800ms);
    require(events.size() == 1 && events[0].trigger == Trigger::PressRotateRight,
            "press plus clockwise rotation suppresses click");
    events.clear();

    detector.on_button(true, t + 3000ms);
    detector.reset();
    detector.update(t + 4000ms);
    require(events.empty(), "reset clears half-finished press safely");

    GestureConfig scaled;
    scaled.rotation_sensitivity = 0.5;
    detector.set_config(scaled);
    detector.on_rotation(1, t + 5000ms);
    require(events.empty(), "rotation sensitivity accumulates sub-threshold movement");
    detector.on_rotation(1, t + 5010ms);
    require(events.size() == 1 && events[0].amount == 1, "rotation accumulator crosses threshold");

    std::cout << "PASS: 9 gesture regression cases\n";
    return 0;
}
