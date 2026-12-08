#pragma once

#include "gmMachine.h"
#include "gmTableObject.h"
#include "gmThread.h"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>

class ShapePointCache {
public:
    struct Points {
        int type = 6;
        std::vector<float> xy, z;
    };

    void beginFrame() {
        std::erase_if(entries_, [&](const auto& entry) { return entry.second.frame != frame_; });
        ++frame_;
    }

    const Points& get(gmMachine* machine, gmTableObject* shape) {
        auto& entry = entries_[shape];
        entry.frame = frame_;
        // Check parents before dereferencing children: unchanged parent stamps guarantee
        // those references are still live. Stamps also distinguish recycled VM addresses.
        if (entry.shapeStamp == shape->GetStamp() &&
            (!entry.table || entry.tableStamp == entry.table->GetStamp()) &&
            std::all_of(entry.vertices.begin(), entry.vertices.end(),
                        [](const auto& vertex) { return vertex.first->GetStamp() == vertex.second; }))
            return entry.points;

        entry.shapeStamp = shape->GetStamp();
        const gmVariable type = shape->Get(machine, "type");
        entry.points.type = type.m_type == GM_INT ? type.m_value.m_int : (int)number(type, 6);
        entry.points.xy.clear();
        entry.points.z.clear();
        entry.vertices.clear();
        const gmVariable value = shape->Get(machine, "points");
        entry.table = value.m_type == GM_TABLE ?
            (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref) : nullptr;
        if (!entry.table) return entry.points;
        entry.tableStamp = entry.table->GetStamp();
        const int count = entry.table->Count();
        entry.points.xy.reserve(count * 2);
        entry.points.z.reserve(count);
        entry.vertices.reserve(count);
        for (int i = 0; i < count; ++i) {
            const gmVariable value = entry.table->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* vertex = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
            entry.vertices.emplace_back(vertex, vertex->GetStamp());
            entry.points.xy.push_back(number(vertex->Get(machine, "x"), 0));
            entry.points.xy.push_back(number(vertex->Get(machine, "y"), 0));
            entry.points.z.push_back(number(vertex->Get(machine, "z"), 0));
        }
        return entry.points;
    }

private:
    static float number(const gmVariable& value, float fallback) {
        if (value.m_type == GM_FLOAT) return value.m_value.m_float;
        if (value.m_type == GM_INT) return (float)value.m_value.m_int;
        return fallback;
    }

    struct Entry {
        unsigned long long shapeStamp = 0, tableStamp = 0;
        gmTableObject* table = nullptr;
        std::vector<std::pair<gmTableObject*, unsigned long long>> vertices;
        Points points;
        unsigned long long frame = 0;
    };
    std::unordered_map<gmTableObject*, Entry> entries_;
    unsigned long long frame_ = 0;
};
