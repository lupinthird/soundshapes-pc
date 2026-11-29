#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int GM_CDECL countEntityCallback(gmThread* thread) {
    auto* machine = thread->GetMachine();
    auto* self = thisTable(thread);
    self->Set(machine, "callbackCount", gmVariable((int)fieldFloat(self, machine, "callbackCount", 0) + 1));
    return GM_OK;
}

int GM_CDECL stopEntityUpdates(gmThread* thread) {
    countEntityCallback(thread);
    g_shouldUpdateEntities = false;
    return GM_OK;
}

int GM_CDECL contactPreSolveProbe(gmThread* thread) {
    countEntityCallback(thread);
    auto* machine = thread->GetMachine();
    auto* self = thisTable(thread);
    const gmVariable other = thread->Param(0);
    gmVariable info, shapeInfo;
    if (failed(callMethod(*machine, self->Get(machine, "PhysicsData"), "getCollisionInfo", &other, 1, &info)))
        return GM_EXCEPTION;
    self->Set(machine, "savedCollisionInfo", info);
    auto* collision = (gmTableObject*)GM_MOBJECT(machine, info.m_value.m_ref);
    self->Set(machine, "observedNormalX", collision->Get(machine, "_nx"));
    const gmVariable id = self->Get(machine, "disableID");
    if (id.m_type == GM_INT && id.m_value.m_int >= 0) {
        if (failed(callMethod(*machine, info, "getShapeCollisionInfo", &id, 1, &shapeInfo))) return GM_EXCEPTION;
        self->Set(machine, "savedShapeInfo", shapeInfo);
        if (failed(callMethod(*machine, shapeInfo, "disableContact", &id, 1, nullptr))) return GM_EXCEPTION;
    }
    if (fieldFloat(self, machine, "retireOther", 0) != 0) {
        auto* target = behaviorForEntityShell(machine, (gmTableObject*)GM_MOBJECT(machine, other.m_value.m_ref));
        if (failed(callMethod(*machine, target->Get(machine, "PhysicsData"), "removeBody", nullptr, 0, nullptr)))
            return GM_EXCEPTION;
        target->Set(machine, "_hostEnabled", gmVariable(0));
        machine->GetGlobals()->Set(machine, "__ss_all", gmVariable(machine->AllocTableObject()));
        machine->CollectGarbage(true);
    }
    return GM_OK;
}

bool shapeDefinitionMaskContract() {
    gmMachine machine;
    ensureGlobalShapeDef(machine);
    gmVariable created;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &created))) return false;
    machine.GetGlobals()->Set(&machine, "shapeMaskContract", created);
    const gmVariable definitions[] = {created, machine.GetGlobals()->Get(&machine, "g_ShapeDef1")};
    for (const auto& definition : definitions) {
        auto invoke = [&](const char* name, std::initializer_list<gmVariable> args = {}) {
            return !failed(callMethod(machine, definition, name, args.begin(), (int)args.size(), nullptr));
        };
        auto readMask = [&](int expected) {
            gmVariable mask;
            return !failed(callMethod(machine, definition, "getCategoriesToCollideWith", nullptr, 0, &mask)) &&
                mask.m_type == GM_INT && mask.m_value.m_int == expected;
        };
        if (!invoke("setCategoriesToCollideWith", {gmVariable(0x105)}) || !readMask(0x105) ||
            !invoke("reset") || !readMask(65535)) return false;
        const gmVariable body = makeBody(&machine);
        machine.GetGlobals()->Set(&machine, "shapeMaskBody", body);
        if (!invoke("addCircle", {gmVariable(1)}) ||
            failed(callMethod(machine, body, "appendShapes", &definition, 1, nullptr)) ||
            !invoke("reset") || !readMask(65535) ||
            !invoke("addBox", {gmVariable(0.1f), gmVariable(10), gmVariable(0), gmVariable(5)}) ||
            !invoke("setIsSensor", {gmVariable(1)}) ||
            !invoke("setCategoriesToCollideWith", {gmVariable(65535 ^ 4)}) || !readMask(65535 ^ 4) ||
            failed(callMethod(machine, body, "appendShapes", &definition, 1, nullptr))) return false;
        const auto shapes = bodyFilterShapes(&machine, (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref));
        auto* playerFixture = machine.AllocTableObject();
        playerFixture->Set(&machine, "category", gmVariable(4));
        playerFixture->Set(&machine, "collideWith", gmVariable(65535));
        HostShape player;
        player.fixture = playerFixture;
        if (shapes.size() != 2 || shapes[0].sensor || !shapes[1].sensor ||
            !shapeFiltersAllow(&machine, shapes[0], player) || shapeFiltersAllow(&machine, shapes[1], player))
            return false;
    }
    return true;
}

bool bodyOwnerContract() {
    gmMachine machine;
    auto* shell = machine.AllocTableObject();
    auto* behavior = machine.AllocTableObject();
    auto* physics = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "bodyOwnerShell", gmVariable(shell));
    machine.GetGlobals()->Set(&machine, "bodyOwnerBehavior", gmVariable(behavior));
    machine.GetGlobals()->Set(&machine, "bodyOwnerPhysics", gmVariable(physics));
    shell->Set(&machine, "_hostBehavior", gmVariable(behavior));
    behavior->Set(&machine, "Entity", gmVariable(shell));
    behavior->Set(&machine, "PhysicsData", gmVariable(physics));
    physics->Set(&machine, "_hostOwner", gmVariable(shell));
    bindPhysics(&machine, physics);
    std::vector<gmVariable> bodies, ids;
    for (int i = 0; i < 2; ++i) {
        gmVariable index, body, id, owner;
        if (failed(callMethod(machine, gmVariable(physics), "createBody", nullptr, 0, &index)) ||
            failed(callMethod(machine, gmVariable(physics), "getBody", &index, 1, &body)) ||
            body.m_type != GM_TABLE ||
            failed(callMethod(machine, body, "getEntity", nullptr, 0, &owner)) ||
            owner.m_type != GM_TABLE || owner.m_value.m_ref != gmVariable(behavior).m_value.m_ref ||
            failed(callMethod(machine, body, "getObjectID", nullptr, 0, &id)) || id.m_type != GM_INT)
            return false;
        bodies.push_back(body);
        ids.push_back(id);
    }
    physics->Set(&machine, "_hostOwner", gmVariable(GM_NULL, 0));
    gmVariable owner;
    if (failed(callMethod(machine, bodies[1], "getEntity", nullptr, 0, &owner)) || owner.m_type != GM_NULL)
        return false;
    physics->Set(&machine, "_hostOwner", gmVariable(behavior));
    if (failed(callMethod(machine, bodies[1], "getEntity", nullptr, 0, &owner)) ||
        owner.m_type != GM_TABLE || owner.m_value.m_ref != gmVariable(behavior).m_value.m_ref)
        return false;
    const gmVariable secondary(1);
    if (failed(callMethod(machine, gmVariable(physics), "removeBody", &secondary, 1, nullptr))) return false;
    auto* byId = machine.AllocFunctionObject(gm_bodyById);
    gmVariable found;
    if (failed(callFunction(machine, byId, gmVariable(GM_NULL, 0), &ids[1], 1, &found)) ||
        found.m_type != GM_NULL ||
        failed(callFunction(machine, byId, gmVariable(GM_NULL, 0), &ids[0], 1, &found)) ||
        found.m_type != GM_TABLE || found.m_value.m_ref != bodies[0].m_value.m_ref)
        return false;
    return !failed(callMethod(machine, gmVariable(physics), "removeBody", nullptr, 0, nullptr));
}

bool finiteContactMassContract() {
    gmMachine machine;
    const gmVariable heavyValue = makeBody(&machine), lightValue = makeBody(&machine);
    machine.GetGlobals()->Set(&machine, "heavyContactBody", heavyValue);
    machine.GetGlobals()->Set(&machine, "lightContactBody", lightValue);
    auto* heavy = (gmTableObject*)GM_MOBJECT(&machine, heavyValue.m_value.m_ref);
    auto* light = (gmTableObject*)GM_MOBJECT(&machine, lightValue.m_value.m_ref);
    heavy->Set(&machine, "mass", gmVariable(1000.0f));
    light->Set(&machine, "mass", gmVariable(0.02f));
    light->Set(&machine, "x", gmVariable(2.0f));
    light->Set(&machine, "vx", gmVariable(-0.006f));
    light->Set(&machine, "_hostSleeping", gmVariable(1));
    PolySep contact;
    contact.hit = true;
    contact.pen = 0.1f;
    contact.nx = -1;
    contact.ny = 0;
    contact.qx = 1;
    contact.qy = 0;
    contact.movingFixture = heavy;
    contact.surfaceFixture = light;
    resolveBodyContact(machine, heavy, contact, 0, -0.006f, 0, light, 50, 0);
    const float heavyVX = fieldFloat(heavy, &machine, "vx", 0);
    const float lightVX = fieldFloat(light, &machine, "vx", 0);
    if (!(heavyVX < 0 && std::fabs(heavyVX) < 0.000001f) || lightVX <= -0.001f ||
        fieldFloat(light, &machine, "_hostSleeping", 1) != 0 ||
        std::fabs(1000 * heavyVX + 0.02f * lightVX + 0.02f * 0.006f) > 0.000001f)
        return false;
    resolveFiniteContactPosition(machine, heavy, light, contact, 0.001f, 0, 50, 0);
    if (!(fieldFloat(heavy, &machine, "x", 0) < 0 &&
          fieldFloat(light, &machine, "x", 0) > 2) ||
        fieldFloat(heavy, &machine, "vx", 0) != heavyVX ||
        fieldFloat(light, &machine, "vx", 0) != lightVX) return false;
    heavy->Set(&machine, "vx", gmVariable(0.0f));
    light->Set(&machine, "vx", gmVariable(-0.006f));
    resolveBodyContact(machine, heavy, contact, 0, -0.006f, 0, light);
    return fieldFloat(heavy, &machine, "vx", 0) < -0.005f &&
        fieldFloat(light, &machine, "vx", 0) == -0.006f;
}

bool contactDisablingContract() {
    auto scenario = [](int mode, bool reverse, int fixtures, bool disable, bool wrongID, bool retire,
                       int excluded = 0) {
        gmMachine machine;
        resetGeometryIndex();
        auto* all = machine.AllocTableObject();
        machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
        auto create = [&](float x, float mass, int count) {
            auto* entity = machine.AllocTableObject();
            all->Set(&machine, all->Count(), gmVariable(entity));
            entity->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("ContactContractEntity")));
            auto* physics = machine.AllocTableObject();
            bindPhysics(&machine, physics);
            entity->Set(&machine, "PhysicsData", gmVariable(physics));
            physics->Set(&machine, "_hostOwner", gmVariable(entity));
            const gmVariable value = makeBody(&machine);
            auto* body = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            physicsBodyList(&machine, physics)->Set(&machine, 0, value);
            physics->Set(&machine, "body", value);
            entity->Set(&machine, "mainpb", value);
            body->Set(&machine, "_hostPhysics", gmVariable(physics));
            body->Set(&machine, "_hostEntity", gmVariable(entity));
            body->Set(&machine, "mass", gmVariable(mass));
            body->Set(&machine, "x", gmVariable(x));
            body->Set(&machine, "_hostAllowSleeping", gmVariable(0));
            gmVariable definition;
            if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                                    gmVariable(GM_NULL, 0), nullptr, 0, &definition))) return (gmTableObject*)nullptr;
            entity->Set(&machine, "definition", definition);
            const gmVariable radius(1);
            if (failed(callMethod(machine, definition, "addCircle", &radius, 1, nullptr))) return (gmTableObject*)nullptr;
            for (int i = 0; i < count; ++i)
                if (failed(callMethod(machine, value, "appendShapes", &definition, 1, nullptr))) return (gmTableObject*)nullptr;
            return entity;
        };
        auto* mover = create(0, 1, 1);
        auto* obstacle = create(1.7f, 0, fixtures);
        if (!mover || !obstacle) return false;
        auto bodyOf = [&](gmTableObject* entity) {
            return (gmTableObject*)GM_MOBJECT(&machine, entity->Get(&machine, "mainpb").m_value.m_ref);
        };
        auto* body = bodyOf(mover);
        body->Set(&machine, "_hostForceDriven", gmVariable(mode == 1 ? 1 : 0));
        if (mode == 2) {
            mover->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("Platformer_Player")));
            mover->Set(&machine, "radius", gmVariable(1.0f));
            mover->Set(&machine, "stickyOn", gmVariable(0));
        } else if (mode == 3) {
            mover->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("Platformer_EntityPacks_CraigCat")));
        }
        auto* receiver = reverse ? obstacle : mover;
        auto* other = reverse ? mover : obstacle;
        bindMethod(&machine, receiver, "onEntityCollidePreSolve", contactPreSolveProbe);
        bindMethod(&machine, other, "onEntityCollidePreSolve", countEntityCallback);
        const auto shapes = bodyFilterShapes(&machine, bodyOf(other));
        const int id = wrongID ? 0 : shapes[0].id;
        receiver->Set(&machine, "disableID", gmVariable(disable ? id : -1));
        receiver->Set(&machine, "retireOther", gmVariable(retire ? 1 : 0));
        if (excluded) {
            const gmVariable value(excluded == 1 ? 1 : 0);
            if (failed(callMethod(machine, gmVariable(bodyOf(obstacle)),
                excluded == 1 ? "setIsSensor" : "setCollisionCategory", &value, 1, nullptr))) return false;
        }
        HostContactEvents events(machine);
        auto step = [&] {
            body->Set(&machine, "x", gmVariable(0.0f));
            body->Set(&machine, "vx", gmVariable(0.01f));
            stepHostMotionStep(machine, 20, events);
        };
        step();
        const bool passes = excluded || retire || (disable && !wrongID && fixtures == 1);
        const float x = fieldFloat(body, &machine, "x", -10);
        const float vx = fieldFloat(body, &machine, "vx", -10);
        if (passes ? (std::fabs(x - 0.2f) > 0.0001f || std::fabs(vx - 0.01f) > 0.0001f) :
                     (x > -0.29f || std::fabs(vx) > 0.0001f)) {
            std::fprintf(stderr, "contact response: mode=%d reverse=%d fixtures=%d wrong=%d retire=%d x=%g vx=%g callbacks=%g/%g\n",
                mode, reverse, fixtures, wrongID, retire, x, vx,
                fieldFloat(receiver, &machine, "callbackCount", 0), fieldFloat(other, &machine, "callbackCount", 0));
            return false;
        }
        if (excluded) return fieldFloat(receiver, &machine, "callbackCount", 0) == 0 &&
            fieldFloat(other, &machine, "callbackCount", 0) == 0;
        if (fieldFloat(receiver, &machine, "callbackCount", 0) != fixtures ||
            fieldFloat(other, &machine, "callbackCount", 0) != (retire ? 0 : fixtures) ||
            fieldFloat(receiver, &machine, "observedNormalX", 0) != (reverse ? 1 : -1)) {
            std::fprintf(stderr, "contact callbacks: mode=%d reverse=%d fixtures=%d retire=%d counts=%g/%g normal=%g\n",
                mode, reverse, fixtures, retire, fieldFloat(receiver, &machine, "callbackCount", 0),
                fieldFloat(other, &machine, "callbackCount", 0), fieldFloat(receiver, &machine, "observedNormalX", 0));
            return false;
        }
        if (retire) return true;
        // Queries retain the overlap even though the solver disabled its response.
        if (passes) {
            gmVariable result;
            const gmVariable target(obstacle);
            if (failed(callMethod(machine, mover->Get(&machine, "PhysicsData"), "isColliding", &target, 1, &result)) ||
                result.m_type != GM_INT || result.m_value.m_int != 1) return false;
        }
        step();
        if (fieldFloat(receiver, &machine, "callbackCount", 0) != 2 * fixtures) return false;
        if (mode == 0 && fixtures == 1 && !wrongID) {
            body->Set(&machine, "x", gmVariable(0.0f));
            body->Set(&machine, "vx", gmVariable(0.0f));
            stepHostMotionStep(machine, 20, events);
            if (fieldFloat(receiver, &machine, "callbackCount", 0) != 3 ||
                fieldFloat(body, &machine, "x", 1) != 0) return false;
        }
        receiver->Set(&machine, "disableID", gmVariable(-1));
        step();
        return fieldFloat(body, &machine, "x", 1) < -0.29f &&
            std::fabs(fieldFloat(body, &machine, "vx", 1)) < 0.0001f;
    };
    for (int mode : {0, 1, 2, 3}) {
        if (!scenario(mode, false, 1, true, false, false) ||
            !scenario(mode, true, 1, true, false, false) ||
            !scenario(mode, false, 2, true, false, false) ||
            !scenario(mode, false, 1, true, true, false) ||
            !scenario(mode, false, 1, false, false, true) ||
            !scenario(mode, false, 1, false, false, false, 1) ||
            !scenario(mode, false, 1, false, false, false, 2)) return false;
    }
    return true;
}

int GM_CDECL countPhysicsPreSolve(gmThread* thread) {
    auto* machine = thread->GetMachine();
    auto* self = thisTable(thread);
    self->Set(machine, "preCount", gmVariable((int)fieldFloat(self, machine, "preCount", 0) + 1));
    self->Set(machine, "preIgnoreFrames", gmVariable(physicsIgnoreFrames(*machine)));
    const gmVariable physics = machine->GetGlobals()->Get(machine, "Physics");
    if (failed(callMethod(*machine, physics, "flush", nullptr, 0, nullptr))) return GM_EXCEPTION;
    return GM_OK;
}

