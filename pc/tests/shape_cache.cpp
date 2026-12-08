#include "shape_cache.hpp"

#include <cstdio>

int main() {
    gmMachine machine;
    ShapePointCache cache;
    auto* shape = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "shape", gmVariable(shape));
    auto* points = machine.AllocTableObject();
    auto* vertex = machine.AllocTableObject();
    shape->Set(&machine, "points", gmVariable(points));
    points->Set(&machine, 0, gmVariable(vertex));
    vertex->Set(&machine, "x", gmVariable(3));
    vertex->Set(&machine, "y", gmVariable(4.5f));
    vertex->Set(&machine, "z", gmVariable(2));
    auto check = [&](int type, float x, float y, float z) {
        const auto& mesh = cache.get(&machine, shape);
        if (mesh.type == type && mesh.xy == std::vector<float>{x, y} &&
            mesh.z == std::vector<float>{z}) return true;
        std::fprintf(stderr, "Shape cache failed to reflect a geometry change\n");
        return false;
    };
    if (!check(6, 3, 4.5f, 2) || !check(6, 3, 4.5f, 2)) return 1;
    cache.beginFrame();
    if (machine.ExecuteString("shape.points[0].x = -7;") != 0) return 1;
    machine.Execute(0);
    if (!check(6, -7, 4.5f, 2)) return 1;
    auto* replacement = machine.AllocTableObject();
    replacement->Set(&machine, "y", gmVariable(9));
    points->Set(&machine, 0, gmVariable(replacement));
    machine.CollectGarbage(true);
    if (!check(6, 0, 9, 0)) return 1;
    shape->Set(&machine, "type", gmVariable(5));
    if (!check(5, 0, 9, 0)) return 1;
    shape->Set(&machine, "points", gmVariable::s_null);
    machine.CollectGarbage(true);
    if (!cache.get(&machine, shape).xy.empty()) return 1;
    points = machine.AllocTableObject();
    vertex = machine.AllocTableObject();
    shape->Set(&machine, "points", gmVariable(points));
    points->Set(&machine, 0, gmVariable(vertex));
    vertex->Set(&machine, "x", gmVariable(1));
    if (!check(5, 1, 0, 0)) return 1;
    machine.GetGlobals()->Set(&machine, "shape", gmVariable::s_null);
    machine.CollectGarbage(true);
    shape = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "shape", gmVariable(shape));
    if (!cache.get(&machine, shape).xy.empty()) return 1;
    shape->Set(&machine, "points", gmVariable(machine.AllocTableObject()));
    cache.beginFrame();
    cache.beginFrame();
    machine.CollectGarbage(true);
    if (!cache.get(&machine, shape).xy.empty()) return 1;
    return 0;
}
