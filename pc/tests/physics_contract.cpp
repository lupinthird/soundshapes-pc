#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int GM_CDECL countEntityCallback(gmThread* thread) {
    auto* machine = thread->GetMachine();
    auto* self = thisTable(thread);
    self->Set(machine, "callbackCount", gmVariable((int)fieldFloat(self, machine, "callbackCount", 0) + 1));
    return GM_OK;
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
    return getRotationResponse(first, 0) && getRotationResponse(receiver, 0);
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

int main() {
    gmMachine machine;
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
    stepEntityPrePhysics(machine, earlyBehavior);
    if (fieldFloat(table, &machine, "vx", 0) != 9 || fieldFloat(table, &machine, "vy", 0) != 12 ||
        fieldFloat(table, &machine, "rotateVel", 0) != 1) return 1;
    normalBehavior->Set(&machine, "PhysicsData", gmVariable(testPhysics));
    stepEntityPrePhysics(machine, normalBehavior);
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
    stepBodyPrePhysics(machine, table);
    if (fieldFloat(table, &machine, "rotateVel", 0) != -0.25f) return 1;
    const gmVariable negativeAngularLimit(-0.25f);
    if (failed(callMethod(machine, body, "setMaxRotateSpeed", &negativeAngularLimit, 1, nullptr))) return 1;
    table->Set(&machine, "rotateVel", gmVariable(1.0f));
    stepBodyPrePhysics(machine, table);
    if (fieldFloat(table, &machine, "rotateVel", 0) != 0.25f) return 1;
    const gmVariable negativeRate(-1.0f);
    const gmVariable negativeMax(-2.0f);
    if (failed(callMethod(machine, body, "setVelocityDecayRate", &negativeRate, 1, nullptr)) ||
        failed(callMethod(machine, body, "setMaxSpeed", &negativeMax, 1, nullptr))) return 1;
    table->Set(&machine, "vx", gmVariable(3.0f));
    table->Set(&machine, "vy", gmVariable(4.0f));
    stepBodyPrePhysics(machine, table);
    if (std::fabs(fieldFloat(table, &machine, "vx", 0) + 1.2f) > 0.0001f ||
        std::fabs(fieldFloat(table, &machine, "vy", 0) + 1.6f) > 0.0001f) return 1;
    const gmVariable strongDecay(100.0f);
    if (failed(callMethod(machine, body, "setVelocityDecayRate", &strongDecay, 1, nullptr))) return 1;
    stepBodyPrePhysics(machine, table);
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