bool physicsFlushContract() {
    gmMachine machine;
    resetGeometryIndex();
    machine.RegisterLibraryFunction("flush", gm_physicsFlush, "Physics");
    machine.RegisterLibraryFunction("setNumFramesToIgnoreCollisions", gm_physicsSetIgnoreFrames, "Physics");
    machine.RegisterLibraryFunction("getNumFramesToIgnoreCollisions", gm_physicsGetIgnoreFrames, "Physics");
    const gmVariable library = machine.GetGlobals()->Get(&machine, "Physics");
    {
        const gmVariable frames(2), zero(0);
        gmVariable count;
        if (failed(callMethod(machine, library, "setNumFramesToIgnoreCollisions", &frames, 1, nullptr)) ||
            failed(callMethod(machine, library, "flush", nullptr, 0, nullptr)) ||
            failed(callMethod(machine, library, "getNumFramesToIgnoreCollisions", nullptr, 0, &count)) ||
            count.m_type != GM_INT || count.m_value.m_int != 1 ||
            failed(callMethod(machine, library, "setNumFramesToIgnoreCollisions", &zero, 1, nullptr))) return false;
    }
    auto* all = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    auto create = [&](float x, float mass) {
        auto* entity = machine.AllocTableObject();
        all->Set(&machine, all->Count(), gmVariable(entity));
        entity->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("FlushContractEntity")));
        auto* physics = machine.AllocTableObject();
        bindPhysics(&machine, physics);
        entity->Set(&machine, "PhysicsData", gmVariable(physics));
        physics->Set(&machine, "_hostOwner", gmVariable(entity));
        const gmVariable value = makeBody(&machine);
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        physicsBodyList(&machine, physics)->Set(&machine, 0, value);
        physics->Set(&machine, "body", value);
        body->Set(&machine, "_hostPhysics", gmVariable(physics));
        body->Set(&machine, "_hostEntity", gmVariable(entity));
        entity->Set(&machine, "mainpb", value);
        gmVariable definition;
        if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                                gmVariable(GM_NULL, 0), nullptr, 0, &definition))) return (gmTableObject*)nullptr;
        entity->Set(&machine, "definition", definition);
        const gmVariable radius(1);
        if (failed(callMethod(machine, definition, "addCircle", &radius, 1, nullptr)) ||
            failed(callMethod(machine, value, "appendShapes", &definition, 1, nullptr))) return (gmTableObject*)nullptr;
        body->Set(&machine, "x", gmVariable(x));
        body->Set(&machine, "mass", gmVariable(mass));
        return entity;
    };
    auto* source = create(0, 2);
    if (!source) return false;
    auto* body = (gmTableObject*)GM_MOBJECT(&machine, source->Get(&machine, "mainpb").m_value.m_ref);
    body->Set(&machine, "vx", gmVariable(0.01f));
    const gmVariable force = makeVec(&machine, 0.002f, 0);
    if (failed(callMethod(machine, gmVariable(body), "applyForce", &force, 1, nullptr))) return false;
    struct Globals {
        bool loading = g_isLoading;
        uint32_t tick = g_currentTick;
        ~Globals() { g_isLoading = loading; g_currentTick = tick; }
    } globals;
    g_isLoading = true;
    g_currentTick = 123;
    stepHostMotion(machine, 10);
    if (fieldFloat(body, &machine, "x", -1) != 0 ||
        failed(callMethod(machine, library, "flush", nullptr, 0, nullptr))) return false;
    std::vector<HostShape> shapes;
    bodyShapes(&machine, body, shapes);
    if (std::fabs(fieldFloat(body, &machine, "x", 0) - 0.2f) > 0.0001f ||
        std::fabs(fieldFloat(body, &machine, "vx", 0) - 0.02f) > 0.0001f ||
        fieldFloat(body, &machine, "_hostForceX", -1) != 0 ||
        shapes.size() != 1 || g_currentTick != 123) return false;
    auto* obstacle = create(1.7f, 0);
    if (!obstacle) return false;
    body->Set(&machine, "_hostForceDriven", gmVariable(0));
    bindMethod(&machine, source, "onEntityCollidePreSolve", countPhysicsPreSolve);
    bindMethod(&machine, source, "onEntityCollide", countEntityCallback);
    auto set = [&](gmVariable value) {
        return !failed(callMethod(machine, library, "setNumFramesToIgnoreCollisions", &value, 1, nullptr));
    };
    auto count = [&] {
        gmVariable value;
        return failed(callMethod(machine, library, "getNumFramesToIgnoreCollisions", nullptr, 0, &value)) ||
            value.m_type != GM_INT ? INT_MAX : value.m_value.m_int;
    };
    auto flush = [&] {
        body->Set(&machine, "x", gmVariable(0.0f));
        body->Set(&machine, "vx", gmVariable(0.01f));
        return !failed(callMethod(machine, library, "flush", nullptr, 0, nullptr)) &&
            fieldFloat(body, &machine, "x", 1) < -0.29f && fieldFloat(body, &machine, "vx", 1) == 0;
    };
    if (!set(gmVariable(2))) return false;
    for (int expected : {1, 0}) {
        if (!flush() || count() != expected ||
            fieldFloat(source, &machine, "callbackCount", 0) != 0 ||
            fieldFloat(source, &machine, "preIgnoreFrames", -1) != expected + 1) return false;
    }
    source->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("Platformer_Player")));
    bindMethod(&machine, source, "onEntityTouch", countEntityCallback);
    dispatchPlayerTouches(machine);
    source->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("Platformer_EntityPacks_CraigCat")));
    obstacle->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("Platformer_EntityPacks_DoorGuard")));
    dispatchCraigCatTouches(machine);
    if (fieldFloat(source, &machine, "callbackCount", 0) != 0) return false;
    source->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("FlushContractEntity")));
    obstacle->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("FlushContractEntity")));
    if (!flush() || count() != 0 || fieldFloat(source, &machine, "preCount", 0) != 3 ||
        fieldFloat(source, &machine, "callbackCount", 0) != 1) return false;
    if (!set(gmVariable(-2)) || !flush() || count() != -2 ||
        fieldFloat(source, &machine, "callbackCount", 0) != 2) return false;
    const float raw = 1.0f;
    if (!set(gmVariable(raw)) || !flush() || count() != std::bit_cast<int32_t>(raw) - 1 ||
        fieldFloat(source, &machine, "callbackCount", 0) != 2) return false;
    if (!set(gmVariable(0))) return false;
    source->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("Platformer_Player")));
    source->Set(&machine, "radius", gmVariable(1.0f));
    source->Set(&machine, "stickyOn", gmVariable(0));
    bindMethod(&machine, source, "onEntitySeparate", countEntityCallback);
    bindMethod(&machine, obstacle, "onEntitySeparate", countEntityCallback);
    if (!flush()) return false;
    const gmVariable history = machine.GetGlobals()->Get(&machine, "__ss_playerTouchHistory");
    if (history.m_type != GM_TABLE ||
        ((gmTableObject*)GM_MOBJECT(&machine, history.m_value.m_ref))->Count() != 2) return false;
    const float before = fieldFloat(source, &machine, "callbackCount", 0);
    if (failed(callMethod(machine, obstacle->Get(&machine, "PhysicsData"), "removeBody", nullptr, 0, nullptr)))
        return false;
    all->Set(&machine, 1, gmVariable(GM_NULL, 0));
    machine.CollectGarbage(true);
    machine.GetGlobals()->Set(&machine, "retainedTouchTarget", gmVariable(obstacle));
    dispatchPlayerTouches(machine);
    const gmVariable ended = machine.GetGlobals()->Get(&machine, "__ss_playerTouchHistory");
    return fieldFloat(source, &machine, "callbackCount", 0) == before + 1 &&
        fieldFloat(obstacle, &machine, "callbackCount", 0) == 1 && ended.m_type == GM_TABLE &&
        ((gmTableObject*)GM_MOBJECT(&machine, ended.m_value.m_ref))->Count() == 0;
}

bool bulkJointDeletionContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("createJoint", gm_createJoint, "Physics");
    machine.RegisterLibraryFunction("getJoint", gm_getJoint, "Physics");
    machine.RegisterLibraryFunction("deleteAllJoints", gm_deleteAllJoints, "Physics");
    const gmVariable library = machine.GetGlobals()->Get(&machine, "Physics");
    auto* roots = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "bulkJointContract", gmVariable(roots));
    const gmVariable a = makeBody(&machine), b = makeBody(&machine);
    roots->Set(&machine, "a", a);
    roots->Set(&machine, "b", b);
    std::vector<gmVariable> ids;
    for (int i = 0; i < 2; ++i) {
        const gmVariable type(kDistanceJointType);
        gmVariable joint, id;
        if (failed(callMethod(machine, library, "createJoint", &type, 1, &joint))) return false;
        roots->Set(&machine, i, joint);
        const gmVariable args[] = {a, b, makeVec(&machine, 0, 0), makeVec(&machine, 1, 0)};
        if (failed(callMethod(machine, joint, "setupDistanceJoint", args, 4, nullptr)) ||
            failed(callMethod(machine, joint, "getObjectID", nullptr, 0, &id))) return false;
        ids.push_back(id);
    }
    for (const gmVariable value : {a, b}) {
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        body->Set(&machine, "_hostSleeping", gmVariable(value.m_value.m_ref == a.m_value.m_ref ? 1 : 0));
        body->Set(&machine, "_hostSleepTime", gmVariable(99.0f));
        body->Set(&machine, "vx", gmVariable(0.25f));
    }
    if (failed(callMethod(machine, library, "deleteAllJoints", nullptr, 0, nullptr)) ||
        jointRegistry(&machine)->Count() != 0) return false;
    for (const gmVariable id : ids) {
        gmVariable found;
        if (failed(callMethod(machine, library, "getJoint", &id, 1, &found)) || found.m_type != GM_NULL) return false;
    }
    machine.CollectGarbage(true);
    for (int i = 0; i < 2; ++i) {
        auto* joint = (gmTableObject*)GM_MOBJECT(&machine, roots->Get(i).m_value.m_ref);
        if (fieldFloat(joint, &machine, "_ready", 1) != 0 ||
            joint->Get(&machine, "_a").m_type != GM_NULL || joint->Get(&machine, "_b").m_type != GM_NULL) return false;
    }
    for (const gmVariable value : {a, b}) {
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (fieldFloat(body, &machine, "_hostSleeping", 1) != 0 ||
            fieldFloat(body, &machine, "_hostSleepTime", 1) != 0 ||
            fieldFloat(body, &machine, "vx", 0) != 0.25f) return false;
    }
    return !failed(callMethod(machine, library, "deleteAllJoints", nullptr, 0, nullptr));
}

bool shapesWithinContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("getShapesWithin", gm_shapesWithin, "Physics");
    machine.RegisterLibraryFunction("raycastSimple", gm_raycastSimple, "Physics");
    machine.RegisterLibraryFunction("raycastShapes", gm_raycastShapes, "Physics");
    machine.RegisterLibraryFunction("getEntityFromShapeID", gm_entityFromShape, "Physics");
    machine.RegisterLibraryFunction("getBodyFromShapeID", gm_bodyFromShape, "Physics");
    machine.RegisterLibraryFunction("getShapeByID", gm_shapeById, "Physics");
    machine.RegisterLibraryFunction("isShapeSensor", gm_isShapeSensor, "Physics");
    const gmVariable library = machine.GetGlobals()->Get(&machine, "Physics");
    auto* physics = machine.AllocTableObject();
    bindPhysics(&machine, physics);
    machine.GetGlobals()->Set(&machine, "queryPhysics", gmVariable(physics));
    auto* owner = machine.AllocTableObject();
    owner->Set(&machine, "PhysicsData", gmVariable(physics));
    physics->Set(&machine, "_hostOwner", gmVariable(owner));
    auto* all = machine.AllocTableObject();
    all->Set(&machine, 0, gmVariable(owner));
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    const gmVariable body = makeBody(&machine);
    auto* bodyTable = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
    bodyTable->Set(&machine, "_hostPhysics", gmVariable(physics));
    auto* bodies = physicsBodyList(&machine, physics);
    bodies->Set(&machine, 0, body);
    physics->Set(&machine, "body", body);
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    machine.GetGlobals()->Set(&machine, "queryDefinition", def);
    auto invoke = [&](gmVariable receiver, const char* method, std::initializer_list<gmVariable> args = {}) {
        return !failed(callMethod(machine, receiver, method, args.begin(), (int)args.size(), nullptr));
    };
    if (!invoke(def, "addCircle", {gmVariable(0.5f)}) ||
        !invoke(body, "appendShapes", {def}) ||
        !invoke(def, "reset") ||
        !invoke(def, "setIsSensor", {gmVariable(1)}) ||
        !invoke(def, "setCollisionCategory", {gmVariable(0)}) ||
        !invoke(def, "setCategoriesToCollideWith", {gmVariable(0)}) ||
        !invoke(def, "addBox", {gmVariable(2.0f), gmVariable(0.2f),
                                 gmVariable(2.0f), gmVariable(0), gmVariable(0.7853982f)}) ||
        !invoke(body, "appendShapes", {def})) return false;
    auto* shapes = (gmTableObject*)GM_MOBJECT(&machine, bodyTable->Get(&machine, "_hostShapes").m_value.m_ref);
    const int first = (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, shapes->Get(0).m_value.m_ref),
                                     &machine, "_hostShapeID", 0);
    const int second = (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, shapes->Get(1).m_value.m_ref),
                                      &machine, "_hostShapeID", 0);
    gmVariable ownerResult;
    const gmVariable firstID(first);
    if (failed(callMethod(machine, library, "getEntityFromShapeID", &firstID, 1, &ownerResult)) ||
        ownerResult.m_type != GM_TABLE || ownerResult.m_value.m_ref != gmVariable(owner).m_value.m_ref)
        return false;
    g_playerContacts.push_back({owner, 0, 1, 0, 0});
    for (int id : {-1, 999}) {
        const gmVariable invalidID(id);
        for (const char* method : {"getEntityFromShapeID", "getBodyFromShapeID"}) {
            if (failed(callMethod(machine, library, method, &invalidID, 1, &ownerResult)) ||
                ownerResult.m_type != GM_NULL) return false;
        }
        if (failed(callMethod(machine, library, "isShapeSensor", &invalidID, 1, &ownerResult)) ||
            ownerResult.m_type != GM_INT || ownerResult.m_value.m_int != 1) return false;
    }
    g_playerContacts.clear();
    const gmVariable secondID(second);
    gmVariable sensor, fixture;
    if (first != 0 || second != 1 ||
        failed(callMethod(machine, gmVariable(physics), "getShapeByID", &firstID, 1, &fixture)) ||
        fixture.m_type != GM_TABLE || fixture.m_value.m_ref != shapes->Get(0).m_value.m_ref ||
        failed(callMethod(machine, gmVariable(physics), "isContainsShape", &firstID, 1, &sensor)) ||
        sensor.m_type != GM_INT || sensor.m_value.m_int != 1 ||
        failed(callMethod(machine, library, "isShapeSensor", &firstID, 1, &sensor)) ||
        sensor.m_type != GM_INT || sensor.m_value.m_int != 0 ||
        failed(callMethod(machine, library, "isShapeSensor", &secondID, 1, &sensor)) ||
        sensor.m_type != GM_INT || sensor.m_value.m_int != 1 ||
        failed(callMethod(machine, library, "getShapeByID", &firstID, 1, &fixture)) ||
        !invoke(fixture, "setIsSensor", {gmVariable(1)}) ||
        failed(callMethod(machine, library, "isShapeSensor", &firstID, 1, &sensor)) ||
        sensor.m_type != GM_INT || sensor.m_value.m_int != 1 ||
        !invoke(fixture, "setIsSensor", {gmVariable(0)})) return false;
    physics->Set(&machine, "_hostOwner", gmVariable(GM_NULL, 0));
    bodyTable->Set(&machine, "_hostEntity", gmVariable(GM_NULL, 0));
    all->Set(&machine, 0, gmVariable(GM_NULL, 0));
    if (failed(callMethod(machine, library, "getShapeByID", &firstID, 1, &fixture)) ||
        fixture.m_type != GM_TABLE || fixture.m_value.m_ref != shapes->Get(0).m_value.m_ref)
        return false;
    const gmVariable retainedFixture = fixture;
    physics->Set(&machine, "_hostOwner", gmVariable(owner));
    all->Set(&machine, 0, gmVariable(owner));
    auto query = [&](float x, float y, float hx, float hy, const std::vector<int>& expected) {
        const gmVariable args[] = {gmVariable(x), gmVariable(y), gmVariable(hx), gmVariable(hy)};
        gmVariable it;
        if (failed(callMethod(machine, library, "getShapesWithin", args, 4, &it)) ||
            it.m_type != GM_TABLE) return false;
        machine.GetGlobals()->Set(&machine, "queryIterator", it);
        std::vector<int> actual;
        gmVariable valid, value;
        while (!failed(callMethod(machine, it, "isValid", nullptr, 0, &valid)) &&
               valid.m_type == GM_INT && valid.m_value.m_int) {
            if (failed(callMethod(machine, it, "get", nullptr, 0, &value)) || value.m_type != GM_INT)
                return false;
            actual.push_back(value.m_value.m_int);
            if (!invoke(it, "goToNext")) return false;
        }
        std::sort(actual.begin(), actual.end());
        return valid.m_type == GM_INT && actual == expected &&
            invoke(it, "reset") &&
            !failed(callMethod(machine, it, "isValid", nullptr, 0, &valid)) &&
            valid.m_type == GM_INT && !!valid.m_value.m_int == !expected.empty();
    };
    auto simpleRay = [&](float start, float end, float expected) {
        const gmVariable args[] = {makeVec(&machine, start, 0), makeVec(&machine, end, 0),
                                   gmVariable(1), gmVariable(1)};
        gmVariable value;
        return !failed(callMethod(machine, library, "raycastSimple", args, 4, &value)) &&
            value.m_type == GM_FLOAT && std::fabs(value.m_value.m_float - expected) < 0.0001f;
    };
    auto shapeRay = [&](float start, float end, bool inside, bool sensors, const std::vector<int>& expected) {
        const gmVariable args[] = {makeVec(&machine, start, 0), makeVec(&machine, end, 0),
                                   gmVariable(inside ? 1 : 0), gmVariable(sensors ? 1 : 0)};
        gmVariable it, valid, value;
        if (failed(callMethod(machine, library, "raycastShapes", args, 4, &it)) ||
            it.m_type != GM_TABLE) return false;
        machine.GetGlobals()->Set(&machine, "rayIterator", it);
        std::vector<int> actual;
        while (!failed(callMethod(machine, it, "isValid", nullptr, 0, &valid)) &&
               valid.m_type == GM_INT && valid.m_value.m_int) {
            if (failed(callMethod(machine, it, "get", nullptr, 0, &value)) ||
                value.m_type != GM_INT || !invoke(it, "goToNext")) return false;
            actual.push_back(value.m_value.m_int);
        }
        return valid.m_type == GM_INT && actual == expected && invoke(it, "reset");
    };
    if (!simpleRay(-2, 2, 0.375f) ||
        !simpleRay(0, 4, 1) ||
        !simpleRay(1, 4, 1) ||
        !shapeRay(-2, 4, false, false, {first}) ||
        !shapeRay(-2, 4, false, true, {first, second}) ||
        !shapeRay(4, -2, false, true, {second, first}) ||
        !shapeRay(0, 4, false, true, {second}) ||
        !shapeRay(0, 4, true, true, {first, second}) ||
        !shapeRay(1, 4, false, false, {}) ||
        !invoke(body, "setCollisionCategory", {gmVariable(0)}) ||
        !invoke(body, "setCategoriesToCollideWith", {gmVariable(0)}) ||
        !simpleRay(-2, 2, 0.375f) ||
        !shapeRay(-2, 4, false, true, {first, second}) ||
        !query(1, 0, 2, 1, {first, second}) ||
        !query(2.65f, -0.65f, 0.02f, 0.02f, {}) ||
        !query(0.605f, 0, 0.1f, 0.1f, {first}) ||
        !query(0.615f, 0, 0.1f, 0.1f, {}) ||
        !query(1, 0, -1, 1, {}) ||
        !invoke(body, "setIsCollidable", {gmVariable(0)}) ||
        !query(1, 0, 2, 1, {first, second}) ||
        !invoke(gmVariable(physics), "removeBody", {gmVariable(0)})) return false;
    bodyTable->Set(&machine, "_hostShapes", gmVariable(shapes));
    auto* staleBodies = physicsBodyList(&machine, physics);
    staleBodies->Set(&machine, 0, body);
    if (!simpleRay(-2, 2, 1) ||
        !shapeRay(-2, 4, true, true, {}) ||
        !query(1, 0, 2, 1, {}) ||
        failed(callMethod(machine, library, "getEntityFromShapeID", &firstID, 1, &ownerResult)) ||
        ownerResult.m_type != GM_NULL ||
        failed(callMethod(machine, library, "getShapeByID", &firstID, 1, &fixture)) ||
        fixture.m_type != GM_NULL ||
        failed(callMethod(machine, library, "isShapeSensor", &firstID, 1, &sensor)) ||
        sensor.m_type != GM_INT || sensor.m_value.m_int != 1) return false;
    if (!invoke(retainedFixture, "setIsSensor", {gmVariable(1)}) ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_entityFlush),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr))) return false;
    const gmVariable newBody = makeBody(&machine);
    if (!invoke(def, "reset") || !invoke(def, "addCircle", {gmVariable(1)}) ||
        !invoke(newBody, "appendShapes", {def})) return false;
    gmVariable newID;
    const gmVariable index(0);
    if (failed(callMethod(machine, newBody, "getShapeObjectID", &index, 1, &newID)) ||
        newID.m_type != GM_INT || newID.m_value.m_int != 2) return false;
    return true;
}

bool largeFixtureIDContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("getShapeByID", gm_shapeById, "Physics");
    machine.RegisterLibraryFunction("isShapeSensor", gm_isShapeSensor, "Physics");
    const gmVariable library = machine.GetGlobals()->Get(&machine, "Physics");
    machine.GetGlobals()->Set(&machine, "__ss_nextShapeID", gmVariable(16777216));
    auto* physics = machine.AllocTableObject();
    bindPhysics(&machine, physics);
    machine.GetGlobals()->Set(&machine, "largeFixturePhysics", gmVariable(physics));
    const gmVariable body = makeBody(&machine);
    physicsBodyList(&machine, physics)->Set(&machine, 0, body);
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    machine.GetGlobals()->Set(&machine, "largeFixtureDefinition", def);
    auto invoke = [&](gmVariable object, const char* method, std::initializer_list<gmVariable> args = {}) {
        return !failed(callMethod(machine, object, method, args.begin(), (int)args.size(), nullptr));
    };
    if (!invoke(def, "addCircle", {gmVariable(1)}) ||
        !invoke(body, "appendShapes", {def}) ||
        !invoke(def, "setIsSensor", {gmVariable(1)}) ||
        !invoke(body, "appendShapes", {def})) return false;
    auto* bodyTable = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
    std::vector<HostShape> geometry;
    bodyShapes(&machine, bodyTable, geometry);
    if (geometry.size() != 2 || geometry[0].id != 16777216 || geometry[1].id != 16777217) return false;
    for (int i = 0; i < 2; ++i) {
        const gmVariable index(i), id(16777216 + i);
        gmVariable result, fixture;
        if (failed(callMethod(machine, body, "getShapeObjectID", &index, 1, &result)) ||
            result.m_type != GM_INT || result.m_value.m_int != id.m_value.m_int ||
            failed(callMethod(machine, library, "getShapeByID", &id, 1, &fixture)) ||
            fixture.m_type != GM_TABLE || fixture.m_value.m_ref != gmVariable(geometry[i].fixture).m_value.m_ref ||
            failed(callMethod(machine, gmVariable(physics), "getShapeByID", &id, 1, &result)) ||
            result.m_type != GM_TABLE || result.m_value.m_ref != fixture.m_value.m_ref ||
            failed(callMethod(machine, body, "isContainsShape", &id, 1, &result)) ||
            result.m_type != GM_INT || result.m_value.m_int != 1 ||
            failed(callMethod(machine, library, "isShapeSensor", &id, 1, &result)) ||
            result.m_type != GM_INT || result.m_value.m_int != i) return false;
    }
    auto* contact = machine.AllocTableObject();
    contact->Set(&machine, "_myShape", gmVariable(16777217));
    contact->Set(&machine, "_otherShape", gmVariable(16777216));
    auto* contacts = machine.AllocTableObject();
    contacts->Set(&machine, 0, gmVariable(contact));
    auto* info = machine.AllocTableObject();
    info->Set(&machine, "_contacts", gmVariable(contacts));
    bindMethod(&machine, info, "isMyShapeCollidingWithSensorsOnly", gm_collisionMyShapeSensorsOnly);
    bindMethod(&machine, info, "isShapeColliding", gm_isShapeColliding);
    for (int i = 0; i < 2; ++i) {
        const gmVariable id(16777216 + i);
        gmVariable result;
        if (failed(callMethod(machine, gmVariable(info), "isMyShapeCollidingWithSensorsOnly", &id, 1, &result)) ||
            result.m_type != GM_INT || result.m_value.m_int != 1 - i ||
            failed(callMethod(machine, gmVariable(info), "isShapeColliding", &id, 1, &result)) ||
            result.m_type != GM_INT || result.m_value.m_int != 1) return false;
    }
    if (!invoke(gmVariable(physics), "removeBody", {gmVariable(0)})) return false;
    const gmVariable registry = machine.GetGlobals()->Get(&machine, "__ss_shapesByID");
    auto* shapes = (gmTableObject*)GM_MOBJECT(&machine, registry.m_value.m_ref);
    return shapes->Get(16777216).m_type == GM_NULL && shapes->Get(16777217).m_type == GM_NULL;
}

