#pragma once

#include <array>
#include <cstddef>

struct DirectionalInput {
    enum Direction { Left, Right, Up, Down, Count };
    enum Source { Keyboard, Buttons, Hat, Stick, SourceCount };
    using State = std::array<bool, Count>;

    std::array<State, SourceCount> sources{};
    State held{};

    static constexpr float kStickPress = 0.5f;
    static constexpr float kStickRelease = 0.35f;

    // Digital stick directions with hysteresis, so a noisy stick resting near
    // the threshold cannot chatter press/release events into menus.
    static State stick(float x, float y, const State& previous = {}) {
        auto held = [&](float value, Direction direction) {
            return value > (previous[direction] ? kStickRelease : kStickPress);
        };
        return {held(-x, Left), held(x, Right), held(y, Up), held(-y, Down)};
    }

    template <class Dispatch>
    void update(Source source, State state, Dispatch dispatch) {
        sources[source] = state;
        State next{};
        for (const auto& input : sources)
            for (std::size_t i = 0; i < next.size(); ++i) next[i] = next[i] || input[i];
        const State previous = held;
        held = next;
        // Publish the complete state before callbacks, including direction reversals.
        for (std::size_t i = 0; i < next.size(); ++i)
            if (previous[i] != next[i]) dispatch(i, next[i]);
    }
};
