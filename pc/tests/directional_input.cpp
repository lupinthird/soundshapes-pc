#include "directional_input.hpp"

#include <cstdio>
#include <utility>
#include <vector>

int main() {
    using Input = DirectionalInput;
    Input input;
    std::vector<std::pair<std::size_t, bool>> events;
    auto update = [&](Input::Source source, Input::State state) {
        input.update(source, state, [&](std::size_t direction, bool down) {
            events.emplace_back(direction, down);
        });
    };
    auto expect = [&](Input::State held, std::vector<std::pair<std::size_t, bool>> expected) {
        const bool ok = input.held == held && events == expected;
        if (!ok) std::fprintf(stderr, "Unexpected held directions or press/release callbacks\n");
        events.clear();
        return ok;
    };

    update(Input::Stick, Input::stick(0, 0.9f));
    if (!expect({false, false, true, false}, {{Input::Up, true}})) return 1;
    update(Input::Stick, Input::stick(0, 0.4f, input.sources[Input::Stick]));
    if (!expect({false, false, true, false}, {})) return 1;
    update(Input::Stick, Input::stick(0.05f, 0.1f, input.sources[Input::Stick]));
    if (!expect({}, {{Input::Up, false}})) return 1;
    update(Input::Stick, Input::stick(0, 0.4f, input.sources[Input::Stick]));
    if (!expect({}, {})) return 1;
    update(Input::Stick, Input::stick(0.2f, -0.2f));
    if (!expect({}, {})) return 1;

    update(Input::Stick, Input::stick(-1, -1));
    if (!expect({true, false, false, true}, {{Input::Left, true}, {Input::Down, true}})) return 1;
    update(Input::Stick, Input::stick(-1, -1));
    if (!expect({true, false, false, true}, {})) return 1;
    update(Input::Stick, Input::stick(1, 1));
    if (!expect({false, true, true, false},
                {{Input::Left, false}, {Input::Right, true}, {Input::Up, true}, {Input::Down, false}})) return 1;
    update(Input::Stick, {});
    if (!expect({}, {{Input::Right, false}, {Input::Up, false}})) return 1;

    for (auto source : {Input::Keyboard, Input::Buttons, Input::Hat}) {
        update(source, {false, false, false, true});
        if (!expect({false, false, false, true}, {{Input::Down, true}})) return 1;
        update(Input::Stick, Input::stick(0, -1));
        if (!expect({false, false, false, true}, {})) return 1;
        update(Input::Stick, {});
        if (!expect({false, false, false, true}, {})) return 1;
        update(source, {});
        if (!expect({}, {{Input::Down, false}})) return 1;

        update(Input::Stick, Input::stick(0, 1));
        if (!expect({false, false, true, false}, {{Input::Up, true}})) return 1;
        update(source, {false, false, true, false});
        update(source, {});
        if (!expect({false, false, true, false}, {})) return 1;
        update(Input::Stick, {});
        if (!expect({}, {{Input::Up, false}})) return 1;
    }

    bool published = true;
    input.update(Input::Stick, Input::stick(1, 1), [&](std::size_t, bool) {
        published = published && input.held == Input::State{false, true, true, false};
    });
    return published ? 0 : 1;
}