bool aiFacingContract() {
    gmMachine machine;
    auto* roots = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "aiFacingRoots", gmVariable(roots));
    auto* mover = machine.AllocTableObject();
    auto* shell = machine.AllocTableObject();
    auto* target = machine.AllocTableObject();
    roots->Set(&machine, "mover", gmVariable(mover));
    roots->Set(&machine, "target", gmVariable(target));
    mover->Set(&machine, "Entity", gmVariable(shell));
    shell->Set(&machine, "_hostBehavior", gmVariable(mover));
    auto* physics = machine.AllocTableObject();
    auto* targetPhysics = machine.AllocTableObject();
    mover->Set(&machine, "PhysicsData", gmVariable(physics));
    target->Set(&machine, "PhysicsData", gmVariable(targetPhysics));
    const gmVariable primary = makeBody(&machine), secondary = makeBody(&machine), targetBody = makeBody(&machine);
    physicsBodyList(&machine, physics)->Set(&machine, 0, primary);
    physicsBodyList(&machine, physics)->Set(&machine, 1, secondary);
    physicsBodyList(&machine, targetPhysics)->Set(&machine, 0, targetBody);
    auto* body = (gmTableObject*)GM_MOBJECT(&machine, primary.m_value.m_ref);
    auto* child = (gmTableObject*)GM_MOBJECT(&machine, secondary.m_value.m_ref);
    auto* destination = (gmTableObject*)GM_MOBJECT(&machine, targetBody.m_value.m_ref);
    auto invoke = [&](gmCFunction fn, const gmVariable& argument, const gmVariable& entity) {
        const gmVariable args[] = {argument, entity};
        return !failed(callFunction(machine, machine.AllocFunctionObject(fn),
                                    gmVariable(GM_NULL, 0), args, 2, nullptr));
    };
    constexpr float quarter = 1.5707963267948966f;
    destination->Set(&machine, "x", gmVariable(0.0f));
    destination->Set(&machine, "y", gmVariable(3.0f));
    body->Set(&machine, "rotateVel", gmVariable(0.001f));
    if (!invoke(gm_aiFaceTarget, gmVariable(target), gmVariable(shell)) ||
        std::fabs(fieldFloat(body, &machine, "ang", 0) - quarter) > 0.000001f ||
        std::fabs(fieldFloat(child, &machine, "ang", 0) - quarter) > 0.000001f ||
        fieldFloat(body, &machine, "rotateVel", 0) != 0.001f) return false;
    if (!invoke(gm_aiFacePos, makeVec(&machine, 3, 0), gmVariable(mover)) ||
        fieldFloat(body, &machine, "ang", -1) != 0 ||
        fieldFloat(child, &machine, "ang", -1) != 0) return false;
    body->Set(&machine, "rotateVel", gmVariable(0.0f));
    body->Set(&machine, "_hostRotateAcc", gmVariable(0.000001f));
    body->Set(&machine, "maxRotateSpeed", gmVariable(0.001f));
    if (!invoke(gm_aiFace, makeVec(&machine, 0, -1), gmVariable(shell)) ||
        fieldFloat(body, &machine, "ang", -1) != 0 ||
        fieldFloat(body, &machine, "_hostPendingRotate", 0) != -0.000001f) return false;
    if (!invoke(gm_aiFace, makeVec(&machine, 0, 1), gmVariable(mover)) ||
        fieldFloat(body, &machine, "_hostPendingRotate", 0) != -0.000001f) return false;
    for (const char* key : {"_hostRotateLeft", "_hostRotateRight", "_hostPendingRotate"})
        body->Set(&machine, key, gmVariable(0));
    if (!invoke(gm_aiFace, makeVec(&machine, 1, 0.0001f), gmVariable(mover)) ||
        std::fabs(fieldFloat(body, &machine, "ang", 0) - 0.0001f) > 0.000001f ||
        std::fabs(fieldFloat(child, &machine, "ang", 0) - 0.0001f) > 0.000001f) return false;
    body->Set(&machine, "ang", gmVariable(3.131592741f));
    if (!invoke(gm_aiFace, makeVec(&machine, -1, -0.01f), gmVariable(mover)) ||
        fieldFloat(body, &machine, "_hostPendingRotate", 0) != 0.000001f) return false;
    destination->Set(&machine, "_hostRetired", gmVariable(1));
    return !invoke(gm_aiFaceTarget, gmVariable(target), gmVariable(mover));
}

bool aiQueriesContract() {
    gmMachine machine;
    auto invoke = [&](gmCFunction fn, std::initializer_list<gmVariable> args, gmVariable& result) {
        return !failed(callFunction(machine, machine.AllocFunctionObject(fn), gmVariable(GM_NULL, 0),
                                    args.begin(), (int)args.size(), &result));
    };
    auto fixture = [&](const char* name, float x, float y, float radius, bool player) {
        gmVariable shell;
        if (!invoke(player ? gm_createEntityAsPlayer : gm_createEntity,
                    {gmVariable(machine.AllocStringObject(name))}, shell)) return gmVariable(GM_NULL, 0);
        auto* entity = (gmTableObject*)GM_MOBJECT(&machine, shell.m_value.m_ref);
        auto* physics = machine.AllocTableObject();
        entity->Set(&machine, "PhysicsData", gmVariable(physics));
        const gmVariable bodyValue = makeBody(&machine);
        physicsBodyList(&machine, physics)->Set(&machine, 0, bodyValue);
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, bodyValue.m_value.m_ref);
        body->Set(&machine, "x", gmVariable(x));
        body->Set(&machine, "y", gmVariable(y));
        auto* shapes = machine.AllocTableObject();
        body->Set(&machine, "_hostShapes", gmVariable(shapes));
        auto* shape = machine.AllocTableObject();
        shapes->Set(&machine, 0, gmVariable(shape));
        shape->Set(&machine, "r", gmVariable(radius));
        return shell;
    };
    const gmVariable actor = fixture("AIActor", 0, 0, 1, false);
    const gmVariable near = fixture("AITarget", 5, 0, 1, true);
    const gmVariable large = fixture("AITarget", 6, 0, 4, true);
    const gmVariable tie = fixture("AITarget", -5, 0, 1, true);
    gmVariable result;
    if (!invoke(gm_aiFindClosestPlayer, {actor}, result) || result.m_type != GM_NULL ||
        !invoke(gm_entityFlush, {}, result)) return false;
    auto equal = [](const gmVariable& a, const gmVariable& b) {
        return a.m_type == GM_TABLE && b.m_type == GM_TABLE && a.m_value.m_ref == b.m_value.m_ref;
    };
    if (!invoke(gm_aiFindClosestPlayer, {actor}, result) || !equal(result, near) ||
        !invoke(gm_aiFindClosestPlayer, {actor, gmVariable(1)}, result) || !equal(result, large) ||
        !invoke(gm_aiFindClosestPlayer, {actor, gmVariable(2)}, result) || !equal(result, near) ||
        !invoke(gm_aiFindClosestPlayer, {actor, gmVariable(1.0f)}, result) || !equal(result, near) ||
        !invoke(gm_aiFindClosestPlayer, {makeVec(&machine, 0, 0), gmVariable(1)}, result) ||
        !equal(result, large) ||
        !invoke(gm_aiFindClosestEntity, {actor}, result) || !equal(result, actor)) return false;
    const gmVariable type(machine.AllocStringObject("AITarget"));
    if (!invoke(gm_aiFindClosestEntity, {type, actor}, result) || !equal(result, near) ||
        !invoke(gm_aiFindClosestEntity, {type, actor, gmVariable(2)}, result) || !equal(result, large))
        return false;
    auto* largeEntity = (gmTableObject*)GM_MOBJECT(&machine, large.m_value.m_ref);
    largeEntity->Set(&machine, "_hostEnabled", gmVariable(0));
    if (!invoke(gm_aiFindClosestPlayer, {actor, gmVariable(1)}, result) || !equal(result, large))
        return false;
    const gmVariable late = fixture("AITarget", 1, 0, 0, true);
    if (!invoke(gm_aiFindClosestPlayer, {actor}, result) || !equal(result, near) ||
        failed(callMethod(machine, near, "tagForDeletion", nullptr, 0, nullptr)) ||
        !invoke(gm_aiFindClosestPlayer, {actor}, result) || !equal(result, near) ||
        !invoke(gm_entityFlush, {}, result) ||
        !invoke(gm_aiFindClosestPlayer, {actor}, result) || !equal(result, late)) return false;
    auto* actorBody = aiPrimaryBody(&machine, aiEntityPhysics(&machine,
        (gmTableObject*)GM_MOBJECT(&machine, actor.m_value.m_ref)));
    auto* targetBody = aiPrimaryBody(&machine, aiEntityPhysics(&machine,
        (gmTableObject*)GM_MOBJECT(&machine, tie.m_value.m_ref)));
    for (const auto& [x, y, expected] : {
             std::tuple{5.0f, 0.0f, 0}, {0.0f, 5.0f, 1}, {0.0f, -5.0f, -1}, {-5.0f, 0.0f, 1}}) {
        targetBody->Set(&machine, "x", gmVariable(x));
        targetBody->Set(&machine, "y", gmVariable(y));
        if (!invoke(gm_aiGetWhichSide, {actor, tie}, result) ||
            result.m_type != GM_INT || result.m_value.m_int != expected) return false;
    }
    for (const auto& [x, y, expected] : {
             std::tuple{6.0f, 0.0f, 1}, {6.01f, 0.0f, 0}, {5.0f, 0.99f, 1},
             {5.0f, 1.0f, 0}, {-0.5f, 0.0f, 0}}) {
        targetBody->Set(&machine, "x", gmVariable(x));
        targetBody->Set(&machine, "y", gmVariable(y));
        if (!invoke(gm_aiIsInFront, {actor, tie, gmVariable(5), gmVariable(0)}, result) ||
            result.m_type != GM_INT || result.m_value.m_int != expected) return false;
    }
    targetBody->Set(&machine, "x", gmVariable(3.0f));
    targetBody->Set(&machine, "y", gmVariable(4.0f));
    targetBody->Set(&machine, "vx", gmVariable(0.0f));
    targetBody->Set(&machine, "vy", gmVariable(1.0f));
    float x, y;
    if (!invoke(gm_aiLeadTarget, {actor, tie, gmVariable(5)}, result) ||
        !vecXY(&machine, result, x, y) ||
        std::fabs(x - 3.0f / std::sqrt(34.0f)) > 0.000001f ||
        std::fabs(y - 5.0f / std::sqrt(34.0f)) > 0.000001f ||
        std::fabs(fieldFloat(actorBody, &machine, "ang", 0) - std::atan2(5.0f, 3.0f)) > 0.000001f)
        return false;
    actorBody->Set(&machine, "ang", gmVariable(0.7f));
    targetBody->Set(&machine, "x", gmVariable(0.0f));
    targetBody->Set(&machine, "y", gmVariable(0.0f));
    if (!invoke(gm_aiLeadTarget, {actor, tie, gmVariable(5)}, result) ||
        !vecXY(&machine, result, x, y) || x != 0 || y != 0 ||
        fieldFloat(actorBody, &machine, "ang", 0) != 0.7f) return false;
    if (!invoke(gm_aiGetWhichSide, {actor, tie}, result) ||
        result.m_type != GM_INT || result.m_value.m_int != -1) return false;
    targetBody->Set(&machine, "x", gmVariable(5.0f));
    targetBody->Set(&machine, "vx", gmVariable(-1.0f));
    targetBody->Set(&machine, "vy", gmVariable(0.0f));
    if (!invoke(gm_aiLeadTarget, {actor, tie, gmVariable(1)}, result) ||
        !vecXY(&machine, result, x, y) || x != 0 || y != 0 ||
        fieldFloat(actorBody, &machine, "ang", 0) != 0.7f ||
        !invoke(gm_aiLeadTarget, {actor, tie, gmVariable(-1)}, result) ||
        !vecXY(&machine, result, x, y) || x != 1 || y != 0) return false;
    auto* shapes = (gmTableObject*)GM_MOBJECT(&machine,
        targetBody->Get(&machine, "_hostShapes").m_value.m_ref);
    auto* sensor = machine.AllocTableObject();
    shapes->Set(&machine, 1, gmVariable(sensor));
    sensor->Set(&machine, "r", gmVariable(4.0f));
    sensor->Set(&machine, "sensor", gmVariable(1));
    targetBody->Set(&machine, "x", gmVariable(9.0f));
    if (!invoke(gm_aiIsInFront, {actor, tie, gmVariable(5), gmVariable(0)}, result) ||
        result.m_type != GM_INT || result.m_value.m_int != 1 ||
        invoke(gm_aiLeadTarget, {actor, tie, gmVariable(0)}, result) ||
        invoke(gm_aiLeadTarget, {actor, tie, gmVariable(std::numeric_limits<float>::infinity())}, result))
        return false;
    auto* actorEntity = (gmTableObject*)GM_MOBJECT(&machine, actor.m_value.m_ref);
    actorEntity->Set(&machine, "_hostPlayer", gmVariable(1));
    if (!invoke(gm_aiFindClosestPlayer, {actor}, result) || !equal(result, actor)) return false;
    actorEntity->Set(&machine, "_hostPlayer", gmVariable(0));
    auto* lateBody = aiPrimaryBody(&machine, aiEntityPhysics(&machine,
        (gmTableObject*)GM_MOBJECT(&machine, late.m_value.m_ref)));
    lateBody->Set(&machine, "_hostRetired", gmVariable(1));
    return invoke(gm_aiFindClosestPlayer, {actor}, result) && equal(result, large);
}

bool entityFlushContract() {
    gmMachine machine;
    auto* all = machine.AllocTableObject();
    auto* main = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    machine.GetGlobals()->Set(&machine, "__ss_active", gmVariable(main));
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    machine.GetGlobals()->Set(&machine, "flushDefinition", def);
    auto invoke = [&](gmVariable object, const char* method, std::initializer_list<gmVariable> args = {}) {
        return !failed(callMethod(machine, object, method, args.begin(), (int)args.size(), nullptr));
    };
    if (!invoke(def, "addCircle", {gmVariable(1)})) return false;
    gmTableObject* entities[3];
    gmTableObject* bodies[3];
    for (int i = 0; i < 3; ++i) {
        entities[i] = machine.AllocTableObject();
        all->Set(&machine, i, gmVariable(entities[i]));
        auto* physics = machine.AllocTableObject();
        bindPhysics(&machine, physics);
        entities[i]->Set(&machine, "PhysicsData", gmVariable(physics));
        physics->Set(&machine, "_hostOwner", gmVariable(entities[i]));
        const gmVariable body = makeBody(&machine);
        bodies[i] = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
        bodies[i]->Set(&machine, "_hostPhysics", gmVariable(physics));
        physicsBodyList(&machine, physics)->Set(&machine, 0, body);
        physics->Set(&machine, "body", body);
        if (!invoke(body, "appendShapes", {def})) return false;
    }
    main->Set(&machine, "player", gmVariable(entities[0]));
    entities[2]->Set(&machine, "_hostDelete", gmVariable(1));
    g_touches = {{entities[0], entities[1]}, {entities[0], entities[2]}};
    g_playerContacts = {{entities[1], 0, 1, 0, 0}, {entities[2], 0, 1, 0, 0}};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_entityFlush),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr))) return false;
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    auto* survivors = rooted.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref) : nullptr;
    const gmVariable registry = machine.GetGlobals()->Get(&machine, "__ss_shapesByID");
    auto* shapes = registry.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, registry.m_value.m_ref) : nullptr;
    if (!survivors || survivors->Count() != 2 || survivors->Get(0).m_value.m_ref != gmVariable(entities[0]).m_value.m_ref ||
        survivors->Get(1).m_value.m_ref != gmVariable(entities[1]).m_value.m_ref || !shapes ||
        shapes->Get(0).m_type != GM_TABLE || shapes->Get(1).m_type != GM_TABLE ||
        shapes->Get(2).m_type != GM_NULL || fieldFloat(bodies[2], &machine, "_hostRetired", 0) != 1 ||
        g_touches.size() != 1 || g_touches[0].second != entities[1] ||
        g_playerContacts.size() != 1 || g_playerContacts[0].ground != entities[1])
        return false;
    g_touches.clear();
    g_playerContacts.clear();
    const gmVariable physics = entities[1]->Get(&machine, "PhysicsData");
    const gmVariable player(entities[0]);
    gmVariable info, allSensors;
    auto sensorsOnly = [&]() {
        if (failed(callMethod(machine, physics, "getCollisionInfo", &player, 1, &info)) ||
            failed(callMethod(machine, info, "isAllSensors", nullptr, 0, &allSensors)) ||
            allSensors.m_type != GM_INT) return -1;
        return allSensors.m_value.m_int;
    };
    if (sensorsOnly() != 0) return false;
    const gmVariable playerShape = shapes->Get(0);
    shapes->Set(&machine, 0, gmVariable(GM_NULL, 0));
    if (sensorsOnly() != 1) return false;
    shapes->Set(&machine, 0, playerShape);
    if (sensorsOnly() != 0) return false;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_deleteAllEntities),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr))) return false;
    if (fieldFloat(bodies[0], &machine, "_hostRetired", 0) != 1 ||
        fieldFloat(bodies[1], &machine, "_hostRetired", 0) != 1 ||
        machine.GetGlobals()->Get(&machine, "__ss_shapesByID").m_type != GM_NULL) return false;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_entityFlush),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr))) return false;
    const gmVariable afterDelete = machine.GetGlobals()->Get(&machine, "__ss_all");
    return afterDelete.m_type == GM_TABLE &&
        ((gmTableObject*)GM_MOBJECT(&machine, afterDelete.m_value.m_ref))->Count() == 0;
}

