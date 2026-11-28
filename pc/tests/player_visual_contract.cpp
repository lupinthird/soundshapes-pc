#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    gmMachine machine;
    Draw recorder;
    g_draw = &recorder;
    g_colours = {{"ground_fill", {1, 1, 1, 1}},
                 {"ground_noClimb_fill", {0, 0, 0, 1}}};
    g_colourScheme = 0;
    auto* list = machine.AllocTableObject();
    list->Set(&machine, "_hostListIdx", gmVariable(0));
    bindDrawSurface(&machine, list);
    machine.GetGlobals()->Set(&machine, "playerList", gmVariable(list));
    bool ok = machine.ExecuteString(R"GM(
        global aura = {type=4, points={{x=0,y=0},{x=1,y=0},{x=0,y=1}}};
        global eye = {type=4, points={{x=0,y=0},{x=1,y=0},{x=0,y=1}}};
        global particle = {type=4, points={{x=0,y=0},{x=1,y=0},{x=0,y=1}}};
        global nativePlayer = {
            radius=1, maxSpeedX=0.02, stickyOn=1, runPerc=0,
            mainpb={x=2,y=3,ang=0,vx=0,vy=0},
            auraShapes={aura}, eyeShape=eye
        };
    )GM") == 0;
    const gmVariable playerValue = machine.GetGlobals()->Get(&machine, "nativePlayer");
    g_drawnPlayer = playerValue.m_type == GM_TABLE ?
        (gmTableObject*)GM_MOBJECT(&machine, playerValue.m_value.m_ref) : nullptr;
    const std::array<float, 4> original{0.3f, 0.2f, 0.1f, 0.6f};
    listOf(list).colors.back() = original;
    auto drawShape = [&](const char* name, float expected) {
        const gmVariable shape = machine.GetGlobals()->Get(&machine, name);
        listOf(list).tris.clear();
        if (failed(callMethod(machine, gmVariable(list), "drawShape", &shape, 1, nullptr)) ||
            listOf(list).tris.empty() || listOf(list).colors.back() != original) return false;
        for (const auto& triangle : listOf(list).tris)
            for (const auto& vertex : triangle.v)
                if (vertex.r != expected || vertex.a != original[3]) return false;
        return true;
    };
    ok = ok && g_drawnPlayer && drawShape("aura", 1) && drawShape("eye", 1) &&
         drawShape("particle", original[0]);
    ok = ok && machine.ExecuteString("nativePlayer.stickyOn=0; nativePlayer.runPerc=1; nativePlayer.mainpb.vx=0.02;") == 0 &&
         drawShape("eye", 0) && drawShape("aura", 0);
    for (const auto& triangle : listOf(list).tris) {
        for (const auto& vertex : triangle.v) {
            const float radius = std::hypot(vertex.x - 2, vertex.y - 3);
            if (radius > 0.00001f && std::abs(radius - 1.33f) > 0.00001f) ok = false;
        }
    }
    auto* playerShell = machine.AllocTableObject();
    bindMethod(&machine, playerShell, "isInvisible", gm_isInvisible);
    bindMethod(&machine, playerShell, "setIsInvisible", gm_setIsInvisible);
    machine.GetGlobals()->Set(&machine, "visibilityShell", gmVariable(playerShell));
    ok = ok && machine.ExecuteString(R"GM(
        global visibilityVehicle = { Entity={objectID=42}, getIsVehicle=function(){return true;} };
        visibilityShell._hostBehavior=nativePlayer;
        nativePlayer.entityControllerEntityID=42;
        nativePlayer._hostVisibilityController=visibilityVehicle;
        assert(!visibilityShell.isInvisible());
        visibilityShell.setIsInvisible(true);
        assert(visibilityShell.isInvisible());
        visibilityShell.setIsInvisible(false);
        assert(!visibilityShell.isInvisible());
    )GM") == 0;
    g_drawnPlayer = nullptr;
    g_draw = nullptr;
    if (!ok) std::fprintf(stderr, "Native player palette/aura contract failed\n");
    return ok ? 0 : 1;
}