bool editSensorContract(gmMachine& machine) {
    auto* shell = machine.AllocTableObject();
    auto* behavior = machine.AllocTableObject();
    shell->Set(&machine, "_hostBehavior", gmVariable(behavior));
    behavior->Set(&machine, "Entity", gmVariable(shell));
    machine.GetGlobals()->Set(&machine, "editSensorContract", gmVariable(behavior));
    bindEntityShell(&machine, shell, "fixture");
    installEntityBehaviorMethods(&machine, behavior);
    auto flag = [&](gmTableObject* receiver, const char* method) {
        gmVariable result;
        if (failed(callMethod(machine, gmVariable(receiver), method, nullptr, 0, &result)) ||
            result.m_type != GM_INT) return -1;
        return result.m_value.m_int;
    };
    const gmVariable enabled(1), disabled(0);
    if (flag(shell, "isPlacing") != 0 ||
        failed(callMethod(machine, gmVariable(behavior), "setIsPlacing", &enabled, 1, nullptr)) ||
        flag(shell, "isPlacing") != 1 || flag(behavior, "isBeingEdited") != 0 ||
        failed(callMethod(machine, gmVariable(shell), "setIsPlacing", &disabled, 1, nullptr)) ||
        flag(behavior, "isPlacing") != 0) return false;
    if (flag(shell, "isSauceBase") != 0 || flag(behavior, "isStaticDraw") != 0 ||
        failed(callMethod(machine, gmVariable(behavior), "setIsSauceBase", &enabled, 1, nullptr)) ||
        failed(callMethod(machine, gmVariable(shell), "setIsStaticDraw", &enabled, 1, nullptr)) ||
        flag(shell, "isSauceBase") != 1 || flag(behavior, "isStaticDraw") != 1 ||
        failed(callMethod(machine, gmVariable(shell), "setIsSauceBase", &disabled, 1, nullptr)) ||
        flag(behavior, "isSauceBase") != 0 || flag(shell, "isStaticDraw") != 1 ||
        failed(callMethod(machine, gmVariable(behavior), "redrawSauceBase", nullptr, 0, nullptr)))
        return false;
    const gmVariable body = makeBody(&machine);
    behavior->Set(&machine, "body", body);
    auto* bodyTable = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    behavior->Set(&machine, "definition", def);
    const gmVariable boxArgs[] = {gmVariable(2), gmVariable(2)};
    const gmVariable mass(7), category(4), mask(8);
    if (failed(callMethod(machine, def, "addBox", boxArgs, 2, nullptr)) ||
        failed(callMethod(machine, def, "setMass", &mass, 1, nullptr)) ||
        failed(callMethod(machine, def, "setCollisionCategory", &category, 1, nullptr)) ||
        failed(callMethod(machine, def, "setCategoriesToCollideWith", &mask, 1, nullptr)) ||
        failed(callMethod(machine, body, "appendShapes", &def, 1, nullptr))) return false;
    const gmVariable args[] = {gmVariable(4.0f), gmVariable(6.0f), body, makeVec(&machine, 1.5f, -2.0f)};
    if (failed(callMethod(machine, gmVariable(behavior), "setEditSensorBox", args, 4, nullptr))) return false;
    const gmVariable shapesValue = bodyTable->Get(&machine, "_hostShapes");
    auto* shapes = shapesValue.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, shapesValue.m_value.m_ref) : nullptr;
    if (!shapes || shapes->Count() != 2 ||
        std::fabs(fieldFloat(bodyTable, &machine, "mass", 0) - 28.0024f) > 0.0001f ||
        fieldFloat(bodyTable, &machine, "category", 0) != 4 ||
        fieldFloat(bodyTable, &machine, "collideWith", 0) != 8) return false;
    auto* sensor = (gmTableObject*)GM_MOBJECT(&machine, shapes->Get(1).m_value.m_ref);
    if (fieldFloat(sensor, &machine, "sensor", 0) != 1 ||
        fieldFloat(sensor, &machine, "category", 0) != 1 ||
        fieldFloat(sensor, &machine, "collideWith", -1) != 0 ||
        fieldFloat(sensor, &machine, "w", 0) != 4 ||
        fieldFloat(sensor, &machine, "h", 0) != 6 ||
        fieldFloat(sensor, &machine, "x", 0) != 1.5f ||
        fieldFloat(sensor, &machine, "y", 0) != -2 ||
        shell->Get(&machine, "_hostEditSensorBody").m_value.m_ref != body.m_value.m_ref) return false;
    HostShape other;
    other.fixture = machine.AllocTableObject();
    other.fixture->Set(&machine, "category", gmVariable(8));
    other.fixture->Set(&machine, "collideWith", gmVariable(4));
    HostShape solid;
    solid.body = bodyTable;
    solid.fixture = (gmTableObject*)GM_MOBJECT(&machine, shapes->Get(0).m_value.m_ref);
    HostShape edit = solid;
    edit.fixture = sensor;
    if (!shapeFiltersAllow(&machine, solid, other) || shapeFiltersAllow(&machine, edit, other)) return false;
    if (failed(callMethod(machine, gmVariable(shell), "setEditSensorBox", args, 3, nullptr)) ||
        shapes->Count() != 3) return false;
    sensor = (gmTableObject*)GM_MOBJECT(&machine, shapes->Get(2).m_value.m_ref);
    if (fieldFloat(sensor, &machine, "x", 1) != 0 ||
        fieldFloat(sensor, &machine, "y", 1) != 0 ||
        std::fabs(fieldFloat(bodyTable, &machine, "mass", 0) - 28.0048f) > 0.0001f)
        return false;
    const gmVariable staticBody = makeBody(&machine);
    behavior->Set(&machine, "staticBody", staticBody);
    const gmVariable zero(0), yes(1);
    if (failed(callMethod(machine, def, "setMass", &zero, 1, nullptr)) ||
        failed(callMethod(machine, def, "setIsSensor", &yes, 1, nullptr)) ||
        failed(callMethod(machine, staticBody, "appendShapes", &def, 1, nullptr))) return false;
    const gmVariable staticArgs[] = {gmVariable(1), gmVariable(1), staticBody};
    if (failed(callMethod(machine, gmVariable(shell), "setEditSensorBox", staticArgs, 3, nullptr))) return false;
    auto* staticTable = (gmTableObject*)GM_MOBJECT(&machine, staticBody.m_value.m_ref);
    return fieldFloat(staticTable, &machine, "mass", -1) == 0 &&
        fieldFloat(staticTable, &machine, "sensor", 0) == 1 &&
        fieldFloat(staticTable, &machine, "category", 0) == 4 &&
        fieldFloat(staticTable, &machine, "collideWith", 0) == 8;
}

bool bodyControlsContract(gmMachine& machine) {
    auto* physics = machine.AllocTableObject();
    bindPhysics(&machine, physics);
    machine.GetGlobals()->Set(&machine, "bodyControlsContract", gmVariable(physics));
    const gmVariable multi(physics);
    auto invoke = [&](gmVariable receiver, const char* method, std::initializer_list<gmVariable> args = {}) {
        return !failed(callMethod(machine, receiver, method, args.begin(), (int)args.size(), nullptr));
    };
    auto get = [&](gmVariable receiver, const char* method, float expected) {
        gmVariable result;
        return !failed(callMethod(machine, receiver, method, nullptr, 0, &result)) &&
            result.m_type == GM_FLOAT && std::fabs(result.m_value.m_float - expected) < 0.0001f;
    };
    if (!get(multi, "getRotateAcc", 0) || !invoke(multi, "thrust")) return false;
    const gmVariable body = makeBody(&machine), second = makeBody(&machine);
    auto* bodies = physicsBodyList(&machine, physics);
    bodies->Set(&machine, 0, body);
    bodies->Set(&machine, 1, second);
    auto* a = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
    auto* b = (gmTableObject*)GM_MOBJECT(&machine, second.m_value.m_ref);
    a->Set(&machine, "x", gmVariable(2.0f));
    a->Set(&machine, "y", gmVariable(-3.0f));
    gmVariable posArg(0), pos;
    if (failed(callMethod(machine, body, "getPosVec", &posArg, 1, &pos)) || pos.m_type != GM_TABLE) return false;
    auto* snapshot = (gmTableObject*)GM_MOBJECT(&machine, pos.m_value.m_ref);
    a->Set(&machine, "x", gmVariable(4.0f));
    if (fieldFloat(snapshot, &machine, "x", 0) != 2.0f || fieldFloat(snapshot, &machine, "y", 0) != -3.0f) return false;
    if (!get(body, "getThrustAcc", 999) || !get(body, "getBrakeAcc", 999) ||
        !get(multi, "getRotateAcc", 999) ||
        !invoke(body, "setThrustAcc", {gmVariable(100)}) ||
        !invoke(body, "setBrakeAcc", {gmVariable(25)}) ||
        !invoke(multi, "setRotateAcc", {gmVariable(50)}) ||
        !get(body, "getThrustAcc", 100) || !get(body, "getBrakeAcc", 25) ||
        !get(body, "getRotateAcc", 50) || !get(second, "getRotateAcc", 999)) return false;
    a->Set(&machine, "ang", gmVariable(1.57079632679f));
    a->Set(&machine, "maxSpeed", gmVariable(0.75f));
    if (!invoke(multi, "thrust") || !invoke(multi, "thrust") ||
        !invoke(multi, "brake") || !invoke(multi, "brake") ||
        !invoke(multi, "rotateLeft") || !invoke(multi, "rotateLeft")) return false;
    stepBodyPrePhysics(machine, a, 16.666666f);
    if (std::fabs(fieldFloat(a, &machine, "vx", 0)) > 0.0001f ||
        std::fabs(fieldFloat(a, &machine, "vy", 0) - 0.5f) > 0.0001f ||
        std::fabs(fieldFloat(a, &machine, "rotateVel", 0) - 0.5f) > 0.0001f ||
        fieldFloat(b, &machine, "vy", 0) != 0) return false;
    stepBodyPrePhysics(machine, a, 16.666666f);
    if (std::fabs(fieldFloat(a, &machine, "vy", 0) - 0.5f) > 0.0001f ||
        std::fabs(fieldFloat(a, &machine, "rotateVel", 0) - 0.5f) > 0.0001f) return false;
    if (!invoke(body, "thrust") || !invoke(multi, "reverseThrust") ||
        !invoke(multi, "rotateRight") || !invoke(multi, "rotateLeft")) return false;
    stepBodyPrePhysics(machine, a, 16.666666f);
    if (std::fabs(fieldFloat(a, &machine, "vy", 0) - 0.5f) > 0.0001f ||
        std::fabs(fieldFloat(a, &machine, "rotateVel", 0) - 0.5f) > 0.0001f) return false;
    if (!invoke(body, "rotate", {gmVariable(-100)}) || !invoke(body, "rotateLeft")) return false;
    stepBodyPrePhysics(machine, a, 16.666666f);
    if (std::fabs(fieldFloat(a, &machine, "rotateVel", 0)) > 0.0001f) return false;
    if (!invoke(body, "reverseThrust") || !invoke(body, "brake")) return false;
    stepBodyPrePhysics(machine, a, 16.666666f);
    return std::fabs(fieldFloat(a, &machine, "vy", 0) + 0.25f) < 0.0001f;
}

bool shapeRadiusContract(gmMachine& machine) {
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    const gmVariable body = makeBody(&machine);
    auto* roots = machine.AllocTableObject();
    roots->Set(&machine, 0, def);
    roots->Set(&machine, 1, body);
    machine.GetGlobals()->Set(&machine, "radiusContract", gmVariable(roots));
    auto invoke = [&](gmVariable receiver, const char* method, std::initializer_list<gmVariable> args) {
        return !failed(callMethod(machine, receiver, method, args.begin(), (int)args.size(), nullptr));
    };
    if (!invoke(def, "addCircle", {gmVariable(2.5f), gmVariable(10), gmVariable(-3)}) ||
        !invoke(def, "addBox", {gmVariable(2), gmVariable(4), gmVariable(8), gmVariable(5), gmVariable(0.7853981634f)}) ||
        !invoke(body, "appendShapes", {def})) return false;
    auto check = [&](int index, float expected) {
        gmVariable arg(index), result;
        return !failed(callMethod(machine, body, "getShapeRadius", &arg, 1, &result)) &&
            result.m_type == GM_FLOAT && std::abs(result.m_value.m_float - expected) < 0.0001f;
    };
    if (!check(0, 2.5f) || !check(1, 3 * std::sqrt(2.0f))) return false;
    auto dimension = [&](gmVariable receiver, const char* method, int index, float expected) {
        const gmVariable args[] = {gmVariable(index), gmVariable(0)};
        gmVariable result;
        return !failed(callMethod(machine, receiver, method, args, 2, &result)) &&
            result.m_type == GM_FLOAT && std::abs(result.m_value.m_float - expected) < 0.0001f;
    };
    if (!dimension(body, "getShapeWidth", 0, 5) || !dimension(body, "getShapeHeight", 0, 5) ||
        !dimension(body, "getShapeWidth", 1, 3 * std::sqrt(2.0f)) ||
        !dimension(body, "getShapeHeight", 1, 3 * std::sqrt(2.0f))) return false;
    auto* physics = machine.AllocTableObject();
    bindPhysics(&machine, physics);
    roots->Set(&machine, 2, gmVariable(physics));
    auto* bodies = physicsBodyList(&machine, physics);
    bodies->Set(&machine, 0, body);
    bodies->Set(&machine, 1, body);
    gmVariable args[] = {gmVariable(1), gmVariable(0)}, result;
    return !failed(callMethod(machine, gmVariable(physics), "getShapeRadius", args, 2, &result)) &&
        result.m_type == GM_FLOAT && std::abs(result.m_value.m_float - 3 * std::sqrt(2.0f)) < 0.0001f &&
        dimension(gmVariable(physics), "getShapeWidth", 0, 5) &&
        dimension(gmVariable(physics), "getShapeHeight", 1, 3 * std::sqrt(2.0f));
}

bool multibodyMassAndRotationContract(gmMachine& machine) {
    auto* physics = machine.AllocTableObject();
    bindPhysics(&machine, physics);
    machine.GetGlobals()->Set(&machine, "massRotationContract", gmVariable(physics));
    const gmVariable receiver(physics);
    auto getFloat = [&](const char* name, float expected) {
        gmVariable result;
        return !failed(callMethod(machine, receiver, name, nullptr, 0, &result)) &&
            result.m_type == GM_FLOAT && result.m_value.m_float == expected;
    };
    auto getRotationResponse = [&](gmVariable object, int expected) {
        gmVariable result;
        return !failed(callMethod(machine, object, "doesRotationResponse", nullptr, 0, &result)) &&
            result.m_type == GM_INT && result.m_value.m_int == expected;
    };
    const gmVariable velocity(3.0f);
    if (!getFloat("getMass", -1) || !getFloat("getRotateVel", 0) ||
        !getRotationResponse(receiver, 0) ||
        failed(callMethod(machine, receiver, "setRotateVel", &velocity, 1, nullptr))) return false;
    const gmVariable first = makeBody(&machine), second = makeBody(&machine);
    auto* bodies = physicsBodyList(&machine, physics);
    bodies->Set(&machine, 0, first);
    bodies->Set(&machine, 1, second);
    auto* a = (gmTableObject*)GM_MOBJECT(&machine, first.m_value.m_ref);
    auto* b = (gmTableObject*)GM_MOBJECT(&machine, second.m_value.m_ref);
    a->Set(&machine, "mass", gmVariable(2.0f));
    b->Set(&machine, "mass", gmVariable(5.0f));
    b->Set(&machine, "rotateVel", gmVariable(7.0f));
    if (!getFloat("getMass", 5) ||
        failed(callMethod(machine, receiver, "setRotateVel", &velocity, 1, nullptr)) ||
        !getFloat("getRotateVel", 3) || fieldFloat(b, &machine, "rotateVel", 0) != 7 ||
        !getRotationResponse(receiver, 1)) return false;
    b->Set(&machine, "mass", gmVariable(0.0f));
    if (!getFloat("getMass", 0)) return false;
    a->Set(&machine, "mass", gmVariable(0.0f));
    if (!getRotationResponse(first, 1) || !getRotationResponse(receiver, 1)) return false;
    a->Set(&machine, "rotationResponse", gmVariable(0));
    if (!getRotationResponse(first, 0) || !getRotationResponse(receiver, 0)) return false;
    auto* createdPhysics = machine.AllocTableObject();
    bindPhysics(&machine, createdPhysics);
    machine.GetGlobals()->Set(&machine, "fixedRotationContract", gmVariable(createdPhysics));
    auto* options = machine.AllocTableObject();
    options->Set(&machine, "fixedRotation", gmVariable(1));
    const gmVariable optionArg(options), created(createdPhysics);
    if (failed(callMethod(machine, created, "createBody", &optionArg, 1, nullptr))) return false;
    const gmVariable createdBody = physicsBodyList(&machine, createdPhysics)->Get(0);
    if (createdBody.m_type != GM_TABLE || !getRotationResponse(createdBody, 0)) return false;
    auto* fixed = (gmTableObject*)GM_MOBJECT(&machine, createdBody.m_value.m_ref);
    if (failed(callMethod(machine, createdBody, "setMass", &velocity, 1, nullptr)) ||
        bodyInverseInertia(&machine, fixed) != 0) return false;
    options->Set(&machine, "fixedRotation", gmVariable(0.5f));
    if (failed(callMethod(machine, created, "createBody", &optionArg, 1, nullptr))) return false;
    const gmVariable unfixed = physicsBodyList(&machine, createdPhysics)->Get(1);
    return unfixed.m_type == GM_TABLE && getRotationResponse(unfixed, 1);
}

bool multibodyDirectionContract(gmMachine& machine) {
    auto* physics = machine.AllocTableObject();
    bindPhysics(&machine, physics);
    machine.GetGlobals()->Set(&machine, "directionContract", gmVariable(physics));
    const gmVariable receiver(physics);
    gmVariable out;
    if (failed(callMethod(machine, receiver, "getDir", nullptr, 0, &out)) || out.m_type != GM_NULL)
        return false;
    auto* bodies = physicsBodyList(&machine, physics);
    const gmVariable first = makeBody(&machine), second = makeBody(&machine);
    bodies->Set(&machine, 0, first);
    bodies->Set(&machine, 1, second);
    const gmVariable args[] = {gmVariable(0), gmVariable(4)};
    if (failed(callMethod(machine, receiver, "setDir", args, 2, nullptr))) return false;
    auto* a = (gmTableObject*)GM_MOBJECT(&machine, first.m_value.m_ref);
    auto* b = (gmTableObject*)GM_MOBJECT(&machine, second.m_value.m_ref);
    if (std::abs(fieldFloat(a, &machine, "ang", 0) - 1.57079632679f) > 0.00001f ||
        std::abs(fieldFloat(b, &machine, "ang", 0) - 1.57079632679f) > 0.00001f ||
        failed(callMethod(machine, receiver, "getDir", nullptr, 0, &out)) || out.m_type != GM_TABLE)
        return false;
    auto* dir = (gmTableObject*)GM_MOBJECT(&machine, out.m_value.m_ref);
    if (std::abs(fieldFloat(dir, &machine, "x", 1)) > 0.00001f ||
        std::abs(fieldFloat(dir, &machine, "y", 0) - 1) > 0.00001f) return false;
    const gmVariable vector = makeVec(&machine, -3, 0);
    return !failed(callMethod(machine, receiver, "setDir", &vector, 1, nullptr)) &&
        std::abs(fieldFloat(a, &machine, "ang", 0) - 3.14159265359f) < 0.00001f &&
        std::abs(fieldFloat(b, &machine, "ang", 0) - 3.14159265359f) < 0.00001f;
}

bool multibodyRadiusContract(gmMachine& machine) {
    auto* physics = machine.AllocTableObject();
    bindPhysics(&machine, physics);
    machine.GetGlobals()->Set(&machine, "multibodyRadiusContract", gmVariable(physics));
    const gmVariable receiver(physics);
    auto radius = [&](float expected) {
        gmVariable result;
        return !failed(callMethod(machine, receiver, "getRadius", nullptr, 0, &result)) &&
            result.m_type == GM_FLOAT && std::abs(result.m_value.m_float - expected) < 0.0001f;
    };
    if (!radius(0)) return false;
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    physics->Set(&machine, "_contractDef", def);
    const gmVariable first = makeBody(&machine), second = makeBody(&machine);
    auto* bodies = physicsBodyList(&machine, physics);
    bodies->Set(&machine, 0, first);
    bodies->Set(&machine, 1, second);
    auto invoke = [&](gmVariable object, const char* method, std::initializer_list<gmVariable> args) {
        return !failed(callMethod(machine, object, method, args.begin(), (int)args.size(), nullptr));
    };
    if (!invoke(def, "addCircle", {gmVariable(2), gmVariable(0), gmVariable(0)}) ||
        !invoke(def, "addCircle", {gmVariable(1), gmVariable(10), gmVariable(0)}) ||
        !invoke(first, "appendShapes", {def}) || !invoke(def, "reset", {}) ||
        !invoke(def, "addCircle", {gmVariable(2), gmVariable(0), gmVariable(0)}) ||
        !invoke(second, "appendShapes", {def})) return false;
    auto* firstBody = (gmTableObject*)GM_MOBJECT(&machine, first.m_value.m_ref);
    auto* secondBody = (gmTableObject*)GM_MOBJECT(&machine, second.m_value.m_ref);
    firstBody->Set(&machine, "ang", gmVariable(1.57079632679f));
    secondBody->Set(&machine, "x", gmVariable(20.0f));
    if (!radius(14.25f)) return false;

    auto* polygonPhysics = machine.AllocTableObject();
    bindPhysics(&machine, polygonPhysics);
    machine.GetGlobals()->Set(&machine, "polygonRadiusContract", gmVariable(polygonPhysics));
    const gmVariable polygonBody = makeBody(&machine);
    physicsBodyList(&machine, polygonPhysics)->Set(&machine, 0, polygonBody);
    auto* points = machine.AllocTableObject();
    polygonPhysics->Set(&machine, "_contractPoints", gmVariable(points));
    points->Set(&machine, 0, makeVec(&machine, 0, 0));
    points->Set(&machine, 1, makeVec(&machine, 6, 0));
    points->Set(&machine, 2, makeVec(&machine, 0, 3));
    if (!invoke(def, "reset", {}) ||
        !invoke(def, "addPolygon", {gmVariable(points), gmVariable(3)}) ||
        !invoke(def, "addCircle", {gmVariable(1), gmVariable(8), gmVariable(0)}) ||
        !invoke(polygonBody, "appendShapes", {def})) return false;
    gmVariable result;
    if (failed(callMethod(machine, gmVariable(polygonPhysics), "getRadius", nullptr, 0, &result)) ||
        result.m_type != GM_FLOAT || std::abs(result.m_value.m_float - 5.0f) >= 0.0001f) return false;

    auto* edgePhysics = machine.AllocTableObject();
    bindPhysics(&machine, edgePhysics);
    machine.GetGlobals()->Set(&machine, "edgeRadiusContract", gmVariable(edgePhysics));
    const gmVariable edgeBody = makeBody(&machine);
    physicsBodyList(&machine, edgePhysics)->Set(&machine, 0, edgeBody);
    if (!invoke(def, "reset", {}) ||
        !invoke(def, "addEdges", {gmVariable(points), gmVariable(2), gmVariable(0)}) ||
        !invoke(def, "addCircle", {gmVariable(1), gmVariable(8), gmVariable(0)}) ||
        !invoke(edgeBody, "appendShapes", {def})) return false;
    return !failed(callMethod(machine, gmVariable(edgePhysics), "getRadius", nullptr, 0, &result)) &&
        result.m_type == GM_FLOAT && std::abs(result.m_value.m_float - 4.5f) < 0.0001f;
}

bool fixtureFilterContract(gmMachine& machine) {
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    const gmVariable targetBody = makeBody(&machine), queryBody = makeBody(&machine);
    auto* target = machine.AllocTableObject();
    auto* targetPhysics = machine.AllocTableObject();
    auto* queryPhysics = machine.AllocTableObject();
    bindPhysics(&machine, targetPhysics);
    bindPhysics(&machine, queryPhysics);
    physicsBodyList(&machine, targetPhysics)->Set(&machine, 0, targetBody);
    physicsBodyList(&machine, queryPhysics)->Set(&machine, 0, queryBody);
    target->Set(&machine, "PhysicsData", gmVariable(targetPhysics));
    auto* roots = machine.AllocTableObject();
    roots->Set(&machine, 0, def);
    roots->Set(&machine, 1, targetBody);
    roots->Set(&machine, 2, queryBody);
    roots->Set(&machine, 3, gmVariable(target));
    roots->Set(&machine, 4, gmVariable(queryPhysics));
    machine.GetGlobals()->Set(&machine, "fixtureContract", gmVariable(roots));
    auto invoke = [&](gmVariable receiver, const char* method, std::initializer_list<gmVariable> args) {
        return !failed(callMethod(machine, receiver, method, args.begin(), (int)args.size(), nullptr));
    };
    auto check = [&](gmVariable receiver, const char* method, std::initializer_list<gmVariable> args, int expected) {
        gmVariable result;
        return !failed(callMethod(machine, receiver, method, args.begin(), (int)args.size(), &result)) &&
            result.m_type == GM_INT && result.m_value.m_int == expected;
    };
    const gmVariable one(1), two(2), four(4), zero(0), all(65535);
    if (!invoke(def, "addCircle", {gmVariable(1.0f), zero, zero}) ||
        !invoke(def, "setCollisionCategory", {one}) ||
        !invoke(def, "setCategoriesToCollideWith", {four}) ||
        !invoke(targetBody, "appendShapes", {def}) ||
        !invoke(def, "reset", {}) ||
        !invoke(def, "addCircle", {gmVariable(1.0f), gmVariable(10), zero}) ||
        !invoke(def, "setCollisionCategory", {two}) ||
        !invoke(def, "setCategoriesToCollideWith", {four}) ||
        !invoke(targetBody, "appendShapes", {def}) ||
        !invoke(def, "reset", {}) ||
        !invoke(def, "addCircle", {gmVariable(1.0f), gmVariable(20), zero}) ||
        !invoke(def, "setIsSensor", {one}) ||
        !invoke(def, "setCollisionCategory", {zero}) ||
        !invoke(def, "setCategoriesToCollideWith", {zero}) ||
        !invoke(targetBody, "appendShapes", {def}) ||
        !invoke(def, "reset", {}) ||
        !invoke(def, "addCircle", {gmVariable(1.0f), zero, zero}) ||
        !invoke(def, "setCollisionCategory", {four}) ||
        !invoke(def, "setCategoriesToCollideWith", {two}) ||
        !invoke(queryBody, "appendShapes", {def})) return false;
    auto* query = (gmTableObject*)GM_MOBJECT(&machine, queryBody.m_value.m_ref);
    query->Set(&machine, "x", gmVariable(10.0f));
    if (!check(targetBody, "getCollisionCategory", {}, 1) ||
        !check(targetBody, "getShapeCategoriesToCollideWith", {one}, 4) ||
        fillShapeContacts(&machine, queryPhysics, target, nullptr) != 1) return false;
    auto* allEntities = machine.AllocTableObject();
    allEntities->Set(&machine, 0, gmVariable(target));
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(allEntities));
    auto rayHit = [&](int category, int mask) {
        const gmVariable args[] = {makeVec(&machine, 8, 0), makeVec(&machine, 12, 0),
                                   zero, one, gmVariable(GM_NULL, 0), gmVariable(GM_NULL, 0),
                                   gmVariable(category), gmVariable(mask)};
        gmVariable result;
        return !failed(callFunction(machine, machine.AllocFunctionObject(gm_raycastOne),
                                    gmVariable(GM_NULL, 0), args, 8, &result)) &&
            result.m_type == GM_INT && result.m_value.m_int != 0;
    };
    auto* targetTable = (gmTableObject*)GM_MOBJECT(&machine, targetBody.m_value.m_ref);
    HostGround ground;
    ground.filterMasks = true;
    bodyShapes(&machine, targetTable, ground.shapes);
    std::vector<HostShape> moving;
    bodyShapes(&machine, query, moving);
    if (!rayHit(4, 2) || rayHit(4, 1) || rayHit(1, 2) ||
        !separateGroundGeometry(ground, 10, 0, 1, &machine, query).hit ||
        !separateBodyGround(&machine, query, moving, ground).hit) return false;
    target->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("ContractGround")));
    target->Set(&machine, "configureData", gmVariable(machine.AllocTableObject()));
    target->Set(&machine, "mainpb", targetBody);
    targetPhysics->Set(&machine, "body", targetBody);
    if (!rayHit(4, 2) || fillShapeContacts(&machine, queryPhysics, target, nullptr) != 1) return false;
    auto* contacts = machine.AllocTableObject();
    roots->Set(&machine, 5, gmVariable(contacts));
    if (fillShapeContacts(&machine, queryPhysics, target, contacts) != 1) return false;
    auto* snapshot = machine.AllocTableObject();
    snapshot->Set(&machine, "physics", gmVariable(queryPhysics));
    snapshot->Set(&machine, "other", gmVariable(target));
    snapshot->Set(&machine, "contacts", gmVariable(contacts));
    roots->Set(&machine, 6, gmVariable(snapshot));
    if (!invoke(targetBody, "setShapeCategoriesToCollideWith", {one, zero}) ||
        fillShapeContacts(&machine, queryPhysics, target, nullptr) != 0 ||
        rayHit(4, 2) || separateGroundGeometry(ground, 10, 0, 1, &machine, query).hit ||
        separateBodyGround(&machine, query, moving, ground).hit) return false;
    {
        ScopedHostContactSnapshot saved(machine, snapshot);
        if (fillShapeContacts(&machine, queryPhysics, target, nullptr) != 0) return false;
    }
    if (!invoke(targetBody, "setCategoriesToCollideWith", {four}) ||
        !check(targetBody, "getShapeCategoriesToCollideWith", {zero}, 4) ||
        !check(targetBody, "getShapeCategoriesToCollideWith", {one}, 4) ||
        fillShapeContacts(&machine, queryPhysics, target, nullptr) != 1 ||
        !invoke(queryBody, "setCategoriesToCollideWith", {one}) ||
        fillShapeContacts(&machine, queryPhysics, target, nullptr) != 0) return false;
    if (!invoke(def, "reset", {})) return false;
    auto* definition = (gmTableObject*)GM_MOBJECT(&machine, def.m_value.m_ref);
    if (fieldFloat(definition, &machine, "category", -1) != 1 ||
        fieldFloat(definition, &machine, "collideWith", -1) != 65535) return false;
    const gmVariable idIndex(2);
    gmVariable id, fixture;
    if (failed(callMethod(machine, targetBody, "getShapeObjectID", &idIndex, 1, &id)) ||
        failed(callMethod(machine, gmVariable(targetPhysics), "getShapeByID", &id, 1, &fixture)) ||
        fixture.m_type != GM_TABLE) return false;
    query->Set(&machine, "x", gmVariable(20.0f));
    if (!invoke(queryBody, "setCategoriesToCollideWith", {all}) ||
        fillShapeContacts(&machine, queryPhysics, target, nullptr) != 0 ||
        !invoke(fixture, "setCollisionCategory", {two}) ||
        fillShapeContacts(&machine, queryPhysics, target, nullptr) != 1 ||
        !invoke(fixture, "setCategoriesToCollideWith", {zero}) ||
        fillShapeContacts(&machine, queryPhysics, target, nullptr) != 0) return false;
    const auto surface = polygonFilterShape(&machine, targetTable);
    if (shapeFilter(&machine, surface, "category", 0) != 1) return false;
    return true;
}

bool collisionGroupAndAppendContract(gmMachine& machine) {
    auto* roots = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "collisionGroupContract", gmVariable(roots));
    auto* physics = machine.AllocTableObject();
    auto* queryPhysics = machine.AllocTableObject();
    auto* entity = machine.AllocTableObject();
    roots->Set(&machine, 0, gmVariable(physics));
    roots->Set(&machine, 1, gmVariable(queryPhysics));
    roots->Set(&machine, 2, gmVariable(entity));
    bindPhysics(&machine, physics);
    bindPhysics(&machine, queryPhysics);
    entity->Set(&machine, "PhysicsData", gmVariable(physics));
    const gmVariable first = makeBody(&machine), second = makeBody(&machine), query = makeBody(&machine);
    physicsBodyList(&machine, physics)->Set(&machine, 0, first);
    physicsBodyList(&machine, physics)->Set(&machine, 1, second);
    physicsBodyList(&machine, queryPhysics)->Set(&machine, 0, query);
    auto* secondTable = (gmTableObject*)GM_MOBJECT(&machine, second.m_value.m_ref);
    secondTable->Set(&machine, "x", gmVariable(10.0f));
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    roots->Set(&machine, 3, def);
    auto call = [&](gmVariable object, const char* method, std::initializer_list<gmVariable> args, gmVariable* out = nullptr) {
        return !failed(callMethod(machine, object, method, args.begin(), (int)args.size(), out));
    };
    gmVariable result;
    if (!call(def, "addCircle", {gmVariable(1), gmVariable(0), gmVariable(0)}) ||
        !call(gmVariable(physics), "appendShapes", {gmVariable(0), def, gmVariable(-20000001)}, &result) ||
        result.m_type != GM_INT || result.m_value.m_int != 0 ||
        !call(gmVariable(physics), "appendShapes", {gmVariable(1), def}, &result) ||
        result.m_type != GM_INT || result.m_value.m_int != 0 ||
        !call(query, "appendShapes", {def}, &result) ||
        result.m_type != GM_INT || result.m_value.m_int != 0) return false;
    auto* firstTable = (gmTableObject*)GM_MOBJECT(&machine, first.m_value.m_ref);
    auto* queryTable = (gmTableObject*)GM_MOBJECT(&machine, query.m_value.m_ref);
    std::vector<HostShape> firstShapes, secondShapes, queryShapes;
    bodyShapes(&machine, firstTable, firstShapes);
    bodyShapes(&machine, secondTable, secondShapes);
    bodyShapes(&machine, queryTable, queryShapes);
    if (firstShapes.size() != 1 || secondShapes.size() != 1 || queryShapes.size() != 1 ||
        shapeCollisionGroup(&machine, firstShapes[0]) != -20000001 ||
        shapeCollisionGroup(&machine, secondShapes[0]) != 0 ||
        !call(query, "setCollisionGroup", {gmVariable(-20000001)}) ||
        fillShapeContacts(&machine, queryPhysics, entity, nullptr) != 0 ||
        !call(query, "setCollisionGroup", {gmVariable(-20000002)}) ||
        fillShapeContacts(&machine, queryPhysics, entity, nullptr) != 1 ||
        !call(gmVariable(physics), "setCollisionGroup", {gmVariable(20000001)}) ||
        shapeCollisionGroup(&machine, secondShapes[0]) != 20000001 ||
        !call(query, "setCollisionGroup", {gmVariable(20000001)}) ||
        !call(query, "setCategoriesToCollideWith", {gmVariable(0)}) ||
        fillShapeContacts(&machine, queryPhysics, entity, nullptr) != 1) return false;
    if (!call(gmVariable(physics), "appendShapes", {gmVariable(0), def}, &result) ||
        result.m_type != GM_INT || result.m_value.m_int != 1) return false;
    firstShapes.clear();
    bodyShapes(&machine, firstTable, firstShapes);
    if (firstShapes.size() != 2 || shapeCollisionGroup(&machine, firstShapes[0]) != 20000001 ||
        shapeCollisionGroup(&machine, firstShapes[1]) != 0 ||
        fillShapeContacts(&machine, queryPhysics, entity, nullptr) != 1) return false;
    auto* contacts = machine.AllocTableObject();
    roots->Set(&machine, 4, gmVariable(contacts));
    if (!call(def, "reset", {}) ||
        !call(def, "setIsSensor", {gmVariable(1)}) ||
        !call(def, "setCollisionCategory", {gmVariable(0)}) ||
        !call(def, "setCategoriesToCollideWith", {gmVariable(0)}) ||
        !call(def, "addCircle", {gmVariable(1), gmVariable(0), gmVariable(0)}) ||
        !call(gmVariable(physics), "appendShapes", {gmVariable(0), def, gmVariable(20000001)}, &result) ||
        result.m_type != GM_INT || result.m_value.m_int != 2 ||
        fillShapeContacts(&machine, queryPhysics, entity, contacts) != 2) return false;
    firstShapes.clear();
    bodyShapes(&machine, firstTable, firstShapes);
    return firstShapes.size() == 3 && firstShapes[2].sensor &&
        shapeCollisionGroup(&machine, firstShapes[0]) == 20000001 &&
        shapeCollisionGroup(&machine, firstShapes[1]) == 0 &&
        shapeCollisionGroup(&machine, firstShapes[2]) == 20000001;
}

bool collisionQueryContract(gmMachine& machine) {
    resetGeometryIndex();
    auto* all = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    auto* a = machine.AllocTableObject();
    auto* b = machine.AllocTableObject();
    auto* shell = machine.AllocTableObject();
    auto* pa = machine.AllocTableObject();
    auto* pb = machine.AllocTableObject();
    all->Set(&machine, 0, gmVariable(a));
    all->Set(&machine, 1, gmVariable(b));
    b->Set(&machine, "Entity", gmVariable(shell));
    shell->Set(&machine, "_hostBehavior", gmVariable(b));
    bindPhysics(&machine, pa);
    bindPhysics(&machine, pb);
    a->Set(&machine, "PhysicsData", gmVariable(pa));
    b->Set(&machine, "PhysicsData", gmVariable(pb));
    pa->Set(&machine, "_hostOwner", gmVariable(a));
    pb->Set(&machine, "_hostOwner", gmVariable(b));
    const gmVariable bodyA = makeBody(&machine), bodyB = makeBody(&machine);
    physicsBodyList(&machine, pa)->Set(&machine, 0, bodyA);
    physicsBodyList(&machine, pb)->Set(&machine, 0, bodyB);
    auto* target = (gmTableObject*)GM_MOBJECT(&machine, bodyB.m_value.m_ref);
    target->Set(&machine, "x", gmVariable(3.0f));
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    machine.GetGlobals()->Set(&machine, "collisionQueryDef", def);
    auto call = [&](gmVariable object, const char* method, std::initializer_list<gmVariable> args) {
        return !failed(callMethod(machine, object, method, args.begin(), (int)args.size(), nullptr));
    };
    auto query = [&](const gmVariable* other, int count) {
        gmVariable result;
        if (failed(callMethod(machine, gmVariable(pa), "isColliding", other, count, &result)) ||
            result.m_type != GM_INT) return -1;
        return result.m_value.m_int;
    };
    const gmVariable targetShell(shell), targetBehavior(b), self(a);
    if (!call(def, "addCircle", {gmVariable(1)}) ||
        !call(bodyA, "appendShapes", {def}) || !call(bodyB, "appendShapes", {def}) ||
        query(nullptr, 0) != 0 || query(&targetShell, 1) != 0 || query(&self, 1) != 0) return false;
    target->Set(&machine, "x", gmVariable(1.0f));
    if (query(nullptr, 0) != 1 || query(&targetShell, 1) != 1 || query(&targetBehavior, 1) != 1 ||
        !call(bodyB, "setIsSensor", {gmVariable(1)}) || query(&targetShell, 1) != 1) return false;
    auto* snapshot = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_contactSnapshot", gmVariable(snapshot));
    auto* contacts = machine.AllocTableObject();
    snapshot->Set(&machine, "physics", gmVariable(pa));
    snapshot->Set(&machine, "other", gmVariable(b));
    snapshot->Set(&machine, "contacts", gmVariable(contacts));
    machine.GetGlobals()->Set(&machine, "__ss_contactSnapshot", gmVariable(GM_NULL, 0));
    if (fillShapeContacts(&machine, pa, b, contacts) != 1) return false;
    machine.GetGlobals()->Set(&machine, "__ss_contactSnapshot", gmVariable(snapshot));
    target->Set(&machine, "x", gmVariable(5.0f));
    if (query(nullptr, 0) != 1 || query(&targetShell, 1) != 1) return false;
    auto* sourceBody = (gmTableObject*)GM_MOBJECT(&machine, bodyA.m_value.m_ref);
    const gmVariable savedShapes = sourceBody->Get(&machine, "_hostShapes");
    const gmVariable zeroID(0);
    gmVariable sourceID;
    if (failed(callMethod(machine, bodyA, "getShapeObjectID", &zeroID, 1, &sourceID)) ||
        sourceID.m_type != GM_INT || sourceID.m_value.m_int != 0) return false;
    sourceBody->Set(&machine, "_hostShapes", gmVariable(machine.AllocTableObject()));
    if (query(&targetShell, 1) != 0) return false;
    sourceBody->Set(&machine, "_hostShapes", savedShapes);
    if (query(&targetShell, 1) != 1) return false;
    machine.GetGlobals()->Set(&machine, "__ss_contactSnapshot", gmVariable(GM_NULL, 0));
    if (query(nullptr, 0) != 0 || query(&targetShell, 1) != 0) return false;
    target->Set(&machine, "x", gmVariable(1.0f));
    if (
        !call(bodyA, "setCategoriesToCollideWith", {gmVariable(0)}) ||
        query(nullptr, 0) != 0 || query(&targetShell, 1) != 0 ||
        !call(bodyA, "setCategoriesToCollideWith", {gmVariable(65535)})) return false;
    b->Set(&machine, "_hostEnabled", gmVariable(0));
    if (query(nullptr, 0) != 0 || query(&targetShell, 1) != 0) return false;
    b->Set(&machine, "_hostEnabled", gmVariable(1));
    target->Set(&machine, "_hostRetired", gmVariable(1));
    return query(nullptr, 0) == 0 && query(&targetShell, 1) == 0;
}

bool collisionSensorContract(gmMachine& machine) {
    auto* physics = machine.AllocTableObject();
    auto* other = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "collisionSensorPhysics", gmVariable(physics));
    machine.GetGlobals()->Set(&machine, "collisionSensorOther", gmVariable(other));
    const gmVariable otherArg(other);
    gmVariable info;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_getCollisionInfo),
                            gmVariable(physics), &otherArg, 1, &info)) || info.m_type != GM_TABLE) return false;
    machine.GetGlobals()->Set(&machine, "collisionSensorInfo", info);
    auto* infoTable = (gmTableObject*)GM_MOBJECT(&machine, info.m_value.m_ref);
    auto* contacts = machine.AllocTableObject();
    infoTable->Set(&machine, "_contacts", gmVariable(contacts));
    auto* registry = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_shapesByID", gmVariable(registry));
    auto* sensor = machine.AllocTableObject();
    auto* solid = machine.AllocTableObject();
    sensor->Set(&machine, "sensor", gmVariable(1));
    solid->Set(&machine, "sensor", gmVariable(0));
    registry->Set(&machine, 101, gmVariable(sensor));
    registry->Set(&machine, 102, gmVariable(solid));
    registry->Set(&machine, 0, gmVariable(solid));
    auto addContact = [&](int myID, int otherID) {
        auto* contact = machine.AllocTableObject();
        contact->Set(&machine, "_myShape", gmVariable(myID));
        contact->Set(&machine, "_otherShape", gmVariable(otherID));
        contacts->Set(&machine, contacts->Count(), gmVariable(contact));
    };
    auto query = [&](int id) {
        const gmVariable arg(id);
        gmVariable result;
        if (failed(callMethod(machine, info, "isMyShapeCollidingWithSensorsOnly", &arg, 1, &result)) ||
            result.m_type != GM_INT) return -1;
        return result.m_value.m_int;
    };
    auto allSensors = [&]() {
        gmVariable result;
        if (failed(callMethod(machine, info, "isAllSensors", nullptr, 0, &result)) ||
            result.m_type != GM_INT) return -1;
        return result.m_value.m_int;
    };
    if (query(7) != 1 || allSensors() != 1) return false;
    addContact(7, 101);
    if (allSensors() != 1) return false;
    sensor->Set(&machine, "sensor", gmVariable(0));
    if (query(7) != 0 || allSensors() != 0) return false;
    sensor->Set(&machine, "sensor", gmVariable(1));
    addContact(8, 102);
    if (query(7) != 1 || query(8) != 0 || query(9) != 1 || allSensors() != 0) return false;
    addContact(9, 0);
    if (query(9) != 0) return false;
    solid->Set(&machine, "sensor", gmVariable(1));
    if (query(9) != 1) return false;
    sensor->Set(&machine, "sensor", gmVariable(0));
    registry->Set(&machine, 101, gmVariable(GM_NULL, 0));
    registry->Set(&machine, 102, gmVariable(GM_NULL, 0));
    registry->Set(&machine, 0, gmVariable(GM_NULL, 0));
    return query(7) == 1 && allSensors() == 1;
}

bool densityContract(gmMachine& machine) {
    auto* roots = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "densityContract", gmVariable(roots));
    auto invoke = [&](gmVariable receiver, const char* method, std::initializer_list<gmVariable> args = {}) {
        return !failed(callMethod(machine, receiver, method, args.begin(), (int)args.size(), nullptr));
    };
    auto near = [](float actual, float expected) { return std::fabs(actual - expected) < 0.0001f; };
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    roots->Set(&machine, "def", def);
    const gmVariable body = makeBody(&machine);
    roots->Set(&machine, "body", body);
    auto* b = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
    if (!invoke(body, "setAllowSleeping", {gmVariable(1)}) ||
        !invoke(body, "setAllowSleeping", {gmVariable(0)})) return false;
    if (!invoke(def, "addBox", {gmVariable(2), gmVariable(4)}) ||
        !invoke(body, "appendShapes", {def}) ||
        !near(fieldFloat(b, &machine, "mass", -1), 0) ||
        !invoke(body, "setShapeDensity", {gmVariable(0), gmVariable(2)}) ||
        !near(fieldFloat(b, &machine, "mass", 0), 16) ||
        !near(bodyInverseInertia(&machine, b), 3.0f / 80.0f)) return false;
    if (!invoke(def, "reset") ||
        !invoke(def, "addCircle", {gmVariable(1), gmVariable(3), gmVariable(0)}) ||
        !invoke(def, "setIsSensor", {gmVariable(1)}) ||
        !invoke(def, "setMass", {gmVariable(0.5f)}) ||
        !invoke(body, "appendShapes", {def})) return false;
    const float circleMass = 0.5f * 3.141592653589793f;
    const float total = 16 + circleMass;
    const float center = 3 * circleMass / total;
    const float inertia = 80.0f / 3.0f + circleMass * 9.5f - total * center * center;
    if (!near(fieldFloat(b, &machine, "mass", 0), total) ||
        !near(fieldFloat(b, &machine, "_hostMassCenterX", 0), center) ||
        !near(bodyInverseInertia(&machine, b), 1 / inertia)) return false;
    b->Set(&machine, "x", gmVariable(4.0f));
    b->Set(&machine, "y", gmVariable(5.0f));
    rotateBodyAboutMassCenter(&machine, b, 1.57079632679f);
    float cx = 0, cy = 0;
    bodyWorldMassCenter(&machine, b, cx, cy);
    if (!near(cx, 4 + center) || !near(cy, 5) ||
        !invoke(body, "applyForce", {makeVec(&machine, 0, 3), makeVec(&machine, cx, cy)}) ||
        !near(fieldFloat(b, &machine, "_hostTorque", 0), 0)) return false;
    PolySep contact;
    contact.nx = 0; contact.ny = 1; contact.qx = cx; contact.qy = cy - 1;
    b->Set(&machine, "vy", gmVariable(-1.0f));
    resolveBodyContact(machine, b, contact, bodyInverseInertia(&machine, b), 0, 0, nullptr);
    if (!near(fieldFloat(b, &machine, "rotateVel", 0), 0) ||
        !near(fieldFloat(b, &machine, "vy", 0), 0) ||
        !invoke(body, "setMass", {gmVariable(3)}) ||
        !near(bodyInverseInertia(&machine, b), 1 / (3 - 2 * center * center))) return false;
    b->Set(&machine, "rotateVel", gmVariable(2.0f));
    b->Set(&machine, "vx", gmVariable(0.0f));
    b->Set(&machine, "vy", gmVariable(0.0f));
    if (!invoke(body, "setShapeDensity", {gmVariable(1), gmVariable(0)}) ||
        !near(fieldFloat(b, &machine, "mass", 0), 16) ||
        !near(fieldFloat(b, &machine, "vx", 0), 2 * center) ||
        !near(fieldFloat(b, &machine, "vy", 0), 0) ||
        !invoke(body, "setMass", {gmVariable(3)}) ||
        !near(bodyInverseInertia(&machine, b), 1.0f / 3.0f) ||
        !invoke(body, "setShapeDensity", {gmVariable(99), gmVariable(12)}) ||
        !near(fieldFloat(b, &machine, "mass", 0), 3) ||
        !invoke(body, "setShapeDensity", {gmVariable(0), gmVariable(0)}) ||
        !near(fieldFloat(b, &machine, "mass", 1), 0) ||
        !near(bodyInverseInertia(&machine, b), 0)) return false;
    const gmVariable initialBody = makeBody(&machine);
    roots->Set(&machine, "initialBody", initialBody);
    auto* initial = (gmTableObject*)GM_MOBJECT(&machine, initialBody.m_value.m_ref);
    initial->Set(&machine, "vx", gmVariable(2.0f));
    if (!invoke(initialBody, "setMass", {gmVariable(0)}) ||
        !near(fieldFloat(initial, &machine, "vx", 0), 2)) return false;
    initial->Set(&machine, "vx", gmVariable(0.0f));
    if (!invoke(def, "reset") ||
        !invoke(def, "addBox", {gmVariable(2), gmVariable(4), gmVariable(2), gmVariable(0)}) ||
        !invoke(def, "setMass", {gmVariable(2)}) ||
        !invoke(initialBody, "appendShapes", {def}) ||
        !near(fieldFloat(initial, &machine, "mass", 0), 16) ||
        !near(fieldFloat(initial, &machine, "_hostMassCenterX", 0), 2) ||
        !near(bodyInverseInertia(&machine, initial), 3.0f / 80.0f) ||
        !invoke(initialBody, "setMass", {gmVariable(3)}) ||
        !near(bodyInverseInertia(&machine, initial), -0.2f) ||
        !invoke(def, "reset") || !invoke(def, "addCircle", {gmVariable(1)}) ||
        !invoke(initialBody, "appendShapes", {def}) ||
        !near(fieldFloat(initial, &machine, "mass", 0), 3)) return false;
    if (!invoke(def, "setMass", {gmVariable(1)}) ||
        !invoke(initialBody, "appendShapes", {def}) ||
        !near(fieldFloat(initial, &machine, "mass", 0), 16 + 3.141592653589793f)) return false;
    initial->Set(&machine, "vx", gmVariable(2.0f));
    if (!invoke(initialBody, "setMass", {gmVariable(-2)}) ||
        !near(fieldFloat(initial, &machine, "mass", 0), -2) ||
        !near(fieldFloat(initial, &machine, "vx", 1), 0) ||
        !near(bodyInverseInertia(&machine, initial), 0)) return false;
    return true;
}

bool sleepContract(gmMachine& machine) {
    auto* physics = machine.AllocTableObject();
    bindPhysics(&machine, physics);
    machine.GetGlobals()->Set(&machine, "sleepContract", gmVariable(physics));
    const gmVariable multi(physics);
    auto invoke = [&](gmVariable receiver, const char* method, std::initializer_list<gmVariable> args = {}) {
        return !failed(callMethod(machine, receiver, method, args.begin(), (int)args.size(), nullptr));
    };
    auto sleeping = [&](gmVariable body, float expected) {
        gmVariable result;
        return !failed(callMethod(machine, body, "isSleeping", nullptr, 0, &result)) &&
            result.m_type == GM_FLOAT && result.m_value.m_float == expected;
    };
    auto* options = machine.AllocTableObject();
    options->Set(&machine, "sleeping", gmVariable(1));
    if (!invoke(multi, "createBody", {gmVariable(options)}) ||
        !invoke(multi, "createBody")) return false;
    auto* bodies = physicsBodyList(&machine, physics);
    const gmVariable first = bodies->Get(0), second = bodies->Get(1);
    if (!sleeping(first, 1) || !sleeping(second, 0)) return false;
    auto* a = (gmTableObject*)GM_MOBJECT(&machine, first.m_value.m_ref);
    auto* b = (gmTableObject*)GM_MOBJECT(&machine, second.m_value.m_ref);
    for (auto* body : {a, b}) {
        for (const char* key : {"vx", "vy", "rotateVel", "_hostForceX", "_hostForceY", "_hostTorque"})
            body->Set(&machine, key, gmVariable(3.0f));
    }
    if (!invoke(multi, "putToSleep") || !sleeping(first, 1) || !sleeping(second, 1)) return false;
    for (auto* body : {a, b}) {
        for (const char* key : {"vx", "vy", "rotateVel", "_hostForceX", "_hostForceY", "_hostTorque"})
            if (fieldFloat(body, &machine, key, -1) != 0) return false;
    }
    if (!invoke(first, "setVel", {gmVariable(0), gmVariable(0)}) || !sleeping(first, 1) ||
        !invoke(first, "setVel", {gmVariable(1), gmVariable(0)}) || !sleeping(first, 0) ||
        !sleeping(second, 1) || !invoke(second, "setAllowSleeping", {gmVariable(0)}) ||
        !sleeping(second, 1) || !invoke(multi, "setAllowSleeping", {gmVariable(0)}) ||
        !sleeping(second, 0)) return false;
    if (!invoke(multi, "setAllowSleeping", {gmVariable(1)}) ||
        !invoke(multi, "putToSleep") || !invoke(first, "setRotateVel", {gmVariable(1)}) ||
        !sleeping(first, 0) || !sleeping(second, 1) ||
        !invoke(second, "applyForce", {makeVec(&machine, 0, 0)}) || !sleeping(second, 0)) return false;
    return true;
}

bool automaticSleepContract() {
    gmMachine machine;
    auto* all = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    auto createBody = [&](float x) {
        auto* entity = machine.AllocTableObject();
        all->Set(&machine, all->Count(), gmVariable(entity));
        entity->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("SleepContractEntity")));
        auto* physics = machine.AllocTableObject();
        bindPhysics(&machine, physics);
        entity->Set(&machine, "PhysicsData", gmVariable(physics));
        physics->Set(&machine, "_hostOwner", gmVariable(entity));
        const gmVariable value = makeBody(&machine);
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        physicsBodyList(&machine, physics)->Set(&machine, 0, value);
        physics->Set(&machine, "body", value);
        entity->Set(&machine, "mainpb", value);
        body->Set(&machine, "_hostPhysics", gmVariable(physics));
        body->Set(&machine, "_hostEntity", gmVariable(entity));
        body->Set(&machine, "mass", gmVariable(1.0f));
        body->Set(&machine, "x", gmVariable(x));
        gmVariable def;
        if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                                gmVariable(GM_NULL, 0), nullptr, 0, &def))) return (gmTableObject*)nullptr;
        const gmVariable radius(1);
        if (failed(callMethod(machine, def, "addCircle", &radius, 1, nullptr)) ||
            failed(callMethod(machine, value, "appendShapes", &def, 1, nullptr))) return (gmTableObject*)nullptr;
        return body;
    };
    auto* a = createBody(0);
    auto* b = createBody(2);
    if (!a || !b) return false;
    auto asleep = [&](gmTableObject* body) { return fieldFloat(body, &machine, "_hostSleeping", 0) != 0; };
    a->Set(&machine, "vx", gmVariable(0.00002f));
    updateSleepingIslands(machine, all, 150);
    if (asleep(a) || asleep(b)) return false;
    a->Set(&machine, "vx", gmVariable(0.0f));
    updateSleepingIslands(machine, all, 99);
    if (asleep(a) || asleep(b)) return false;
    const gmVariable force = makeVec(&machine, 0, 0);
    if (failed(callMethod(machine, gmVariable(a), "applyForce", &force, 1, nullptr)) ||
        fieldFloat(a, &machine, "_hostSleepTime", -1) != 99) return false;
    updateSleepingIslands(machine, all, 1);
    if (!asleep(a) || !asleep(b)) return false;
    if (failed(callMethod(machine, gmVariable(a), "applyForce", &force, 1, nullptr))) return false;
    updateSleepingIslands(machine, all, 0);
    if (asleep(a) || asleep(b) || fieldFloat(a, &machine, "_hostSleepTime", -1) != 0 ||
        fieldFloat(b, &machine, "_hostSleepTime", -1) != 0) return false;
    a->Set(&machine, "_hostAllowSleeping", gmVariable(0));
    updateSleepingIslands(machine, all, 200);
    if (asleep(a) || asleep(b)) return false;
    a->Set(&machine, "_hostAllowSleeping", gmVariable(1));
    const gmVariable sensor(1);
    if (failed(callMethod(machine, gmVariable(a), "setIsSensor", &sensor, 1, nullptr))) return false;
    b->Set(&machine, "vx", gmVariable(0.00002f));
    updateSleepingIslands(machine, all, 100);
    if (!asleep(a) || asleep(b)) return false;
    wakeBody(&machine, a);
    const gmVariable solid(0);
    if (failed(callMethod(machine, gmVariable(a), "setIsSensor", &solid, 1, nullptr)) ||
        failed(callMethod(machine, gmVariable(a), "setCollisionCategory", &solid, 1, nullptr))) return false;
    updateSleepingIslands(machine, all, 100);
    if (!asleep(a) || asleep(b)) return false;
    wakeBody(&machine, a);
    auto* joint = machine.AllocTableObject();
    joint->Set(&machine, "_a", gmVariable(a));
    joint->Set(&machine, "_b", gmVariable(b));
    joint->Set(&machine, "_ready", gmVariable(1));
    jointRegistry(&machine)->Set(&machine, 0, gmVariable(joint));
    b->Set(&machine, "x", gmVariable(20.0f));
    updateSleepingIslands(machine, all, 150);
    if (asleep(a) || asleep(b)) return false;
    b->Set(&machine, "vx", gmVariable(0.0f));
    b->Set(&machine, "rotateVel", gmVariable(0.00004f));
    updateSleepingIslands(machine, all, 150);
    if (asleep(a) || asleep(b)) return false;
    b->Set(&machine, "rotateVel", gmVariable(0.0f));
    updateSleepingIslands(machine, all, 100);
    if (!asleep(a) || !asleep(b)) return false;
    joint->Set(&machine, "_ready", gmVariable(0));
    wakeBody(&machine, a);
    a->Set(&machine, "vx", gmVariable(0.000005f));
    HostContactEvents events(machine);
    stepHostMotionStep(machine, 99, events);
    if (asleep(a)) return false;
    stepHostMotionStep(machine, 1, events);
    if (!asleep(a) || fieldFloat(a, &machine, "vx", -1) != 0) return false;
    const float x = fieldFloat(a, &machine, "x", -1);
    stepHostMotionStep(machine, 200, events);
    if (!asleep(a) || fieldFloat(a, &machine, "x", -2) != x) return false;
    const gmVariable thrust(0.0001f);
    if (failed(callMethod(machine, gmVariable(a), "setThrustAcc", &thrust, 1, nullptr)) ||
        failed(callMethod(machine, gmVariable(a), "thrust", nullptr, 0, nullptr))) return false;
    stepHostMotionStep(machine, 1, events);
    return !asleep(a) && fieldFloat(a, &machine, "vx", 0) > 0 &&
        fieldFloat(a, &machine, "_hostPendingThrust", -1) == 0;
}

bool restitutionContract(gmMachine& machine) {
    auto* roots = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "restitutionContract", gmVariable(roots));
    auto invoke = [&](gmVariable receiver, const char* method, std::initializer_list<gmVariable> args = {}) {
        return !failed(callMethod(machine, receiver, method, args.begin(), (int)args.size(), nullptr));
    };
    auto read = [&](gmVariable receiver, const char* method, float expected) {
        gmVariable result;
        return !failed(callMethod(machine, receiver, method, nullptr, 0, &result)) &&
            result.m_type == GM_FLOAT && std::fabs(result.m_value.m_float - expected) < 1e-6f;
    };
    gmVariable def;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &def))) return false;
    roots->Set(&machine, "definition", def);
    const gmVariable body = makeBody(&machine), surface = makeBody(&machine);
    roots->Set(&machine, "body", body);
    roots->Set(&machine, "surface", surface);
    auto* moving = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
    auto* fixed = (gmTableObject*)GM_MOBJECT(&machine, surface.m_value.m_ref);
    if (!read(body, "getRestitution", 0) || !read(def, "getRestitution", 0) ||
        !invoke(def, "addCircle", {gmVariable(0.5f)}) ||
        !invoke(def, "setRestitution", {gmVariable(0.4f)}) ||
        !invoke(body, "appendShapes", {def}) || !read(body, "getRestitution", 0.4f) ||
        !invoke(def, "reset") || !read(def, "getRestitution", 0) ||
        !invoke(def, "addCircle", {gmVariable(0.5f), gmVariable(10.0f)}) ||
        !invoke(body, "appendShapes", {def}) || !read(body, "getRestitution", 0.4f) ||
        !invoke(def, "reset") || !invoke(def, "addBox", {gmVariable(20), gmVariable(1)}) ||
        !invoke(def, "setRestitution", {gmVariable(0.8f)}) ||
        !invoke(surface, "appendShapes", {def})) return false;
    fixed->Set(&machine, "y", gmVariable(-0.5f));
    moving->Set(&machine, "y", gmVariable(0.49f));
    moving->Set(&machine, "mass", gmVariable(1.0f));
    auto* entity = machine.AllocTableObject();
    roots->Set(&machine, "ground", gmVariable(entity));
    HostGround ground;
    ground.entity = entity;
    bodyShapes(&machine, fixed, ground.shapes);
    ground.filterMasks = true;
    std::vector<HostShape> shapes;
    bodyShapes(&machine, moving, shapes);
    PolySep contact = separateBodyGround(&machine, moving, shapes, ground);
    if (!contact.hit || contact.movingFixture != shapes[0].fixture ||
        contact.surfaceFixture != ground.shapes[0].fixture) return false;
    auto bounce = [&](float speed, float expected) {
        moving->Set(&machine, "vx", gmVariable(0.0f));
        moving->Set(&machine, "vy", gmVariable(speed));
        resolveBodyContact(machine, moving, contact, 0, 0, 0, fixed);
        return std::fabs(fieldFloat(moving, &machine, "vy", 9) - expected) < 1e-6f;
    };
    if (!bounce(-0.01f, 0.008f) || !bounce(-0.0004f, 0) ||
        !invoke(body, "disableRestitutionThisFrame") || !bounce(-0.01f, 0) ||
        !bounce(-0.01f, 0.008f) ||
        !invoke(body, "setRestitution", {gmVariable(0.9f)}) ||
        !read(body, "getRestitution", 0.9f) || !bounce(-0.01f, 0.009f) ||
        fieldFloat(shapes[0].fixture, &machine, "restitution", 0) != 0.9f ||
        fieldFloat(shapes[1].fixture, &machine, "restitution", 0) != 0.9f) return false;
    // Box2D mixes fixture frictions as sqrt(a*b); unset fixtures default to 0.2.
    auto slide = [&](float expected) {
        moving->Set(&machine, "vx", gmVariable(0.001f));
        moving->Set(&machine, "vy", gmVariable(-0.0004f));
        resolveBodyContact(machine, moving, contact, 0, 0, 0, fixed);
        return std::fabs(fieldFloat(moving, &machine, "vx", 9) - expected) < 1e-7f;
    };
    if (!slide(0.00092f) ||
        !invoke(body, "setFriction", {gmVariable(2.0f)}) ||
        !slide(0.001f - 0.0004f * std::sqrt(0.4f)) ||
        !invoke(surface, "setFriction", {gmVariable(2.0f)}) ||
        !slide(0.0002f) ||
        !invoke(def, "reset") ||
        !invoke(def, "addCircle", {gmVariable(0.5f), gmVariable(20.0f)}) ||
        !invoke(body, "appendShapes", {def})) return false;
    std::vector<HostShape> extendedShapes;
    bodyShapes(&machine, moving, extendedShapes);
    if (extendedShapes.size() != 3 ||
        fieldFloat(extendedShapes[0].fixture, &machine, "friction", 0) != 2.0f ||
        fieldFloat(extendedShapes[1].fixture, &machine, "friction", 0) != 2.0f ||
        fieldFloat(extendedShapes[2].fixture, &machine, "friction", 0) != 0.2f ||
        !slide(0.0002f)) return false;
    contact.movingFixture = extendedShapes[2].fixture;
    if (!slide(0.001f - 0.0004f * std::sqrt(0.4f)) ||
        !invoke(body, "setFriction", {gmVariable(0.0f)}) ||
        !slide(0.001f) ||
        fieldFloat(extendedShapes[0].fixture, &machine, "friction", -1) != 0 ||
        fieldFloat(extendedShapes[1].fixture, &machine, "friction", -1) != 0 ||
        fieldFloat(extendedShapes[2].fixture, &machine, "friction", -1) != 0) return false;
    contact.movingFixture = shapes[0].fixture;
    auto* player = machine.AllocTableObject();
    roots->Set(&machine, "player", gmVariable(player));
    player->Set(&machine, "radius", gmVariable(0.5f));
    player->Set(&machine, "stickyOn", gmVariable(0));
    entity->Set(&machine, "mainpb", surface);
    if (!invoke(body, "setFriction", {gmVariable(2.0f)}) ||
        !invoke(def, "reset") ||
        !invoke(def, "addBox", {gmVariable(2), gmVariable(1), gmVariable(20), gmVariable(0)}) ||
        !invoke(surface, "appendShapes", {def})) return false;
    ground.shapes.clear();
    bodyShapes(&machine, fixed, ground.shapes);
    moving->Set(&machine, "rotationResponse", gmVariable(0));
    auto playerSlide = [&](float x, float expected) {
        moving->Set(&machine, "x", gmVariable(x));
        moving->Set(&machine, "y", gmVariable(0.49f));
        moving->Set(&machine, "vx", gmVariable(0.001f));
        moving->Set(&machine, "vy", gmVariable(-0.0004f));
        applyPlayerContactFriction(machine, {ground}, player, moving, 0, 0);
        return std::fabs(fieldFloat(moving, &machine, "vx", 9) - expected) < 1e-7f;
    };
    if (!playerSlide(0, 0.0002f) ||
        !playerSlide(20, 0.001f - 0.0004f * std::sqrt(0.4f))) return false;
    moving->Set(&machine, "rotationResponse", gmVariable(1));
    HostContactEvents events(machine);
    auto playerBounce = [&](float speed, float expected) {
        moving->Set(&machine, "x", gmVariable(0.0f));
        moving->Set(&machine, "y", gmVariable(0.49f));
        moving->Set(&machine, "vx", gmVariable(0.0f));
        moving->Set(&machine, "vy", gmVariable(speed));
        keepPlayerOnGroundStep(machine, {ground}, player, moving, 1, 0, events);
        return std::fabs(fieldFloat(moving, &machine, "vy", 9) - expected) < 1e-6f;
    };
    if (!playerBounce(-0.01f, 0.009f) ||
        !invoke(surface, "disableRestitutionThisFrame") || !playerBounce(-0.01f, 0) ||
        !playerBounce(-0.0004f, 0)) return false;
    if (!invoke(body, "disableRestitutionThisFrame")) return false;
    moving->Set(&machine, "y", gmVariable(0.51f));
    moving->Set(&machine, "vy", gmVariable(0.0f));
    keepPlayerOnGroundStep(machine, {ground}, player, moving, 1, 0, events);
    if (fieldFloat(shapes[0].fixture, &machine, "_hostDisableRestitution", 0) != 1 ||
        !playerBounce(-0.01f, 0) || !playerBounce(-0.01f, 0.009f)) return false;
    moving->Set(&machine, "x", gmVariable(0.0f));
    moving->Set(&machine, "y", gmVariable(0.49f));
    moving->Set(&machine, "vy", gmVariable(-0.01f));
    fixed->Set(&machine, "vy", gmVariable(0.002f));
    settleMover(machine, {ground}, moving);
    if (std::fabs(fieldFloat(moving, &machine, "vy", 9) - 0.0128f) > 1e-6f) return false;
    fixed->Set(&machine, "vy", gmVariable(0.0f));
    ground.shapes[0].sensor = true;
    moving->Set(&machine, "y", gmVariable(0.49f));
    moving->Set(&machine, "vy", gmVariable(-0.01f));
    keepPlayerOnGroundStep(machine, {ground}, player, moving, 1, 0, events);
    if (std::fabs(fieldFloat(moving, &machine, "vy", 0) + 0.01f) > 1e-6f) return false;
    ground.shapes[0].sensor = false;
    ground.shapes[0].fixture->Set(&machine, "collideWith", gmVariable(0));
    moving->Set(&machine, "vy", gmVariable(-0.01f));
    keepPlayerOnGroundStep(machine, {ground}, player, moving, 1, 0, events);
    return std::fabs(fieldFloat(moving, &machine, "vy", 0) + 0.01f) < 1e-6f;
}

bool telescopeContract(gmMachine& machine) {
    auto* shell = machine.AllocTableObject();
    auto* owner = machine.AllocTableObject();
    shell->Set(&machine, "_hostBehavior", gmVariable(owner));
    owner->Set(&machine, "Entity", gmVariable(shell));
    machine.GetGlobals()->Set(&machine, "telescopeOwner", gmVariable(shell));
    bindEntityShell(&machine, shell, "TelescopeFixture");
    installEntityBehaviorMethods(&machine, owner);
    auto invoke = [&](gmVariable self, const char* method, std::initializer_list<gmVariable> args = {}, gmVariable* result = nullptr) {
        return !failed(callMethod(machine, self, method, args.begin(), (int)args.size(), result));
    };
    gmVariable telescope, value;
    if (!invoke(gmVariable(shell), "addTelescope", {}, &telescope) ||
        telescope.m_type != GM_TABLE || !invoke(telescope, "getBody", {}, &value) || value.m_type != GM_NULL ||
        !invoke(telescope, "getNumSegments", {}, &value) || value.m_type != GM_INT || value.m_value.m_int != 32 ||
        !invoke(telescope, "setSegmentWidth", {gmVariable(2.0f)}) ||
        !invoke(telescope, "setSegmentHeight", {gmVariable(1.0f)}) ||
        !invoke(telescope, "setNumSegments", {gmVariable(3)}) ||
        !invoke(telescope, "setCollisionCategory", {gmVariable(4)}) ||
        !invoke(telescope, "setCategoriesToCollideWith", {gmVariable(8)}) ||
        !invoke(telescope, "setupPhysics", {makeVec(&machine, 10, 20), makeVec(&machine, 0, 1)}) ||
        !invoke(telescope, "getBody", {}, &value) || value.m_type != GM_TABLE) return false;
    const gmVariable bodyValue = value;
    auto* body = (gmTableObject*)GM_MOBJECT(&machine, bodyValue.m_value.m_ref);
    const gmVariable physicsValue = owner->Get(&machine, "PhysicsData");
    if (physicsValue.m_type != GM_TABLE) return false;
    auto* physics = (gmTableObject*)GM_MOBJECT(&machine, physicsValue.m_value.m_ref);
    if (physicsBodyList(&machine, physics)->Get(0).m_value.m_ref != bodyValue.m_value.m_ref ||
        !invoke(telescope, "getNumberOfSolidSegments", {}, &value) || value.m_value.m_int != 0 ||
        !invoke(bodyValue, "isCollidable", {}, &value) || value.m_value.m_int != 0) return false;
    const gmVariable shapesValue = body->Get(&machine, "_hostShapes");
    if (shapesValue.m_type != GM_TABLE) return false;
    auto* shapes = (gmTableObject*)GM_MOBJECT(&machine, shapesValue.m_value.m_ref);
    if (shapes->Count() != 3) return false;
    for (int i = 0; i < 3; ++i) {
        auto* shape = (gmTableObject*)GM_MOBJECT(&machine, shapes->Get(i).m_value.m_ref);
        if (fieldFloat(shape, &machine, "x", -1) != 2 * i + 1 ||
            fieldFloat(shape, &machine, "w", 0) != 2 ||
            fieldFloat(shape, &machine, "h", 0) != 1 ||
            fieldFloat(shape, &machine, "sensor", 1) != 0 ||
            fieldFloat(shape, &machine, "category", -1) != 0 ||
            fieldFloat(shape, &machine, "collideWith", -1) != 0) return false;
    }
    if (!invoke(telescope, "setExtensionPerc", {gmVariable(0.66f)}) ||
        !invoke(telescope, "getNumberOfSolidSegments", {}, &value) || value.m_value.m_int != 1 ||
        !invoke(bodyValue, "isCollidable", {}, &value) || value.m_value.m_int != 1) return false;
    machine.CollectGarbage(true);
    std::vector<HostShape> world;
    bodyShapes(&machine, body, world);
    if (world.size() != 3 || std::fabs(world[0].x - 10) > 0.0001f ||
        std::fabs(world[0].y - 21) > 0.0001f) return false;
    HostShape probe;
    probe.fixture = machine.AllocTableObject();
    probe.fixture->Set(&machine, "category", gmVariable(8));
    probe.fixture->Set(&machine, "collideWith", gmVariable(4));
    if (!shapeFiltersAllow(&machine, world[0], probe) ||
        shapeFiltersAllow(&machine, world[1], probe)) return false;
    auto* other = machine.AllocTableObject();
    auto* otherPhysics = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "telescopeOther", gmVariable(other));
    other->Set(&machine, "PhysicsData", gmVariable(otherPhysics));
    otherPhysics->Set(&machine, "_hostOwner", gmVariable(other));
    const gmVariable otherBodyValue = makeBody(&machine);
    auto* otherBody = (gmTableObject*)GM_MOBJECT(&machine, otherBodyValue.m_value.m_ref);
    otherBody->Set(&machine, "_hostPhysics", gmVariable(otherPhysics));
    otherBody->Set(&machine, "x", gmVariable(10.0f));
    otherBody->Set(&machine, "y", gmVariable(21.0f));
    physicsBodyList(&machine, otherPhysics)->Set(&machine, 0, otherBodyValue);
    auto* definition = machine.AllocTableObject();
    auto* definitions = machine.AllocTableObject();
    auto* circle = machine.AllocTableObject();
    definition->Set(&machine, "items", gmVariable(definitions));
    definition->Set(&machine, "category", gmVariable(8));
    definition->Set(&machine, "collideWith", gmVariable(4));
    definitions->Set(&machine, 0, gmVariable(circle));
    circle->Set(&machine, "r", gmVariable(0.25f));
    appendBodyShapes(&machine, otherBody, definition, 0);
    if (fillShapeContacts(&machine, physics, other, nullptr) != 1) return false;
    otherBody->Set(&machine, "y", gmVariable(23.0f));
    if (fillShapeContacts(&machine, physics, other, nullptr) != 0 ||
        !invoke(telescope, "setNumberOfSolidSegments", {gmVariable(2)}) ||
        fillShapeContacts(&machine, physics, other, nullptr) != 1) return false;
    if (!invoke(telescope, "setNumberOfSolidSegments", {gmVariable(99)}) ||
        !invoke(telescope, "getNumberOfSolidSegments", {}, &value) || value.m_value.m_int != 3 ||
        !invoke(bodyValue, "setIsCollidable", {gmVariable(0)}) ||
        !invoke(telescope, "getNumberOfSolidSegments", {}, &value) || value.m_value.m_int != 0 ||
        !invoke(telescope, "setExtensionPerc", {gmVariable(0.67f)}) ||
        !invoke(telescope, "getNumberOfSolidSegments", {}, &value) || value.m_value.m_int != 2 ||
        !invoke(telescope, "setExtensionPerc", {gmVariable(-1.0f)}) ||
        !invoke(telescope, "getNumberOfSolidSegments", {}, &value) || value.m_value.m_int != 0 ||
        !invoke(telescope, "setPosition", {makeVec(&machine, 4, 5)}) ||
        fieldFloat(body, &machine, "x", 0) != 4 || fieldFloat(body, &machine, "y", 0) != 5)
        return false;
    if (!invoke(bodyValue, "setCollisionCategory", {gmVariable(16)}) ||
        !invoke(bodyValue, "setCategoriesToCollideWith", {gmVariable(32)}) ||
        !invoke(telescope, "getNumberOfSolidSegments", {}, &value) || value.m_value.m_int != 3 ||
        !invoke(telescope, "setNumberOfSolidSegments", {gmVariable(0)}) ||
        !invoke(telescope, "setNumberOfSolidSegments", {gmVariable(1)})) return false;
    auto* firstFixture = (gmTableObject*)GM_MOBJECT(&machine, shapes->Get(0).m_value.m_ref);
    if (fieldFloat(firstFixture, &machine, "category", 0) != 16 ||
        fieldFloat(firstFixture, &machine, "collideWith", 0) != 32) return false;
    if (!invoke(gmVariable(owner), "clearTelescopes") ||
        physicsBodyList(&machine, physics)->Count() != 1 ||
        !invoke(physicsValue, "removeBody", {gmVariable(0)}) ||
        fieldFloat(body, &machine, "_hostRetired", 0) != 1) return false;
    gmVariable polygonTelescope;
    auto* vertices = machine.AllocTableObject();
    vertices->Set(&machine, 0, makeVec(&machine, 0, 0));
    vertices->Set(&machine, 1, makeVec(&machine, 1, 0));
    vertices->Set(&machine, 2, makeVec(&machine, 0, 1));
    machine.GetGlobals()->Set(&machine, "telescopeVertices", gmVariable(vertices));
    if (!invoke(gmVariable(owner), "addTelescope", {}, &polygonTelescope) ||
        !invoke(polygonTelescope, "setSegmentWidth", {gmVariable(2)}) ||
        !invoke(polygonTelescope, "setNumSegments", {gmVariable(2)}) ||
        !invoke(polygonTelescope, "setupPhysics", {makeVec(&machine, 0, 0), makeVec(&machine, 1, 0), gmVariable(vertices), gmVariable(3)}) ||
        !invoke(polygonTelescope, "getBody", {}, &value) || value.m_type != GM_TABLE) return false;
    body = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
    world.clear();
    bodyShapes(&machine, body, world);
    float originalX, originalY;
    return world.size() == 2 && world[0].polygon.size() == 3 && world[1].polygon.size() == 3 &&
        world[0].polygon[0].first == 2 && world[1].polygon[0].first == 4 &&
        vecXY(&machine, vertices->Get(0), originalX, originalY) && originalX == 0 && originalY == 0;
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "friction") {
        gmMachine machine;
        if (!restitutionContract(machine)) {
            std::fputs("fixture friction contract failed\n", stderr);
            return 1;
        }
        return 0;
    }
    if (!finiteContactMassContract()) {
        std::fprintf(stderr, "finite contact mass contract failed\n");
        return 1;
    }
    if (!shapeDefinitionMaskContract()) {
        std::fprintf(stderr, "shape-definition mask contract failed\n");
        return 1;
    }
    if (!bodyOwnerContract()) {
        std::fputs("direct body owner contract failed\n", stderr);
        return 1;
    }
    if (!bulkJointDeletionContract()) {
        std::fputs("bulk joint deletion contract failed\n", stderr);
        return 1;
    }
    if (!physicsFlushContract()) {
        std::fputs("physics flush and collision-ignore contract failed\n", stderr);
        return 1;
    }
    if (!contactDisablingContract()) {
        std::fputs("pre-solve contact disabling contract failed\n", stderr);
        return 1;
    }
    if (!automaticSleepContract()) {
        std::fputs("automatic island sleep contract failed\n", stderr);
        return 1;
    }
    if (!shapesWithinContract()) {
        std::fprintf(stderr, "shape area query contract failed\n");
        return 1;
    }
    if (!largeFixtureIDContract()) {
        std::fputs("large fixture ID contract failed\n", stderr);
        return 1;
    }
    if (!aiFacingContract()) {
        std::fputs("AI facing contract failed\n", stderr);
        return 1;
    }
    if (!aiQueriesContract()) {
        std::fprintf(stderr, "AI query contract failed\n");
        return 1;
    }
    if (!entityFlushContract()) {
        std::fputs("entity flush fixture lifetime contract failed\n", stderr);
        return 1;
    }
    {
        gmMachine collisionMachine;
        if (!collisionSensorContract(collisionMachine)) {
            std::fputs("collision sensor contract failed\n", stderr);
            return 1;
        }
        if (!collisionQueryContract(collisionMachine)) {
            std::fputs("collision query contract failed\n", stderr);
            return 1;
        }
    }
    gmMachine machine;
    if (!telescopeContract(machine)) {
        std::fputs("telescope contract failed\n", stderr);
        return 1;
    }
    if (!densityContract(machine)) {
        std::fputs("fixture density contract failed\n", stderr);
        return 1;
    }
    if (!sleepContract(machine)) {
        std::fputs("sleep controls contract failed\n", stderr);
        return 1;
    }
    if (!restitutionContract(machine)) {
        std::fputs("fixture restitution contract failed\n", stderr);
        return 1;
    }
    if (!editSensorContract(machine)) {
        std::fputs("edit sensor contract failed\n", stderr);
        return 1;
    }
    if (!bodyControlsContract(machine)) {
        std::fputs("body controls contract failed\n", stderr);
        return 1;
    }
    if (!shapeRadiusContract(machine)) {
        std::fputs("shape radius contract failed\n", stderr);
        return 1;
    }
    if (!multibodyMassAndRotationContract(machine)) {
        std::fputs("multibody mass and rotation contract failed\n", stderr);
        return 1;
    }
    if (!multibodyDirectionContract(machine)) {
        std::fputs("multibody direction contract failed\n", stderr);
        return 1;
    }
    if (!multibodyRadiusContract(machine)) {
        std::fputs("multibody radius contract failed\n", stderr);
        return 1;
    }
    if (!fixtureFilterContract(machine)) {
        std::fputs("fixture collision-filter contract failed\n", stderr);
        return 1;
    }
    if (!collisionGroupAndAppendContract(machine)) {
        std::fputs("collision-group and shape-append contract failed\n", stderr);
        return 1;
    }
    auto makeEntity = [&](const char* name) {
        auto* shell = machine.AllocTableObject();
        auto* behavior = machine.AllocTableObject();
        shell->Set(&machine, "_hostBehavior", gmVariable(behavior));
        behavior->Set(&machine, "Entity", gmVariable(shell));
        behavior->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject(name)));
        bindEntityShell(&machine, shell, name);
        installEntityBehaviorMethods(&machine, behavior);
        return std::pair{gmVariable(shell), gmVariable(behavior)};
    };
    const auto first = makeEntity("ContractType");
    const auto second = makeEntity("ContractType");
    const auto different = makeEntity("OtherType");
    auto* roots = machine.AllocTableObject();
    roots->Set(&machine, 0, first.first);
    roots->Set(&machine, 1, second.first);
    roots->Set(&machine, 2, different.first);
    machine.GetGlobals()->Set(&machine, "contractEntities", gmVariable(roots));
    auto checkEntity = [&](gmVariable receiver, const char* method, const gmVariable* arg, int count, int expected) {
        gmVariable result;
        return !failed(callMethod(machine, receiver, method, arg, count, &result)) &&
            result.m_type == GM_INT && result.m_value.m_int == expected;
    };
    const gmVariable typeName(machine.AllocStringObject("ContractType"));
    const gmVariable wrongName(machine.AllocStringObject("OtherType"));
    gmVariable typeID;
    if (failed(callMethod(machine, first.first, "getType", nullptr, 0, &typeID)) ||
        !checkEntity(first.first, "isType", &typeName, 1, 1) ||
        !checkEntity(first.second, "isType", &wrongName, 1, 0) ||
        !checkEntity(first.second, "isType", &typeID, 1, 1) ||
        !checkEntity(first.first, "isSameType", &second.first, 1, 1) ||
        !checkEntity(first.second, "isSameType", &different.second, 1, 0) ||
        !checkEntity(first.first, "isTaggedForDeletion", nullptr, 0, 0) ||
        failed(callMethod(machine, first.second, "tagForDeletion", nullptr, 0, nullptr)) ||
        !checkEntity(first.first, "isTaggedForDeletion", nullptr, 0, 1) ||
        !checkEntity(first.second, "isTaggedForDeletion", nullptr, 0, 1) ||
        !checkEntity(second.first, "isTaggedForDeletion", nullptr, 0, 0)) {
        std::fputs("entity identity and deletion contract failed\n", stderr);
        return 1;
    }
    auto* earlyShell = machine.AllocTableObject();
    bindEntityShell(&machine, earlyShell, "EarlyType");
    const gmVariable early(earlyShell);
    machine.GetGlobals()->Set(&machine, "earlyEntity", early);
    gmVariable earlyTable;
    if (failed(callMethod(machine, early, "getTable", nullptr, 0, &earlyTable)) ||
        earlyTable.m_type != GM_NULL) return 1;
    if (failed(callMethod(machine, early, "constructorSetNoUpdate", nullptr, 0, nullptr))) return 1;
    auto* earlyBehavior = machine.AllocTableObject();
    earlyShell->Set(&machine, "_hostBehavior", gmVariable(earlyBehavior));
    earlyBehavior->Set(&machine, "Entity", early);
    earlyBehavior->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("EarlyType")));
    installEntityBehaviorMethods(&machine, earlyBehavior);
    auto* normalBehavior = (gmTableObject*)GM_MOBJECT(&machine, second.second.m_value.m_ref);
    for (auto* behavior : {earlyBehavior, normalBehavior}) {
        bindMethod(&machine, behavior, "update", countEntityCallback);
        bindMethod(&machine, behavior, "postUpdate", countEntityCallback);
        bindMethod(&machine, behavior, "draw", countEntityCallback);
    }
    auto* active = machine.AllocTableObject();
    active->Set(&machine, "startLevel", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "contractLevel", gmVariable(active));
    auto* updateEntities = machine.AllocTableObject();
    updateEntities->Set(&machine, 0, gmVariable(earlyBehavior));
    updateEntities->Set(&machine, 1, second.second);
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(updateEntities));
    stepGameplayBehaviors(machine, gmVariable(active), "update", nullptr, 0);
    stepGameplayBehaviors(machine, gmVariable(active), "postUpdate", nullptr, 0);
    if (fieldFloat(earlyBehavior, &machine, "callbackCount", 0) != 0 ||
        fieldFloat(normalBehavior, &machine, "callbackCount", 0) != 2 ||
        !procShouldStep(machine, earlyBehavior) ||
        failed(callMethod(machine, gmVariable(earlyBehavior), "draw", nullptr, 0, nullptr)) ||
        fieldFloat(earlyBehavior, &machine, "callbackCount", 0) != 1) {
        std::fputs("entity no-update contract failed\n", stderr);
        return 1;
    }
    g_shouldUpdateEntities = false;
    stepGameplayBehaviors(machine, gmVariable(active), "update", nullptr, 0);
    if (fieldFloat(normalBehavior, &machine, "callbackCount", 0) != 2) {
        std::fputs("global entity-update flag did not stop updates\n", stderr);
        return 1;
    }
    g_shouldUpdateEntities = true;
    stepGameplayBehaviors(machine, gmVariable(active), "update", nullptr, 0);
    if (fieldFloat(normalBehavior, &machine, "callbackCount", 0) != 3) {
        std::fputs("global entity-update flag did not resume updates\n", stderr);
        return 1;
    }
    auto* laterBehavior = (gmTableObject*)GM_MOBJECT(&machine, different.second.m_value.m_ref);
    bindMethod(&machine, normalBehavior, "update", stopEntityUpdates);
    bindMethod(&machine, laterBehavior, "update", countEntityCallback);
    updateEntities->Set(&machine, 2, different.second);
    stepGameplayBehaviors(machine, gmVariable(active), "update", nullptr, 0);
    if (g_shouldUpdateEntities || fieldFloat(normalBehavior, &machine, "callbackCount", 0) != 4 ||
        fieldFloat(laterBehavior, &machine, "callbackCount", 0) != 0) {
        std::fputs("entity-update flag did not take effect during iteration\n", stderr);
        return 1;
    }
    g_shouldUpdateEntities = true;
    bindMethod(&machine, normalBehavior, "update", countEntityCallback);
    updateEntities->Set(&machine, 2, gmVariable(GM_NULL, 0));
    const gmVariable body = makeBody(&machine);
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
    machine.GetGlobals()->Set(&machine, "testBody", body);
    gmVariable maxSpeed;
    if (failed(callMethod(machine, body, "getMaxSpeed", nullptr, 0, &maxSpeed)) ||
        maxSpeed.m_type != GM_FLOAT || maxSpeed.m_value.m_float != 9999999.0f ||
        !checkEntity(early, "isTaggedForDeletion", nullptr, 0, 0) ||
        failed(callMethod(machine, early, "constructorSetNoPhysicsUpdate", nullptr, 0, nullptr))) return 1;
    auto* testPhysics = machine.AllocTableObject();
    bindPhysics(&machine, testPhysics);
    physicsBodyList(&machine, testPhysics)->Set(&machine, 0, body);
    earlyBehavior->Set(&machine, "PhysicsData", gmVariable(testPhysics));
    const gmVariable rate(0.06f);
    const gmVariable max(2.0f);
    if (failed(callMethod(machine, body, "setMaxSpeed", &max, 1, nullptr)) ||
        failed(callMethod(machine, body, "setVelocityDecayRate", &rate, 1, nullptr)) ||
        failed(callMethod(machine, body, "setRotationDecayRate", &rate, 1, nullptr))) return 1;
    table->Set(&machine, "vx", gmVariable(9.0f));
    table->Set(&machine, "vy", gmVariable(12.0f));
    table->Set(&machine, "rotateVel", gmVariable(1.0f));
    stepEntityPrePhysics(machine, earlyBehavior, 16.666666f);
    if (fieldFloat(table, &machine, "vx", 0) != 9 || fieldFloat(table, &machine, "vy", 0) != 12 ||
        fieldFloat(table, &machine, "rotateVel", 0) != 1) return 1;
    normalBehavior->Set(&machine, "PhysicsData", gmVariable(testPhysics));
    stepEntityPrePhysics(machine, normalBehavior, 16.666666f);
    if (std::fabs(fieldFloat(table, &machine, "vx", 0) - 1.2f) > 0.0001f ||
        std::fabs(fieldFloat(table, &machine, "vy", 0) - 1.6f) > 0.0001f ||
        std::fabs(fieldFloat(table, &machine, "rotateVel", 0) - std::exp(-1.0f)) > 0.0001f) {
        std::fputs("body decay and speed limit contract failed\n", stderr);
        return 1;
    }
    const gmVariable noDecay(0.0f);
    const gmVariable angularLimit(0.25f);
    if (failed(callMethod(machine, body, "setRotationDecayRate", &noDecay, 1, nullptr)) ||
        failed(callMethod(machine, body, "setMaxRotateSpeed", &angularLimit, 1, nullptr))) return 1;
    table->Set(&machine, "rotateVel", gmVariable(-1.0f));
    stepBodyPrePhysics(machine, table, 16.666666f);
    if (fieldFloat(table, &machine, "rotateVel", 0) != -0.25f) return 1;
    const gmVariable negativeAngularLimit(-0.25f);
    if (failed(callMethod(machine, body, "setMaxRotateSpeed", &negativeAngularLimit, 1, nullptr))) return 1;
    table->Set(&machine, "rotateVel", gmVariable(1.0f));
    stepBodyPrePhysics(machine, table, 16.666666f);
    if (fieldFloat(table, &machine, "rotateVel", 0) != 0.25f) return 1;
    const gmVariable negativeRate(-1.0f);
    const gmVariable negativeMax(-2.0f);
    if (failed(callMethod(machine, body, "setVelocityDecayRate", &negativeRate, 1, nullptr)) ||
        failed(callMethod(machine, body, "setMaxSpeed", &negativeMax, 1, nullptr))) return 1;
    table->Set(&machine, "vx", gmVariable(3.0f));
    table->Set(&machine, "vy", gmVariable(4.0f));
    stepBodyPrePhysics(machine, table, 16.666666f);
    if (std::fabs(fieldFloat(table, &machine, "vx", 0) + 1.2f) > 0.0001f ||
        std::fabs(fieldFloat(table, &machine, "vy", 0) + 1.6f) > 0.0001f) return 1;
    const gmVariable strongDecay(100.0f);
    if (failed(callMethod(machine, body, "setVelocityDecayRate", &strongDecay, 1, nullptr))) return 1;
    stepBodyPrePhysics(machine, table, 16.666666f);
    if (fieldFloat(table, &machine, "vx", 1) != 0 || fieldFloat(table, &machine, "vy", 1) != 0) return 1;
    table->Set(&machine, "vx", gmVariable(0.0f));
    table->Set(&machine, "vy", gmVariable(0.0f));
    table->Set(&machine, "rotateVel", gmVariable(0.0f));
    const gmVariable zero(0.0f);
    if (failed(callMethod(machine, body, "setMaxSpeed", &zero, 1, nullptr))) return 1;
    earlyBehavior->Set(&machine, "mainpb", body);
    updateEntities->Set(&machine, 1, gmVariable(GM_NULL, 0));
    table->Set(&machine, "vx", gmVariable(0.1f));
    table->Set(&machine, "rotateVel", gmVariable(0.1f));
    HostContactEvents noUpdateEvents(machine);
    stepHostMotionStep(machine, 1.0f, noUpdateEvents);
    if (std::fabs(fieldFloat(table, &machine, "x", 0) - 0.1f) > 0.0001f ||
        std::fabs(fieldFloat(table, &machine, "ang", 0) - 0.1f) > 0.0001f) {
        std::fputs("no-physics-update must retain body integration\n", stderr);
        return 1;
    }
    g_isLoading = true;
    stepHostMotion(machine, 1.0f);
    if (std::fabs(fieldFloat(table, &machine, "x", 0) - 0.1f) > 0.0001f) {
        std::fputs("loading must suspend physics integration\n", stderr);
        return 1;
    }
    g_isLoading = false;
    stepHostMotion(machine, 1.0f);
    if (std::fabs(fieldFloat(table, &machine, "x", 0) - 0.2f) > 0.0001f) {
        std::fputs("physics must resume after loading\n", stderr);
        return 1;
    }
    table->Set(&machine, "vx", gmVariable(0.0f));
    table->Set(&machine, "rotateVel", gmVariable(0.0f));
    table->Set(&machine, "x", gmVariable(3.0f));
    table->Set(&machine, "y", gmVariable(-2.0f));
    table->Set(&machine, "ang", gmVariable(1.57079632679f));
    const gmVariable vector = makeVec(&machine, 2, 1);
    const gmVariable scalars[] = {gmVariable(2), gmVariable(1.0f)};
    auto checkVector = [&](const char* method, const gmVariable* args, int count, float ex, float ey) {
        gmVariable result;
        if (failed(callMethod(machine, body, method, args, count, &result))) return false;
        float x, y;
        return vecXY(&machine, result, x, y) && std::fabs(x - ex) < 0.0001f &&
            std::fabs(y - ey) < 0.0001f;
    };
    if (!checkVector("getWorldPos", &vector, 1, 2, 0) ||
        !checkVector("getWorldPos", scalars, 2, 2, 0) ||
        !checkVector("getWorldDir", &vector, 1, -1, 2) ||
        !checkVector("getWorldDir", scalars, 2, -1, 2)) {
        std::fputs("body world-vector contract failed\n", stderr);
        return 1;
    }

    auto* shapes = machine.AllocTableObject();
    auto* solid = machine.AllocTableObject();
    auto* sensor = machine.AllocTableObject();
    solid->Set(&machine, "sensor", gmVariable(0));
    solid->Set(&machine, "box", gmVariable(1));
    solid->Set(&machine, "w", gmVariable(4.0f));
    solid->Set(&machine, "h", gmVariable(2.0f));
    solid->Set(&machine, "x", gmVariable(1.0f));
    solid->Set(&machine, "rot", gmVariable(1.57079632679f));
    sensor->Set(&machine, "sensor", gmVariable(1));
    sensor->Set(&machine, "box", gmVariable(0));
    auto* edge = machine.AllocTableObject();
    auto* points = machine.AllocTableObject();
    points->Set(&machine, 0, makeVec(&machine, 0, 0));
    points->Set(&machine, 1, makeVec(&machine, 2, 0));
    edge->Set(&machine, "poly", gmVariable(points));
    shapes->Set(&machine, 0, gmVariable(solid));
    shapes->Set(&machine, 1, gmVariable(sensor));
    shapes->Set(&machine, 2, gmVariable(edge));
    table->Set(&machine, "_hostShapes", gmVariable(shapes));
    auto checkSensor = [&](int index, int expected) {
        const gmVariable arg(index);
        gmVariable result;
        return !failed(callMethod(machine, body, "isShapeSensor", &arg, 1, &result)) &&
            result.m_type == GM_INT && result.m_value.m_int == expected;
    };
    if (!checkSensor(0, 0) || !checkSensor(1, 1)) {
        std::fputs("body fixture-sensor contract failed\n", stderr);
        return 1;
    }
    auto checkInt = [&](const char* method, int index, int expected) {
        const gmVariable arg(index);
        gmVariable result;
        return !failed(callMethod(machine, body, method, &arg, 1, &result)) &&
            result.m_type == GM_INT && result.m_value.m_int == expected;
    };
    const gmVariable vertex[] = {gmVariable(0), gmVariable(1)};
    const gmVariable edgeVertex[] = {gmVariable(2), gmVariable(1)};
    if (!checkInt("getShapeType", 0, 1) || !checkInt("getShapeType", 1, 0) ||
        !checkInt("getNumShapeVerts", 0, 4) || !checkInt("getNumShapeVerts", 1, 0) ||
        !checkInt("getShapeType", 2, 1) || !checkInt("getNumShapeVerts", 2, 2) ||
        !checkVector("getShapeWorldVert", vertex, 2, 1, 0) ||
        !checkVector("getShapeWorldVert", edgeVertex, 2, 3, 0)) {
        std::fputs("body fixture-geometry contract failed\n", stderr);
        return 1;
    }
    solid->Set(&machine, "_hostShapeID", gmVariable(1));
    sensor->Set(&machine, "_hostShapeID", gmVariable(2));
    sensor->Set(&machine, "x", gmVariable(2.0f));
    edge->Set(&machine, "_hostShapeID", gmVariable(3));
    auto* shapePhysics = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "testShapePhysics", gmVariable(shapePhysics));
    bindPhysics(&machine, shapePhysics);
    physicsBodyList(&machine, shapePhysics)->Set(&machine, 0, body);
    for (const auto& test : {std::tuple{1, 4, 1, 1.0f, 0.0f},
                             {2, 1, 0, 3.0f, 0.0f},
                             {3, 2, 1, 3.0f, 0.0f}}) {
        const gmVariable id(std::get<0>(test)), index(std::get<2>(test));
        gmVariable fixture, count, position;
        if (failed(callMethod(machine, gmVariable(shapePhysics), "getShapeByID", &id, 1, &fixture)) ||
            fixture.m_type != GM_TABLE ||
            failed(callMethod(machine, fixture, "getVertexCount", nullptr, 0, &count)) ||
            count.m_type != GM_INT || count.m_value.m_int != std::get<1>(test) ||
            failed(callMethod(machine, fixture, "getVertexWorldPos", &index, 1, &position))) return 1;
        float x, y;
        if (!vecXY(&machine, position, x, y) || std::fabs(x - std::get<3>(test)) > 0.0001f ||
            std::fabs(y - std::get<4>(test)) > 0.0001f) return 1;
        const gmVariable invalid(std::get<1>(test));
        if (!failed(callMethod(machine, fixture, "getVertexWorldPos", &invalid, 1, nullptr))) return 1;
        if (std::get<0>(test) == 2) {
            table->Set(&machine, "x", gmVariable(4.0f));
            if (failed(callMethod(machine, fixture, "getVertexWorldPos", &index, 1, &position)) ||
                !vecXY(&machine, position, x, y) || std::fabs(x - 4.0f) > 0.0001f ||
                std::fabs(y) > 0.0001f) return 1;
            table->Set(&machine, "x", gmVariable(3.0f));
            table->Set(&machine, "_hostRetired", gmVariable(1));
            if (!failed(callMethod(machine, fixture, "getVertexWorldPos", &index, 1, nullptr))) return 1;
            table->Set(&machine, "_hostRetired", gmVariable(0));
        }
    }
    auto* limits = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "testLimits", gmVariable(limits));
    bindPhysics(&machine, limits);
    auto checkLimit = [&](gmVariable receiver, float expected) {
        gmVariable result;
        return !failed(callMethod(machine, receiver, "getMaxRotateSpeed", nullptr, 0, &result)) &&
            result.m_type == GM_FLOAT && std::fabs(result.m_value.m_float - expected) < 0.0001f;
    };
    const gmVariable emptyLimits(limits);
    const gmVariable initial(2.0f);
    if (!checkLimit(emptyLimits, 0) ||
        failed(callMethod(machine, emptyLimits, "setMaxRotateSpeed", &initial, 1, nullptr)) ||
        !checkLimit(emptyLimits, 0)) {
        std::fputs("empty multibody angular limit contract failed\n", stderr);
        return 1;
    }
    const gmVariable secondBody = makeBody(&machine);
    auto* limitBodies = physicsBodyList(&machine, limits);
    limitBodies->Set(&machine, 0, body);
    limitBodies->Set(&machine, 1, secondBody);
    const gmVariable secondaryLimit(3.0f);
    const gmVariable firstLimit(-0.25f);
    if (failed(callMethod(machine, secondBody, "setMaxRotateSpeed", &secondaryLimit, 1, nullptr)) ||
        failed(callMethod(machine, emptyLimits, "setMaxRotateSpeed", &firstLimit, 1, nullptr)) ||
        !checkLimit(body, -0.25f) || !checkLimit(emptyLimits, -0.25f) ||
        !checkLimit(secondBody, 3.0f)) {
        std::fputs("multibody first-body angular limit contract failed\n", stderr);
        return 1;
    }
    table->Set(&machine, "maxRotateSpeed", gmVariable(1.0f));
    const gmVariable pinType(9);
    gmVariable joint;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_createJoint),
                            gmVariable(GM_NULL, 0), &pinType, 1, &joint)) || joint.m_type != GM_TABLE) {
        std::fputs("pin joint creation failed\n", stderr);
        return 1;
    }
    const gmVariable pinArgs[] = {body, makeVec(&machine, 3, -2)};
    if (failed(callMethod(machine, joint, "setupPinJoint", pinArgs, 2, nullptr))) return 1;
    auto* physics = machine.AllocTableObject();
    physics->Set(&machine, "body", body);
    auto* bodies = machine.AllocTableObject();
    bodies->Set(&machine, 0, body);
    physics->Set(&machine, "bodies", gmVariable(bodies));
    auto* entity = machine.AllocTableObject();
    entity->Set(&machine, "PhysicsData", gmVariable(physics));
    auto* all = machine.AllocTableObject();
    all->Set(&machine, 0, gmVariable(entity));
    machine.GetGlobals()->Set(&machine, "testEntities", gmVariable(all));
    table->Set(&machine, "mass", gmVariable(1.0f));
    table->Set(&machine, "vx", gmVariable(1.0f));
    HostContactEvents events(machine);
    const auto integrated = stepJointedMotion(machine, all, 16.6667f, events);
    if (!integrated.contains(table) || std::fabs(fieldFloat(table, &machine, "x", 0) - 3) > 0.0001f ||
        std::fabs(fieldFloat(table, &machine, "y", 0) + 2) > 0.0001f) {
        std::fprintf(stderr, "pin joint motion contract failed: integrated=%d pos=(%g,%g)\n",
            integrated.contains(table), fieldFloat(table, &machine, "x", 0), fieldFloat(table, &machine, "y", 0));
        return 1;
    }
    return 0;
}
