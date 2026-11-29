#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int GM_CDECL vehicleTrue(gmThread* thread) {
    thread->PushInt(1);
    return GM_OK;
}

static int preSolveCalls = 0;
static bool callbackArmedOtherFixture = false;
static bool callbackChangedMaterials = false;
static bool callbackChangedBullet = false;
static int disableCalls = 0;
static int forceCallbackCalls = 0;
static bool callbackSawUnacceleratedBody = false;
static int sensorBeginCalls = 0;
static bool sensorBeginSawContact = true;
static bool separationQueriesCorrect = true;
static bool checkLiveSeparation = true;
static int mutationCallbackCalls = 0;
static bool callbackMutationsCorrect = true;
static gmTableObject* reentrantRetirementPhysics = nullptr;
static bool reentrantRetirementAttempted = false;

int GM_CDECL mutateBodyInBegin(gmThread* thread) {
    auto& machine = *thread->GetMachine();
    const gmVariable body = thisTable(thread)->Get(&machine, "mainpb");
    auto* table = body.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref) : nullptr;
    b2Body* native = box2dBody(machine, table);
    if (!native || !g_box2dProbe->bridge.world().IsLocked()) {
        callbackMutationsCorrect = false;
        return GM_OK;
    }
    const float x = native->GetPosition().x;
    const gmVariable velocity = makeVec(&machine, 0.02f, 0);
    const gmVariable position = makeVec(&machine, 20, 0);
    const gmVariable direction = makeVec(&machine, 0, 1);
    const gmVariable omega(0.001f), mass(0.0f), speed(0.03f);
    gmVariable readVelocity, readPosition, readDirection, readOmega, readMass, readSpeed;
    if (failed(callMethod(machine, body, "setVel", &velocity, 1, nullptr)) ||
        failed(callMethod(machine, body, "setSpeed", &speed, 1, nullptr)) ||
        std::fabs(native->GetLinearVelocity().x - 0.03f) > 1e-6f ||
        failed(callMethod(machine, body, "setVel", &velocity, 1, nullptr)) ||
        failed(callMethod(machine, body, "setRotateVel", &omega, 1, nullptr)) ||
        failed(callMethod(machine, body, "setPos", &position, 1, nullptr)) ||
        failed(callMethod(machine, body, "setDir", &direction, 1, nullptr)) ||
        failed(callMethod(machine, body, "setMass", &mass, 1, nullptr)) ||
        failed(callMethod(machine, body, "getVelRef", nullptr, 0, &readVelocity))) {
        std::fprintf(stderr, "callback setter/ref setup call failed\\n");
        callbackMutationsCorrect = false;
        ++mutationCallbackCalls;
        return GM_OK;
    }
    auto* velocityRef = readVelocity.m_type == GM_TABLE ?
        (gmTableObject*)GM_MOBJECT(&machine, readVelocity.m_value.m_ref) : nullptr;
    if (!velocityRef) {
        std::fprintf(stderr, "callback getVelRef returned no vector\\n");
        callbackMutationsCorrect = false;
        ++mutationCallbackCalls;
        return GM_OK;
    }
    velocityRef->Set(&machine, "x", gmVariable(0.025f));
    gmVariable positionRef;
    if (failed(callMethod(machine, body, "getPosRef", nullptr, 0, &positionRef)) ||
        positionRef.m_type != GM_TABLE) {
        std::fprintf(stderr, "callback getPosRef failed or returned %d\\n", positionRef.m_type);
        callbackMutationsCorrect = false;
        ++mutationCallbackCalls;
        return GM_OK;
    }
    auto* positionVector = (gmTableObject*)GM_MOBJECT(&machine, positionRef.m_value.m_ref);
    const float y = native->GetPosition().y;
    positionVector->Set(&machine, "y", gmVariable(y + 0.01f));
    if (native->GetPosition().y != y ||
        fieldFloat(table, &machine, "_hostPendingPositionRef", 0) == 0) {
        std::fprintf(stderr, "callback position ref immediate/deferred state wrong: y=%g/%g pending=%g\\n",
            native->GetPosition().y, y, fieldFloat(table, &machine, "_hostPendingPositionRef", 0));
        callbackMutationsCorrect = false;
    }
    if (failed(callMethod(machine, body, "getVel", nullptr, 0, &readVelocity)) ||
        failed(callMethod(machine, body, "getSpeed", nullptr, 0, &readSpeed)) ||
        failed(callMethod(machine, body, "getPos", nullptr, 0, &readPosition)) ||
        failed(callMethod(machine, body, "getDir", nullptr, 0, &readDirection)) ||
        failed(callMethod(machine, body, "getRotateVel", nullptr, 0, &readOmega)) ||
        failed(callMethod(machine, body, "getMass", nullptr, 0, &readMass))) {
        callbackMutationsCorrect = false;
    } else {
        auto* vel = readVelocity.m_type == GM_TABLE ?
            (gmTableObject*)GM_MOBJECT(&machine, readVelocity.m_value.m_ref) : nullptr;
        auto* pos = readPosition.m_type == GM_TABLE ?
            (gmTableObject*)GM_MOBJECT(&machine, readPosition.m_value.m_ref) : nullptr;
        auto* dir = readDirection.m_type == GM_TABLE ?
            (gmTableObject*)GM_MOBJECT(&machine, readDirection.m_value.m_ref) : nullptr;
        if (!vel || !pos || !dir || std::fabs(native->GetLinearVelocity().x - 0.025f) > 1e-6f ||
            std::fabs(fieldFloat(vel, &machine, "x", 0) - 0.025f) > 1e-6f ||
            readSpeed.m_type != GM_FLOAT || std::fabs(readSpeed.m_value.m_float - 0.025f) > 1e-6f ||
            std::fabs(native->GetPosition().x - x) > 1e-6f ||
            std::fabs(fieldFloat(pos, &machine, "x", 0) - x) > 1e-6f ||
            native->GetAngle() != 0 || fieldFloat(dir, &machine, "x", 0) != 1 || native->GetMass() != 1 ||
            readMass.m_type != GM_FLOAT || readMass.m_value.m_float != 1 ||
            readOmega.m_type != GM_FLOAT || std::fabs(readOmega.m_value.m_float - 0.001f) > 1e-6f) {
            std::fprintf(stderr, "callback state: vel=%g/%g speed=%g pos=%g/%g ang=%g dir=%g mass=%g omega=%g pending=%g\\n",
                native->GetLinearVelocity().x, vel ? fieldFloat(vel, &machine, "x", 0) : -1,
                readSpeed.m_type == GM_FLOAT ? readSpeed.m_value.m_float : -1,
                native->GetPosition().x, pos ? fieldFloat(pos, &machine, "x", 0) : -1,
                native->GetAngle(), dir ? fieldFloat(dir, &machine, "x", 0) : -1,
                native->GetMass(), readOmega.m_type == GM_FLOAT ? readOmega.m_value.m_float : -1,
                fieldFloat(table, &machine, "_hostPendingPositionRef", 0));
            callbackMutationsCorrect = false;
        }
    }
    ++mutationCallbackCalls;
    return GM_OK;
}

int countPairCallback(gmThread* thread, const char* field) {
    auto* machine = thread->GetMachine();
    auto* entity = thisTable(thread);
    entity->Set(machine, field, gmVariable((int)fieldFloat(entity, machine, field, 0) + 1));
    return GM_OK;
}

int GM_CDECL countPairCollide(gmThread* thread) { return countPairCallback(thread, "_testCollide"); }
int GM_CDECL countPairTouch(gmThread* thread) { return countPairCallback(thread, "_testTouch"); }
int GM_CDECL countPairSeparate(gmThread* thread) {
    auto* machine = thread->GetMachine();
    auto* self = thisTable(thread);
    if (reentrantRetirementPhysics && !reentrantRetirementAttempted) {
        reentrantRetirementAttempted = true;
        removePhysicsBodies(machine, reentrantRetirementPhysics, -1);
        machine->CollectGarbage(true);
    }
    auto* other = thread->ParamType(0) == GM_TABLE ?
        behaviorForEntityShell(machine, thread->ParamTable(0)) : nullptr;
    const gmVariable ownPhysics = self->Get(machine, "PhysicsData");
    const gmVariable otherPhysics = other ? other->Get(machine, "PhysicsData") : gmVariable(GM_NULL, 0);
    const gmVariable selfValue(self);
    gmVariable own, reverse, iterator, item, valid;
    if (!g_box2dSeparation || ownPhysics.m_type != GM_TABLE || otherPhysics.m_type != GM_TABLE ||
        failed(callFunction(*machine, machine->AllocFunctionObject(gm_physicsIsColliding),
                            ownPhysics, &thread->Param(0), 1, &own)) ||
        failed(callFunction(*machine, machine->AllocFunctionObject(gm_physicsIsColliding),
                            otherPhysics, &selfValue, 1, &reverse))) {
        separationQueriesCorrect = false;
    } else {
        if (own.m_type != GM_INT || own.m_value.m_int != 1 || reverse.m_type != GM_INT ||
            reverse.m_value.m_int != (g_box2dSeparation->firstSide ? 1 : 0))
            separationQueriesCorrect = false;
        if (failed(callFunction(*machine, machine->AllocFunctionObject(gm_collidingEntities),
                                ownPhysics, nullptr, 0, &iterator)) ||
            failed(callMethod(*machine, iterator, "isValid", nullptr, 0, &valid)) ||
            valid.m_type != GM_INT || !valid.m_value.m_int ||
            failed(callMethod(*machine, iterator, "get", nullptr, 0, &item)) ||
            item.m_type != GM_TABLE || GM_MOBJECT(machine, item.m_value.m_ref) != other)
            separationQueriesCorrect = false;
        if (g_box2dSeparation->firstSide && checkLiveSeparation) {
            auto* contacts = machine->AllocTableObject();
            if (fillShapeContacts(machine, (gmTableObject*)GM_MOBJECT(machine, ownPhysics.m_value.m_ref),
                                  other, nullptr) != 0 ||
                fillShapeContacts(machine, (gmTableObject*)GM_MOBJECT(machine, otherPhysics.m_value.m_ref),
                                  self, contacts) != 1)
                separationQueriesCorrect = false;
        }
    }
    return countPairCallback(thread, "_testSeparate");
}

int GM_CDECL countSensorBegin(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    auto* entity = thisTable(thread);
    const gmVariable physics = entity->Get(machine, "PhysicsData");
    const gmVariable other = entity->Get(machine, "_testContactOther");
    if (physics.m_type != GM_TABLE || other.m_type != GM_TABLE) {
        sensorBeginSawContact = false;
    } else {
        auto* otherEntity = (gmTableObject*)GM_MOBJECT(machine, other.m_value.m_ref);
        const gmVariable otherPhysics = otherEntity->Get(machine, "PhysicsData");
        auto* ownContacts = machine->AllocTableObject();
        auto* otherContacts = machine->AllocTableObject();
        const int own = fillShapeContacts(machine,
            (gmTableObject*)GM_MOBJECT(machine, physics.m_value.m_ref), otherEntity, ownContacts);
        const int reverse = otherPhysics.m_type == GM_TABLE ? fillShapeContacts(machine,
            (gmTableObject*)GM_MOBJECT(machine, otherPhysics.m_value.m_ref), entity, otherContacts) : -1;
        if (own < 1 || reverse != own - (sensorBeginCalls % 2 == 0 ? 1 : 0) ||
            (sensorBeginCalls == 0 && anyPhysicsCollision(machine,
                (gmTableObject*)GM_MOBJECT(machine, otherPhysics.m_value.m_ref))))
            sensorBeginSawContact = false;
    }
    ++sensorBeginCalls;
    return GM_OK;
}

int GM_CDECL applyForceInPreSolve(gmThread* thread) {
    if (forceCallbackCalls++) return GM_OK;
    gmMachine* machine = thread->GetMachine();
    const gmVariable body = thisTable(thread)->Get(machine, "mainpb");
    auto* bodyTable = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
    b2Body* native = g_box2dProbe->bridge.body(box2dIdentity(*machine, bodyTable));
    callbackSawUnacceleratedBody = native && native->GetLinearVelocity().x == 0;
    const gmVariable force = makeVec(machine, -0.001f, 0);
    return failed(callMethod(*machine, body, "applyForce", &force, 1, nullptr)) ? GM_EXCEPTION : GM_OK;
}

int GM_CDECL disableContactInPreSolve(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    auto* info = machine->AllocTableObject();
    auto* contacts = machine->AllocTableObject();
    auto* contact = machine->AllocTableObject();
    info->Set(machine, "_contacts", gmVariable(contacts));
    contacts->Set(machine, 0, gmVariable(contact));
    contact->Set(machine, "_myShape", gmVariable(1));
    contact->Set(machine, "_otherShape", gmVariable(3));
    const gmVariable id(3);
    if (failed(callFunction(*machine, machine->AllocFunctionObject(gm_contactDisable),
                            gmVariable(info), &id, 1, nullptr))) return GM_EXCEPTION;
    ++disableCalls;
    return GM_OK;
}

int GM_CDECL armOtherBodyInPreSolve(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    const gmVariable body = thisTable(thread)->Get(machine, "_testOtherBody");
    if (body.m_type != GM_TABLE || failed(callMethod(*machine, body, "disableRestitutionThisFrame",
                                                     nullptr, 0, nullptr))) return GM_EXCEPTION;
    const gmVariable friction(0.6f), restitution(0.8f);
    if (failed(callMethod(*machine, body, "setFriction", &friction, 1, nullptr)) ||
        failed(callMethod(*machine, body, "setRestitution", &restitution, 1, nullptr))) return GM_EXCEPTION;
    const gmVariable bullet(1);
    if (failed(callMethod(*machine, body, "setIsBullet", &bullet, 1, nullptr))) return GM_EXCEPTION;
    auto* bodyTable = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
    auto* shapes = (gmTableObject*)GM_MOBJECT(machine, bodyTable->Get(machine, "_hostShapes").m_value.m_ref);
    auto* shape = (gmTableObject*)GM_MOBJECT(machine, shapes->Get(0).m_value.m_ref);
    if (g_box2dActiveFixtures) {
        const auto [first, last] = g_box2dActiveFixtures->fixtures.equal_range(shape);
        callbackArmedOtherFixture = first != last && first->second->IsRestitutionDisabled();
        callbackChangedMaterials = first != last &&
            std::fabs(first->second->GetFriction() - 0.6f) < 1e-6f &&
            std::fabs(first->second->GetRestitution() - 0.8f) < 1e-6f;
        callbackChangedBullet = first != last && first->second->GetBody()->IsBullet();
    }
    ++preSolveCalls;
    return GM_OK;
}

static bool shapeDefinitionMaterials(gmMachine& machine) {
    gmVariable definition;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_shapeDef),
                            gmVariable(GM_NULL, 0), nullptr, 0, &definition)) ||
        definition.m_type != GM_TABLE) return false;
    machine.GetGlobals()->Set(&machine, "__testShapeDef", definition);
    auto* def = (gmTableObject*)GM_MOBJECT(&machine, definition.m_value.m_ref);
    const gmVariable friction(0.7f), radius(1.0f);
    if (std::fabs(fieldFloat(def, &machine, "frictionForPlayer", 0) - 0.3f) > 1e-6f ||
        failed(callMethod(machine, definition, "setFrictionForPlayer", &friction, 1, nullptr)) ||
        failed(callMethod(machine, definition, "addCircle", &radius, 1, nullptr))) return false;
    auto* body = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__testMaterialBody", gmVariable(body));
    if (appendBodyShapes(&machine, body, def, 0) < 0) return false;
    auto* shapes = (gmTableObject*)GM_MOBJECT(&machine, body->Get(&machine, "_hostShapes").m_value.m_ref);
    auto* shape = (gmTableObject*)GM_MOBJECT(&machine, shapes->Get(0).m_value.m_ref);
    if (std::fabs(fieldFloat(shape, &machine, "frictionForPlayer", 0) - 0.7f) > 1e-6f ||
        failed(callMethod(machine, definition, "reset", nullptr, 0, nullptr)) ||
        std::fabs(fieldFloat(def, &machine, "frictionForPlayer", 0) - 0.3f) > 1e-6f ||
        std::fabs(fieldFloat(shape, &machine, "frictionForPlayer", 0) - 0.7f) > 1e-6f) return false;
    machine.GetGlobals()->Set(&machine, "__testShapeDef", gmVariable(GM_NULL, 0));
    machine.GetGlobals()->Set(&machine, "__testMaterialBody", gmVariable(GM_NULL, 0));
    return true;
}

static bool bodyControlIntervals(gmMachine& machine) {
    auto* body = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__testControlBody", gmVariable(body));
    setenv("SS_BOX2D_JOINTS", "1", 1);
    body->Set(&machine, "_hostPendingThrust", gmVariable(0.002f));
    body->Set(&machine, "_hostPendingRotate", gmVariable(0.003f));
    stepBodyPrePhysics(machine, body, 16.666666f);
    if (std::fabs(fieldFloat(body, &machine, "vx", 0) - 0.033333332f) > 1e-6f ||
        std::fabs(fieldFloat(body, &machine, "rotateVel", 0) - 0.05f) > 1e-6f) return false;
    body->Set(&machine, "vx", gmVariable(0.1f));
    body->Set(&machine, "_hostBrake", gmVariable(1));
    body->Set(&machine, "_hostBrakeAcc", gmVariable(0.002f));
    stepBodyPrePhysics(machine, body, 16.666666f);
    if (std::fabs(fieldFloat(body, &machine, "vx", 0) - 0.06666667f) > 1e-6f) return false;
    body->Set(&machine, "vx", gmVariable(0.0f));
    body->Set(&machine, "_hostPendingThrust", gmVariable(0.002f));
    stepBodyPrePhysics(machine, body, 0.01f);
    if (std::fabs(fieldFloat(body, &machine, "vx", 0) - 0.00002f) > 1e-7f) return false;
    unsetenv("SS_BOX2D_JOINTS");
    body->Set(&machine, "vx", gmVariable(0.0f));
    body->Set(&machine, "_hostPendingThrust", gmVariable(0.002f));
    stepBodyPrePhysics(machine, body, 16.666666f);
    machine.GetGlobals()->Set(&machine, "__testControlBody", gmVariable(GM_NULL, 0));
    return std::fabs(fieldFloat(body, &machine, "vx", 0) - 0.00002f) < 1e-7f;
}

static bool bodyBulletBinding(gmMachine& machine) {
    const gmVariable body = makeBody(&machine);
    machine.GetGlobals()->Set(&machine, "__testBulletBody", body);
    gmVariable result;
    if (failed(callMethod(machine, body, "isBullet", nullptr, 0, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 0) return false;
    const gmVariable enabled(1), disabled(0);
    if (failed(callMethod(machine, body, "setIsBullet", &enabled, 1, nullptr)) ||
        failed(callMethod(machine, body, "isBullet", nullptr, 0, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 1) return false;
    const gmVariable negativeZero(-0.0f);
    if (failed(callMethod(machine, body, "setIsBullet", &negativeZero, 1, nullptr)) ||
        failed(callMethod(machine, body, "isBullet", nullptr, 0, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 1) return false;
    if (failed(callMethod(machine, body, "setIsBullet", &disabled, 1, nullptr)) ||
        failed(callMethod(machine, body, "isBullet", nullptr, 0, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 0) return false;
    machine.GetGlobals()->Set(&machine, "__testBulletBody", gmVariable(GM_NULL, 0));
    return true;
}

static bool unjointedWorld(gmMachine& machine) {
    setenv("SS_BOX2D_JOINTS", "1", 1);
    auto* all = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    auto create = [&](int id, float x, float mass, bool sensor) {
        auto* entity = machine.AllocTableObject();
        all->Set(&machine, all->Count(), gmVariable(entity));
        auto* physics = machine.AllocTableObject();
        entity->Set(&machine, "PhysicsData", gmVariable(physics));
        physics->Set(&machine, "_hostOwner", gmVariable(entity));
        auto* body = machine.AllocTableObject();
        physicsBodyList(&machine, physics)->Set(&machine, 0, gmVariable(body));
        body->Set(&machine, "_hostPhysics", gmVariable(physics));
        body->Set(&machine, "x", gmVariable(x));
        body->Set(&machine, "mass", gmVariable(mass));
        entity->Set(&machine, "mainpb", gmVariable(body));
        auto* shapes = machine.AllocTableObject();
        body->Set(&machine, "_hostShapes", gmVariable(shapes));
        auto* shape = machine.AllocTableObject();
        shapes->Set(&machine, 0, gmVariable(shape));
        shape->Set(&machine, "_hostBody", gmVariable(body));
        shape->Set(&machine, "_hostShapeID", gmVariable(id));
        shape->Set(&machine, "r", gmVariable(0.5f));
        shape->Set(&machine, "sensor", gmVariable(sensor ? 1 : 0));
        return body;
    };
    auto* moving = create(301, 0, 1, false);
    moving->Set(&machine, "vx", gmVariable(0.01f));
    auto* fixed = create(302, 0.8f, 0, true);
    resetGeometryIndex();
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (!g_box2dProbe || !g_box2dProbe->bridge.body(box2dIdentity(machine, moving)) ||
        !g_box2dProbe->bridge.body(box2dIdentity(machine, fixed)) ||
        g_box2dProbe->bridge.entityPairs().size() != 1 ||
        std::fabs(fieldFloat(moving, &machine, "x", 0) - 0.16666666f) > 0.0001f) {
        std::fprintf(stderr, "unjointed bodies did not use the persistent Box2D world\n");
        return false;
    }
    b2Body* saved = g_box2dProbe->bridge.body(box2dIdentity(machine, moving));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (!g_box2dProbe || g_box2dProbe->bridge.body(box2dIdentity(machine, moving)) != saved ||
        std::fabs(fieldFloat(moving, &machine, "x", 0) - 0.33333333f) > 0.0001f) {
        std::fprintf(stderr, "unjointed body did not persist and integrate exactly once\n");
        return false;
    }
    auto* movingPhysics = (gmTableObject*)GM_MOBJECT(&machine, moving->Get(&machine, "_hostPhysics").m_value.m_ref);
    auto* movingEntity = (gmTableObject*)GM_MOBJECT(&machine, movingPhysics->Get(&machine, "_hostOwner").m_value.m_ref);
    bindMethod(&machine, movingEntity, "onEntityCollidePreSolve", mutateBodyInBegin);
    bindMethod(&machine, moving, "setVel", gm_bodySetVel);
    bindMethod(&machine, moving, "setSpeed", gm_bodySetSpeed);
    bindMethod(&machine, moving, "getVel", gm_bodyGetVel);
    bindMethod(&machine, moving, "getVelRef", gm_bodyGetVelRef);
    bindMethod(&machine, moving, "getPosRef", gm_bodyGetPosRef);
    bindMethod(&machine, moving, "getSpeed", gm_bodyGetSpeed);
    bindMethod(&machine, moving, "setPos", gm_bodySetPos);
    bindMethod(&machine, moving, "getPos", gm_bodyGetPos);
    bindMethod(&machine, moving, "setDir", gm_bodySetDir);
    bindMethod(&machine, moving, "getDir", gm_bodyGetDir);
    bindMethod(&machine, moving, "setMass", gm_bodySetMass);
    bindMethod(&machine, moving, "getMass", gm_bodyGetMass);
    bindMethod(&machine, moving, "setRotateVel", gm_bodySetRotateVel);
    bindMethod(&machine, moving, "getRotateVel", gm_bodyGetRotateVel);
    create(304, 1.1f, 0, true);
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (mutationCallbackCalls != 1 || !callbackMutationsCorrect ||
        std::fabs(fieldFloat(moving, &machine, "x", 0) - 0.33333333f) > 0.0001f ||
        std::fabs(fieldFloat(moving, &machine, "y", 0) - 0.01f) > 0.0001f ||
        std::fabs(fieldFloat(moving, &machine, "ang", 0) - 0.0166667f) > 0.0001f) {
        std::fprintf(stderr, "callback-time body mutations mismatch: calls=%d ok=%d x=%g ang=%g y=%g\n",
            mutationCallbackCalls, callbackMutationsCorrect,
            fieldFloat(moving, &machine, "x", 0), fieldFloat(moving, &machine, "ang", 0),
            fieldFloat(moving, &machine, "y", 0));
        return false;
    }
    movingEntity->Set(&machine, "onEntityCollidePreSolve", gmVariable(GM_NULL, 0));
    const gmVariable movingValue(moving), massZero(0.0f), massOne(1.0f);
    const gmVariable moved = makeVec(&machine, 2, 0), direction = makeVec(&machine, 0, 1);
    const gmVariable zeroDirection = makeVec(&machine, 1, 0), initialVelocity = makeVec(&machine, 0.01f, 0);
    if (failed(callMethod(machine, movingValue, "setPos", &moved, 1, nullptr)) ||
        failed(callMethod(machine, movingValue, "setDir", &direction, 1, nullptr)) ||
        failed(callMethod(machine, movingValue, "setMass", &massZero, 1, nullptr)) ||
        saved->GetPosition().x != 2 || std::fabs(saved->GetAngle() - 1.5707963f) > 0.0001f ||
        saved->GetMass() != 0 || saved->GetLinearVelocity().x != 0 ||
        failed(callMethod(machine, movingValue, "setMass", &massOne, 1, nullptr)) ||
        failed(callMethod(machine, movingValue, "setDir", &zeroDirection, 1, nullptr)) ||
        failed(callMethod(machine, movingValue, "setVel", &initialVelocity, 1, nullptr)) ||
        saved->GetMass() != 1 || saved->GetAngle() != 0 || saved->GetLinearVelocity().x != 0.01f) {
        std::fprintf(stderr, "unlocked body setters did not update the live Box2D body\n");
        return false;
    }
    const gmVariable isolated = makeVec(&machine, 10, 0), zeroVelocity = makeVec(&machine, 0, 0);
    const gmVariable sleepSpeed(0.01f);
    if (failed(callMethod(machine, movingValue, "setPos", &isolated, 1, nullptr)) ||
        failed(callMethod(machine, movingValue, "setVel", &zeroVelocity, 1, nullptr))) return false;
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    saved->PutToSleep();
    moving->Set(&machine, "_hostSleeping", gmVariable(1));
    if (failed(callMethod(machine, movingValue, "setSpeed", &sleepSpeed, 1, nullptr)) ||
        !saved->IsSleeping() || saved->GetLinearVelocity().x != 0.01f) {
        std::fprintf(stderr, "setSpeed must not wake a sleeping Box2D body\n");
        return false;
    }
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    b2Body* afterSleep = g_box2dProbe ? g_box2dProbe->bridge.body(box2dIdentity(machine, moving)) : nullptr;
    if (afterSleep != saved || !afterSleep->IsSleeping() || afterSleep->GetPosition().x != 10) {
        std::fprintf(stderr, "sleeping velocity lost native state: persistent=%d sleeping=%d x=%g\n",
                     afterSleep == saved, afterSleep ? afterSleep->IsSleeping() : -1,
                     afterSleep ? afterSleep->GetPosition().x : -1);
        return false;
    }
    if (failed(callMethod(machine, movingValue, "setVel", &initialVelocity, 1, nullptr)) ||
        saved->IsSleeping()) {
        std::fprintf(stderr, "nonzero setVel failed to wake a sleeping body\n");
        return false;
    }
    auto* second = create(303, -1.0f, 1, false);
    const gmVariable type(1);
    gmVariable joint;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_createJoint),
                            gmVariable(GM_NULL, 0), &type, 1, &joint)) || joint.m_type != GM_TABLE)
        return false;
    const gmVariable args[] = {gmVariable(moving), gmVariable(second), makeVec(&machine, -0.3f, 0)};
    if (failed(callMethod(machine, joint, "setupJoint", args, 3, nullptr))) return false;
    auto* jointTable = (gmTableObject*)GM_MOBJECT(&machine, joint.m_value.m_ref);
    const auto jointId = box2dIdentity(machine, jointTable);
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (!g_box2dProbe || g_box2dProbe->bridge.body(box2dIdentity(machine, moving)) != saved ||
        !g_box2dProbe->bridge.joint(jointId)) {
        std::fprintf(stderr, "a non-vehicle joint did not join the existing Box2D world\n");
        return false;
    }
    retireJoints(&machine, nullptr, jointTable);
    const gmVariable pinType(9);
    gmVariable pinJoint;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_createJoint),
                            gmVariable(GM_NULL, 0), &pinType, 1, &pinJoint)) ||
        pinJoint.m_type != GM_TABLE) return false;
    const b2Vec2 pinAnchor = saved->GetPosition();
    const gmVariable pinArgs[] = {gmVariable(moving), makeVec(&machine, pinAnchor.x, pinAnchor.y)};
    const gmVariable pinMotor[] = {gmVariable(1), gmVariable(0.01f), gmVariable(0.0001f)};
    if (failed(callMethod(machine, pinJoint, "setPinMotor", pinMotor, 3, nullptr)) ||
        failed(callMethod(machine, pinJoint, "setupPinJoint", pinArgs, 2, nullptr))) return false;
    auto* pinTable = (gmTableObject*)GM_MOBJECT(&machine, pinJoint.m_value.m_ref);
    const auto pinId = box2dIdentity(machine, pinTable);
    saved->SetLinearVelocity(b2Vec2(0.01f, 0));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (!g_box2dProbe || !g_box2dProbe->bridge.joint(pinId) ||
        std::hypot(saved->GetPosition().x - pinAnchor.x, saved->GetPosition().y - pinAnchor.y) > 0.001f) {
        std::fprintf(stderr, "retail type-9 pin did not join the persistent world at its world anchor\n");
        return false;
    }
    auto* nativePin = static_cast<b2RevoluteJoint*>(g_box2dProbe->bridge.joint(pinId));
    if (!nativePin->IsMotorEnabled() || nativePin->GetMotorSpeed() != 0.01f) {
        std::fprintf(stderr, "type-9 pin motor definition did not reach its Box2D joint\n");
        return false;
    }
    const float angleBeforeMotor = saved->GetAngle();
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (std::fabs(saved->GetAngle() - angleBeforeMotor) < 1e-7f) {
        std::fprintf(stderr, "type-9 pin motor did not drive angular motion\n");
        return false;
    }
    const gmVariable pinMotorOff(0);
    if (failed(callMethod(machine, pinJoint, "setPinMotor", &pinMotorOff, 1, nullptr)) ||
        !nativePin->IsMotorEnabled()) return false;
    const gmVariable pinConstraint[] = {gmVariable(1), gmVariable(0), gmVariable(0)};
    if (failed(callMethod(machine, pinJoint, "setPinAngularConstraint", pinConstraint, 3, nullptr)) ||
        nativePin->IsLimitEnabled()) {
        std::fprintf(stderr, "pin definition setter changed an existing joint\n");
        return false;
    }
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (!nativePin->IsMotorEnabled() || nativePin->IsLimitEnabled()) {
        std::fprintf(stderr, "pin definition setters changed the joint on synchronization\n");
        return false;
    }
    retireJoints(&machine, nullptr, pinTable);
    gmVariable lockedPin;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_createJoint),
                            gmVariable(GM_NULL, 0), &pinType, 1, &lockedPin)) ||
        failed(callMethod(machine, lockedPin, "setPinAngularConstraint", pinConstraint, 3, nullptr)) ||
        failed(callMethod(machine, lockedPin, "setupPinJoint", pinArgs, 2, nullptr))) return false;
    auto* lockedPinTable = (gmTableObject*)GM_MOBJECT(&machine, lockedPin.m_value.m_ref);
    const auto lockedPinId = box2dIdentity(machine, lockedPinTable);
    saved->SetAngularVelocity(0.1f);
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    auto* lockedNative = static_cast<b2RevoluteJoint*>(g_box2dProbe->bridge.joint(lockedPinId));
    if (!lockedNative || !lockedNative->IsLimitEnabled() || std::fabs(lockedNative->GetJointAngle()) > 0.001f) {
        std::fprintf(stderr, "type-9 angular limit did not constrain the pin rotation: angle=%g joint=%g\n",
                     saved->GetAngle(), lockedNative ? lockedNative->GetJointAngle() : -999);
        return false;
    }
    retireJoints(&machine, nullptr, lockedPinTable);
    gmVariable positionRef, velocityRef;
    if (failed(callMethod(machine, movingValue, "getPosRef", nullptr, 0, &positionRef)) ||
        failed(callMethod(machine, movingValue, "getVelRef", nullptr, 0, &velocityRef)) ||
        positionRef.m_type != GM_TABLE || velocityRef.m_type != GM_TABLE) return false;
    auto* mutablePosition = (gmTableObject*)GM_MOBJECT(&machine, positionRef.m_value.m_ref);
    auto* mutableVelocity = (gmTableObject*)GM_MOBJECT(&machine, velocityRef.m_value.m_ref);
    mutablePosition->Set(&machine, "x", gmVariable(5));
    mutablePosition->Set(&machine, "y", gmVariable(2));
    mutableVelocity->Set(&machine, "x", gmVariable(0.03f));
    mutableVelocity->Set(&machine, "y", gmVariable(-0.01f));
    if (saved->GetPosition().x != 5 || saved->GetPosition().y != 2 ||
        saved->GetLinearVelocity().x != 0.03f || saved->GetLinearVelocity().y != -0.01f) {
        std::fprintf(stderr, "unlocked position/velocity references did not update live Box2D state\n");
        return false;
    }
    resetBox2DProbe(machine);
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(GM_NULL, 0));
    unsetenv("SS_BOX2D_JOINTS");
    resetGeometryIndex();
    return true;
}

static bool removeBodyIdentity(gmMachine& machine) {
    setenv("SS_BOX2D_JOINTS", "1", 1);
    auto* physics = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_removeBodyTest", gmVariable(physics));
    auto* bodies = physicsBodyList(&machine, physics);
    physics->Set(&machine, "_hostTestBodies", gmVariable(bodies));
    auto create = [&](int id) {
        const gmVariable value = makeBody(&machine);
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        body->Set(&machine, "objectID", gmVariable(id));
        body->Set(&machine, "_hostPhysics", gmVariable(physics));
        bodies->Set(&machine, bodies->Count(), value);
        registerBodyID(&machine, body);
        return body;
    };
    auto* a = create(101);
    auto* b = create(202);
    auto* c = create(303);
    auto remove = [&](int id) {
        const gmVariable arg(id);
        return !failed(callFunction(machine, machine.AllocFunctionObject(gm_removeBody),
                                    gmVariable(physics), &arg, 1, nullptr));
    };
    if (!remove(0) || physicsBodyList(&machine, physics)->Count() != 3 ||
        !remove(202) || physicsBodyList(&machine, physics)->Count() != 2 ||
        GM_MOBJECT(&machine, physicsBodyList(&machine, physics)->Get(0).m_value.m_ref) != a ||
        GM_MOBJECT(&machine, physicsBodyList(&machine, physics)->Get(1).m_value.m_ref) != c ||
        fieldFloat(b, &machine, "_hostRetired", 0) != 1 || g_bodiesById.contains(202) ||
        !remove(303) || physicsBodyList(&machine, physics)->Count() != 1 ||
        !remove(-7) || physicsBodyList(&machine, physics)->Count() != 0 ||
        g_bodiesById.contains(101) || g_bodiesById.contains(303)) {
        std::fprintf(stderr, "probe removeBody did not select live object IDs or remove all for negative IDs\n");
        return false;
    }
    machine.GetGlobals()->Set(&machine, "__ss_removeBodyTest", gmVariable(GM_NULL, 0));
    unsetenv("SS_BOX2D_JOINTS");
    return true;
}

static bool relativeJointWorld(gmMachine& machine) {
    setenv("SS_BOX2D_JOINTS", "1", 1);
    auto* all = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    auto create = [&](float x, float vx) {
        auto* entity = machine.AllocTableObject();
        all->Set(&machine, all->Count(), gmVariable(entity));
        auto* physics = machine.AllocTableObject();
        entity->Set(&machine, "PhysicsData", gmVariable(physics));
        physics->Set(&machine, "_hostOwner", gmVariable(entity));
        auto* body = machine.AllocTableObject();
        physicsBodyList(&machine, physics)->Set(&machine, 0, gmVariable(body));
        body->Set(&machine, "_hostPhysics", gmVariable(physics));
        body->Set(&machine, "x", gmVariable(x));
        body->Set(&machine, "vx", gmVariable(vx));
        body->Set(&machine, "mass", gmVariable(1));
        entity->Set(&machine, "mainpb", gmVariable(body));
        return body;
    };
    auto* a = create(0, 0.01f);
    auto* b = create(10, 0.02f);
    const gmVariable type(kRelativeJointType);
    gmVariable joint;
    const gmVariable args[] = {gmVariable(a), gmVariable(b)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_createJoint),
                            gmVariable(GM_NULL, 0), &type, 1, &joint)) ||
        failed(callMethod(machine, joint, "setupRelativeJoint", args, 2, nullptr))) return false;
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, joint.m_value.m_ref);
    const auto id = box2dIdentity(machine, table);
    const gmVariable relative = makeVec(&machine, 10, 20);
    if (failed(callMethod(machine, joint, "setRelativeVel", &relative, 1, nullptr))) return false;
    a->Set(&machine, "vx", gmVariable(0.03f));
    resetGeometryIndex();
    ++g_currentTick;
    stepHostMotion(machine, 1);
    if (!g_box2dProbe || !g_box2dProbe->bridge.joint(id) ||
        g_box2dProbe->bridge.joint(id)->GetType() != e_relativeJoint ||
        std::fabs(fieldFloat(b, &machine, "vx", 0) - 0.04f) > 1e-6f) {
        std::fprintf(stderr, "relative joint failed to preserve setup-time velocity snapshot\n");
        return false;
    }
    b2Joint* native = g_box2dProbe->bridge.joint(id);
    a->Set(&machine, "vx", gmVariable(0.04f));
    ++g_currentTick;
    stepHostMotion(machine, 1);
    if (!g_box2dProbe || g_box2dProbe->bridge.joint(id) != native ||
        std::fabs(fieldFloat(b, &machine, "vx", 0) - 0.05f) > 1e-6f) {
        std::fprintf(stderr, "relative joint did not retain its live velocity snapshot\n");
        return false;
    }
    retireJoints(&machine, nullptr, table);
    if (g_box2dProbe->bridge.joint(id)) {
        std::fprintf(stderr, "unlocked joint retirement was not immediate\n");
        return false;
    }
    ++g_currentTick;
    stepHostMotion(machine, 1);
    if (!g_box2dProbe || g_box2dProbe->bridge.joint(id)) return false;
    gmVariable secondJoint;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_createJoint),
                            gmVariable(GM_NULL, 0), &type, 1, &secondJoint)) ||
        failed(callMethod(machine, secondJoint, "setupRelativeJoint", args, 2, nullptr))) return false;
    auto* secondTable = (gmTableObject*)GM_MOBJECT(&machine, secondJoint.m_value.m_ref);
    a->Set(&machine, "vx", gmVariable(0.06f));
    ++g_currentTick;
    stepHostMotion(machine, 1);
    if (std::fabs(fieldFloat(b, &machine, "vx", 0) - 0.07f) > 1e-6f) {
        std::fprintf(stderr, "relative joint did not snapshot an already-managed body\n");
        return false;
    }
    const auto secondId = box2dIdentity(machine, secondTable);
    b2Body* nativeA = box2dBody(machine, a);
    b2Body* nativeB = box2dBody(machine, b);
    if (!nativeA || !nativeB) return false;
    nativeA->PutToSleep();
    nativeB->PutToSleep();
    a->Set(&machine, "_hostSleeping", gmVariable(1));
    b->Set(&machine, "_hostSleeping", gmVariable(1));
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_deleteJoint),
                            gmVariable(GM_NULL, 0), &secondJoint, 1, nullptr)) ||
        g_box2dProbe->bridge.joint(secondId) || nativeA->IsSleeping() || nativeB->IsSleeping() ||
        fieldFloat(a, &machine, "_hostSleeping", 1) != 0 ||
        fieldFloat(b, &machine, "_hostSleeping", 1) != 0) {
        std::fprintf(stderr, "unlocked deleteJoint did not immediately retire and wake its bodies\n");
        return false;
    }
    a->Set(&machine, "vx", gmVariable(0.0f));
    b->Set(&machine, "vx", gmVariable(0.0f));
    auto createLink = [&]() {
        gmVariable link;
        if (failed(callFunction(machine, machine.AllocFunctionObject(gm_createJoint),
                                gmVariable(GM_NULL, 0), &type, 1, &link)) ||
            failed(callMethod(machine, link, "setupRelativeJoint", args, 2, nullptr)))
            return gmVariable(GM_NULL, 0);
        return link;
    };
    const gmVariable first = createLink(), second = createLink();
    if (first.m_type != GM_TABLE || second.m_type != GM_TABLE) return false;
    const auto firstId = box2dIdentity(machine, (gmTableObject*)GM_MOBJECT(&machine, first.m_value.m_ref));
    const auto otherId = box2dIdentity(machine, (gmTableObject*)GM_MOBJECT(&machine, second.m_value.m_ref));
    ++g_currentTick;
    stepHostMotion(machine, 1);
    if (!g_box2dProbe || !g_box2dProbe->bridge.joint(firstId) || !g_box2dProbe->bridge.joint(otherId))
        return false;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_deleteAllJoints),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr)) ||
        g_box2dProbe->bridge.joint(firstId) || g_box2dProbe->bridge.joint(otherId)) {
        std::fprintf(stderr, "unlocked deleteAllJoints did not immediately retire all native joints\n");
        return false;
    }
    const gmVariable bodyLink = createLink();
    if (bodyLink.m_type != GM_TABLE) return false;
    const auto bodyLinkId = box2dIdentity(machine, (gmTableObject*)GM_MOBJECT(&machine, bodyLink.m_value.m_ref));
    ++g_currentTick;
    stepHostMotion(machine, 1);
    if (!g_box2dProbe || !g_box2dProbe->bridge.joint(bodyLinkId)) return false;
    auto* aPhysics = (gmTableObject*)GM_MOBJECT(&machine, a->Get(&machine, "_hostPhysics").m_value.m_ref);
    removePhysicsBodies(&machine, aPhysics, -1);
    if (g_box2dProbe->bridge.joint(bodyLinkId) ||
        g_box2dProbe->bridge.body(box2dIdentity(machine, a)) ||
        !g_box2dProbe->bridge.body(box2dIdentity(machine, b))) {
        std::fprintf(stderr, "body retirement did not immediately retire its native body and joint\n");
        return false;
    }
    resetBox2DProbe(machine);
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(GM_NULL, 0));
    unsetenv("SS_BOX2D_JOINTS");
    resetGeometryIndex();
    return true;
}

static bool persistentVehicle(gmMachine& machine, gmTableObject* joint) {
    setenv("SS_BOX2D_JOINTS", "1", 1);
    machine.GetGlobals()->Set(&machine, "__testJoint", gmVariable(joint));
    resetGeometryIndex();
    auto* all = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    auto makeEntity = [&](bool vehicle) {
        auto* entity = machine.AllocTableObject();
        all->Set(&machine, all->Count(), gmVariable(entity));
        auto* physics = machine.AllocTableObject();
        entity->Set(&machine, "PhysicsData", gmVariable(physics));
        physics->Set(&machine, "_hostOwner", gmVariable(entity));
        if (vehicle) bindMethod(&machine, entity, "getIsVehicle", vehicleTrue);
        return entity;
    };
    auto makeBody = [&](gmTableObject* entity, float x, float y, float mass, int shapeId) {
        auto* physics = (gmTableObject*)GM_MOBJECT(&machine, entity->Get(&machine, "PhysicsData").m_value.m_ref);
        auto* body = machine.AllocTableObject();
        auto* list = physicsBodyList(&machine, physics);
        list->Set(&machine, list->Count(), gmVariable(body));
        body->Set(&machine, "_hostPhysics", gmVariable(physics));
        body->Set(&machine, "x", gmVariable(x));
        body->Set(&machine, "y", gmVariable(y));
        body->Set(&machine, "mass", gmVariable(mass));
        auto* shapes = machine.AllocTableObject();
        body->Set(&machine, "_hostShapes", gmVariable(shapes));
        auto* shape = machine.AllocTableObject();
        shapes->Set(&machine, 0, gmVariable(shape));
        shape->Set(&machine, "_hostBody", gmVariable(body));
        shape->Set(&machine, "_hostShapeID", gmVariable(shapeId));
        shape->Set(&machine, "r", gmVariable(0.5f));
        return body;
    };
    auto* vehicle = makeEntity(true);
    auto* chassis = makeBody(vehicle, 0, 0, 1, 1);
    auto* wheel = makeBody(vehicle, 0, 2, 1, 2);
    auto shapeOf = [&](gmTableObject* body) {
        const gmVariable shapes = body->Get(&machine, "_hostShapes");
        auto* list = (gmTableObject*)GM_MOBJECT(&machine, shapes.m_value.m_ref);
        return (gmTableObject*)GM_MOBJECT(&machine, list->Get(0).m_value.m_ref);
    };
    auto* chassisShape = shapeOf(chassis);
    auto* wheelShape = shapeOf(wheel);
    chassisShape->Set(&machine, "frictionForPlayer", gmVariable(0.7f));
    chassisShape->Set(&machine, "_hostDisableRestitution", gmVariable(1));
    bindMethod(&machine, wheel, "disableRestitutionThisFrame", gm_bodyDisableRestitution);
    bindMethod(&machine, wheel, "setFriction", gm_bodySetFriction);
    bindMethod(&machine, wheel, "setRestitution", gm_bodySetRestitution);
    bindMethod(&machine, wheel, "setIsBullet", gm_bodySetIsBullet);
    bindMethod(&machine, vehicle, "onEntityCollidePreSolve", armOtherBodyInPreSolve);
    vehicle->Set(&machine, "_testOtherBody", gmVariable(wheel));
    chassis->Set(&machine, "rotateVel", gmVariable(0.01f));
    auto* ground = makeEntity(false);
    auto* groundBody = makeBody(ground, 0.8f, 0, 0, 3);
    auto* groundShapes = (gmTableObject*)GM_MOBJECT(&machine, groundBody->Get(&machine, "_hostShapes").m_value.m_ref);
    auto* groundSensor = machine.AllocTableObject();
    groundShapes->Set(&machine, 1, gmVariable(groundSensor));
    groundSensor->Set(&machine, "_hostBody", gmVariable(groundBody));
    groundSensor->Set(&machine, "_hostShapeID", gmVariable(4));
    groundSensor->Set(&machine, "r", gmVariable(0.2f));
    groundSensor->Set(&machine, "y", gmVariable(5.0f));
    groundSensor->Set(&machine, "sensor", gmVariable(1));
    auto* registered = (gmTableObject*)GM_MOBJECT(&machine,
        machine.GetGlobals()->Get(&machine, "__ss_shapesByID").m_value.m_ref);
    registered->Set(&machine, 1, gmVariable(chassisShape));
    registered->Set(&machine, 2, gmVariable(wheelShape));
    registered->Set(&machine, 3, gmVariable(shapeOf(groundBody)));
    registered->Set(&machine, 4, gmVariable(groundSensor));
    auto* wall = makeEntity(false);
    auto* wallBody = makeBody(wall, 100, 0, 0, 5);
    shapeOf(wallBody)->Set(&machine, "category", gmVariable(1024));
    all->Set(&machine, 2, gmVariable(GM_NULL, 0));
    const int sensorSlot = all->Count();
    auto* sensorEntity = makeEntity(false);
    auto* sensorBody = makeBody(sensorEntity, 200, 0, 0, 6);
    shapeOf(sensorBody)->Set(&machine, "sensor", gmVariable(1));
    auto* main = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_active", gmVariable(main));
    main->Set(&machine, "wallEntity", gmVariable(wall));
    joint->Set(&machine, "needsHighAccuracy", gmVariable(0));
    const gmVariable setupArgs[] = {gmVariable(chassis), gmVariable(wheel), makeVec(&machine, 0, 1)};
    const gmVariable limits[] = {gmVariable(1), gmVariable(-0.2f), gmVariable(0.2f)};
    const gmVariable one(1), zero(0);
    if (failed(callMethod(machine, gmVariable(joint), "setupJoint", setupArgs, 3, nullptr)) ||
        failed(callMethod(machine, gmVariable(joint), "setRevoluteAngularConstraint", limits, 3, nullptr)) ||
        failed(callMethod(machine, gmVariable(joint), "setIsNeedsHighAccuracy", &one, 1, nullptr)) ||
        failed(callMethod(machine, gmVariable(joint), "setIsBodiesCollidable", &one, 1, nullptr)) ||
        fieldFloat(joint, &machine, "_hostLiveHighAccuracy", -1) != 0) {
        std::fprintf(stderr, "joint setup did not snapshot its native definition\n");
        return false;
    }
    auto step = [&]() {
        HostContactEvents events(machine);
        events.beginStep();
        return stepJointedMotion(machine, all, 16.666666f, events);
    };
    const auto integrated = step();
    if (integrated.size() != 2 || !g_box2dProbe) {
        std::fprintf(stderr, "vehicle did not enter the Box2D path\n");
        return false;
    }
    const auto bodyId = box2dIdentity(machine, chassis);
    const auto jointId = box2dIdentity(machine, joint);
    const auto groundId = box2dIdentity(machine, groundBody);
    const auto wallId = box2dIdentity(machine, wallBody);
    const auto sensorId = box2dIdentity(machine, sensorBody);
    constexpr Box2DWorldBridge::Id chassisFixtureId = (Box2DWorldBridge::Id{1} << 32) | 1;
    constexpr Box2DWorldBridge::Id groundFixtureId = (Box2DWorldBridge::Id{1} << 32) | 3;
    constexpr Box2DWorldBridge::Id groundSensorId = (Box2DWorldBridge::Id{1} << 32) | 4;
    b2Body* savedBody = g_box2dProbe->bridge.body(bodyId);
    b2Body* savedWheel = g_box2dProbe->bridge.body(box2dIdentity(machine, wheel));
    b2Fixture* savedFixture = g_box2dProbe->bridge.fixture(bodyId, chassisFixtureId);
    b2Joint* savedJoint = g_box2dProbe->bridge.joint(jointId);
    b2Body* savedGround = g_box2dProbe->bridge.body(groundId);
    b2Fixture* savedGroundFixture = g_box2dProbe->bridge.fixture(groundId, groundFixtureId);
    b2Fixture* savedGroundSensor = g_box2dProbe->bridge.fixture(groundId, groundSensorId);
    b2Fixture* savedWall = g_box2dProbe->bridge.fixture(wallId, (Box2DWorldBridge::Id{1} << 32) | 5);
    b2Fixture* isolatedSensor = g_box2dProbe->bridge.fixture(sensorId, (Box2DWorldBridge::Id{1} << 32) | 6);
    if (!savedBody || !savedFixture || !savedJoint || savedBody->GetUserData() ||
        savedFixture->GetUserData() || std::fabs(savedFixture->GetFrictionForPlayer() - 0.7f) > 1e-6f ||
        !savedGround || !savedGroundFixture || !savedGroundSensor || !savedGroundSensor->IsSensor() ||
        !savedWall || savedWall->GetFilterData().categoryBits != 1024 ||
        !isolatedSensor || !isolatedSensor->IsSensor() ||
        fieldFloat(chassisShape, &machine, "_hostDisableRestitution", 0) != 0 ||
        fieldFloat(wheelShape, &machine, "_hostDisableRestitution", 0) == 0 ||
        preSolveCalls == 0 || !callbackArmedOtherFixture || !callbackChangedMaterials || !callbackChangedBullet ||
        !savedWheel || !savedWheel->IsBullet() || !savedJoint->GetCollideConnected() ||
        static_cast<b2RevoluteJoint*>(savedJoint)->IsLimitEnabled() ||
        g_box2dActiveFixtures) {
        std::fprintf(stderr, "vehicle objects or cleared callback data missing\n");
        return false;
    }
    if (failed(callMethod(machine, gmVariable(joint), "setIsBodiesCollidable", &zero, 1, nullptr)) ||
        savedJoint->GetCollideConnected()) {
        std::fprintf(stderr, "joint collision setter did not update the live joint\n");
        return false;
    }
    if (failed(callMethod(machine, gmVariable(joint), "setRevoluteAngularConstraint", limits, 3, nullptr)) ||
        static_cast<b2RevoluteJoint*>(savedJoint)->IsLimitEnabled()) {
        std::fprintf(stderr, "revolute definition setter changed an existing joint\n");
        return false;
    }
    vehicle->Set(&machine, "onEntityCollidePreSolve", gmVariable(GM_NULL, 0));
    step();
    if (g_box2dProbe->bridge.body(box2dIdentity(machine, wheel)) != savedWheel || !savedWheel->IsBullet() ||
        static_cast<b2RevoluteJoint*>(savedJoint)->IsLimitEnabled()) {
        std::fprintf(stderr, "callback bullet state did not persist across synchronization\n");
        return false;
    }
    const gmVariable bulletOff(0);
    if (failed(callMethod(machine, gmVariable(wheel), "setIsBullet", &bulletOff, 1, nullptr)) ||
        g_box2dProbe->bridge.body(box2dIdentity(machine, wheel))->IsBullet()) {
        std::fprintf(stderr, "bullet setter did not update the live Box2D body\n");
        return false;
    }
    machine.CollectGarbage(true);
    step();
    if (!g_box2dProbe || g_box2dProbe->bridge.body(bodyId) != savedBody ||
        g_box2dProbe->bridge.fixture(bodyId, chassisFixtureId) != savedFixture ||
        g_box2dProbe->bridge.joint(jointId) != savedJoint ||
        savedBody->GetUserData() || savedFixture->GetUserData()) {
        std::fprintf(stderr, "vehicle physics objects did not survive a step and collection\n");
        return false;
    }
    b2Contact* contact = g_box2dProbe->bridge.world().GetContactList();
    if (!contact) {
        std::fprintf(stderr, "vehicle contact was not created\n");
        return false;
    }
    step();
    if (g_box2dProbe->bridge.world().GetContactList() != contact) {
        std::fprintf(stderr, "vehicle contact was not retained across steps\n");
        return false;
    }
    groundBody->Set(&machine, "x", gmVariable(0.79f));
    step();
    if (g_box2dProbe->bridge.body(groundId) != savedGround ||
        g_box2dProbe->bridge.fixture(groundId, groundFixtureId) != savedGroundFixture ||
        g_box2dProbe->bridge.fixture(groundId, groundSensorId) != savedGroundSensor ||
        g_box2dProbe->bridge.world().GetContactList() != contact ||
        std::fabs(savedGround->GetPosition().x - 0.79f) > 1e-6f) {
        std::fprintf(stderr, "moving static ground must retain its live fixtures and contact\n");
        return false;
    }
    bindMethod(&machine, vehicle, "onEntityCollidePreSolve", disableContactInPreSolve);
    step();
    if (disableCalls) {
        std::fprintf(stderr, "persistent contact repeated the begin callback\n");
        return false;
    }
    groundBody->Set(&machine, "x", gmVariable(10.0f));
    step();
    groundBody->Set(&machine, "x", gmVariable(0.79f));
    step();
    contact = g_box2dProbe->bridge.world().GetContactList();
    if (!disableCalls || !contact || contact->IsSolid()) {
        std::fprintf(stderr, "pre-solve disable did not set the native persistent contact sensor bit\n");
        return false;
    }
    const int disabledAt = disableCalls;
    step();
    if (disableCalls != disabledAt || contact->IsSolid()) {
        std::fprintf(stderr, "disabled contact repeated pre-solve or became solid\n");
        return false;
    }
    vehicle->Set(&machine, "onEntityCollidePreSolve", gmVariable(GM_NULL, 0));
    setShapeSensor(&machine, chassisShape, 1);
    setShapeSensor(&machine, chassisShape, 0);
    if (!contact->IsSolid() || savedFixture->IsSensor()) {
        std::fprintf(stderr, "sensor transitions must immediately restore contact solidity\n");
        return false;
    }
    auto* distanceJoint = machine.AllocTableObject();
    jointRegistry(&machine)->Set(&machine, jointRegistry(&machine)->Count(), gmVariable(distanceJoint));
    distanceJoint->Set(&machine, "type", gmVariable(kDistanceJointType));
    distanceJoint->Set(&machine, "_a", gmVariable(chassis));
    distanceJoint->Set(&machine, "_b", gmVariable(wheel));
    distanceJoint->Set(&machine, "_distance", gmVariable(std::hypot(
        fieldFloat(wheel, &machine, "x", 0) - fieldFloat(chassis, &machine, "x", 0),
        fieldFloat(wheel, &machine, "y", 0) - fieldFloat(chassis, &machine, "y", 0))));
    distanceJoint->Set(&machine, "_ready", gmVariable(1));
    const auto distanceId = box2dIdentity(machine, distanceJoint);
    if (step().size() != 2 || !g_box2dProbe ||
        !g_box2dProbe->bridge.joint(distanceId) ||
        g_box2dProbe->bridge.joint(distanceId)->GetType() != e_distanceJoint ||
        g_box2dProbe->bridge.joint(jointId) != savedJoint) {
        std::fprintf(stderr, "vehicle distance joint did not join the persistent Box2D world\n");
        return false;
    }
    b2Joint* savedDistance = g_box2dProbe->bridge.joint(distanceId);
    step();
    if (!g_box2dProbe || g_box2dProbe->bridge.joint(distanceId) != savedDistance) {
        std::fprintf(stderr, "vehicle distance joint did not persist across steps\n");
        return false;
    }
    retireJoints(&machine, nullptr, distanceJoint);
    step();
    if (!g_box2dProbe || g_box2dProbe->bridge.joint(distanceId) ||
        g_box2dProbe->bridge.joint(jointId) != savedJoint) {
        std::fprintf(stderr, "vehicle distance joint retirement rebuilt the remaining joint\n");
        return false;
    }
    for (auto* body : {chassis, wheel}) {
        for (const char* key : {"vx", "vy", "rotateVel"})
            body->Set(&machine, key, gmVariable(0.0f));
        body->Set(&machine, "_hostSleeping", gmVariable(1));
        body->Set(&machine, "_hostSleepTime", gmVariable(0.0f));
    }
    if (step().size() != 2 || !savedBody->IsSleeping() || step().size() != 2) {
        std::fprintf(stderr, "sleeping vehicle left the persistent Box2D world\n");
        return false;
    }
    updateSleepingIslands(machine, all, 20);
    if (fieldFloat(chassis, &machine, "_hostSleepTime", 0) != 0) {
        std::fprintf(stderr, "host sleep bookkeeping changed a Box2D body\n");
        return false;
    }
    const gmVariable shapes = chassis->Get(&machine, "_hostShapes");
    auto* items = (gmTableObject*)GM_MOBJECT(&machine, shapes.m_value.m_ref);
    const gmVariable shapeValue = items->Get(0);
    auto* shape = (gmTableObject*)GM_MOBJECT(&machine, shapeValue.m_value.m_ref);
    shape->Set(&machine, "sensor", gmVariable(1));
    if (step().size() != 2 || savedBody->IsSleeping() ||
        !g_box2dProbe->bridge.fixture(bodyId, chassisFixtureId)->IsSensor()) {
        std::fprintf(stderr, "live sensor change did not wake the vehicle\n");
        return false;
    }
    all->Set(&machine, 1, gmVariable(GM_NULL, 0));
    machine.CollectGarbage(true);
    if (step().size() != 2 || g_box2dProbe->bridge.body(groundId) ||
        g_box2dProbe->bridge.body(bodyId) != savedBody) {
        std::fprintf(stderr, "retired ground was not removed without rebuilding the vehicle\n");
        return false;
    }
    main->Set(&machine, "wallEntity", gmVariable(GM_NULL, 0));
    all->Set(&machine, sensorSlot, gmVariable(GM_NULL, 0));
    if (step().size() != 2 || g_box2dProbe->bridge.body(wallId) ||
        g_box2dProbe->bridge.body(sensorId)) {
        std::fprintf(stderr, "retired screen wall or sensor remained in the Box2D world\n");
        return false;
    }
    retireJoints(&machine, nullptr, joint);
    if (step().size() != 2 || !g_box2dProbe || g_box2dProbe->bridge.body(bodyId) != savedBody ||
        g_box2dProbe->bridge.joint(jointId)) {
        std::fprintf(stderr, "Box2D world did not preserve bodies after the last joint retired\n");
        return false;
    }
    resetBox2DProbe(machine);
    joint->Set(&machine, "_retired", gmVariable(0));
    joint->Set(&machine, "_ready", gmVariable(1));
    joint->Set(&machine, "_a", gmVariable(chassis));
    joint->Set(&machine, "_b", gmVariable(wheel));
    auto* registry = jointRegistry(&machine);
    registry->Set(&machine, registry->Count(), gmVariable(joint));
    shape->Set(&machine, "sensor", gmVariable(0));
    for (auto* body : {chassis, wheel}) {
        for (const char* key : {"vx", "vy", "rotateVel"})
            body->Set(&machine, key, gmVariable(0.0f));
        body->Set(&machine, "_hostSleeping", gmVariable(1));
    }
    if (step().size() != 2 || !g_box2dProbe || !g_box2dProbe->bridge.body(bodyId)->IsSleeping()) {
        std::fprintf(stderr, "initially sleeping vehicle failed to enter the Box2D world\n");
        return false;
    }
    for (auto* body : {chassis, wheel}) {
        body->Set(&machine, "x", gmVariable(30.0f));
        body->Set(&machine, "ang", gmVariable(0.0f));
        body->Set(&machine, "vx", gmVariable(0.02f));
        body->Set(&machine, "vy", gmVariable(0.0f));
        body->Set(&machine, "rotateVel", gmVariable(0.0f));
        body->Set(&machine, "_hostSleeping", gmVariable(0));
        body->Set(&machine, "_hostPendingThrust", gmVariable(1.0f));
    }
    chassis->Set(&machine, "y", gmVariable(0.0f));
    wheel->Set(&machine, "y", gmVariable(2.0f));
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_physicsFlush),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr)) ||
        std::fabs(fieldFloat(chassis, &machine, "x", 0) - 30.0003f) > 0.00001f ||
        std::fabs(fieldFloat(chassis, &machine, "vx", 0) - 0.03f) > 0.00001f) {
        std::fprintf(stderr, "Box2D physics flush did not apply controls and integrate over 0.01 ms\n");
        return false;
    }
    auto* movingEntity = makeEntity(false);
    auto* movingBody = makeBody(movingEntity, -100, 0, 1, 101);
    movingEntity->Set(&machine, "mainpb", gmVariable(movingBody));
    movingBody->Set(&machine, "vx", gmVariable(0.06f));
    auto* targetEntity = makeEntity(false);
    auto* targetBody = makeBody(targetEntity, -98, 0, 1, 102);
    targetEntity->Set(&machine, "mainpb", gmVariable(targetBody));
    resetGeometryIndex();
    stepHostMotion(machine, 16.666666f);
    if (!g_box2dProbe || !g_box2dProbe->bridge.body(box2dIdentity(machine, movingBody)) ||
        !g_box2dProbe->bridge.body(box2dIdentity(machine, targetBody)) ||
        std::fabs(fieldFloat(movingBody, &machine, "x", 0) + 99.0f) > 0.0001f) {
        std::fprintf(stderr, "dynamic bodies were not integrated exactly once in the vehicle world\n");
        return false;
    }
    stepHostMotion(machine, 16.666666f);
    stepHostMotion(machine, 16.666666f);
    if (fieldFloat(targetBody, &machine, "vx", 0) < 0.01f ||
        fieldFloat(movingBody, &machine, "vx", 0) > 0.05f) {
        std::fprintf(stderr, "dynamic bodies did not exchange momentum in the vehicle world\n");
        return false;
    }
    movingBody->Set(&machine, "x", gmVariable(-120.0f));
    movingBody->Set(&machine, "vx", gmVariable(0.0f));
    targetBody->Set(&machine, "x", gmVariable(-98.0f));
    targetBody->Set(&machine, "vx", gmVariable(0.0f));
    bindMethod(&machine, targetBody, "applyForce", gm_bodyApplyForce);
    bindMethod(&machine, targetEntity, "onEntityCollidePreSolve", applyForceInPreSolve);
    auto* obstacleEntity = makeEntity(false);
    makeBody(obstacleEntity, -97.1f, 0, 0, 103);
    resetGeometryIndex();
    const gmVariable pendingForce = makeVec(&machine, -0.0005f, 0);
    if (failed(callMethod(machine, gmVariable(targetBody), "applyForce", &pendingForce, 1, nullptr)))
        return false;
    stepHostMotion(machine, 16.666666f);
    if (!forceCallbackCalls || !callbackSawUnacceleratedBody ||
        std::fabs(fieldFloat(targetBody, &machine, "vx", 0) + 0.025f) > 0.0001f) {
        std::fprintf(stderr, "queued or pre-solve force was not applied during the Box2D island step\n");
        return false;
    }
    targetEntity->Set(&machine, "onEntityCollidePreSolve", gmVariable(GM_NULL, 0));
    stepHostMotion(machine, 16.666666f);
    if (std::fabs(fieldFloat(targetBody, &machine, "vx", 0) + 0.025f) > 0.0001f) {
        std::fprintf(stderr, "pre-solve force was applied more than once\n");
        return false;
    }
    bindMethod(&machine, movingBody, "applyForce", gm_bodyApplyForce);
    const float inverseInertia = bodyInverseInertia(&machine, movingBody, true);
    const gmVariable offCenterForce[] = {
        pendingForce,
        makeVec(&machine, fieldFloat(movingBody, &machine, "x", 0),
                fieldFloat(movingBody, &machine, "y", 0) + 1)
    };
    if (inverseInertia <= 0 ||
        failed(callMethod(machine, gmVariable(movingBody), "applyForce", offCenterForce, 2, nullptr)))
        return false;
    stepHostMotion(machine, 16.666666f);
    if (std::fabs(fieldFloat(movingBody, &machine, "rotateVel", 0) -
                  0.0005f * 16.666666f * inverseInertia) > 0.0001f) {
        std::fprintf(stderr, "off-center force did not transfer its torque to Box2D\n");
        return false;
    }
    auto* queryEntity = makeEntity(false);
    auto* queryBody = makeBody(queryEntity, -140, 0, 1, 104);
    queryEntity->Set(&machine, "mainpb", gmVariable(queryBody));
    auto* nearEntity = makeEntity(false);
    auto* nearBody = makeBody(nearEntity, -138.99f, 0, 0, 105);
    shapeOf(nearBody)->Set(&machine, "sensor", gmVariable(1));
    bindMethod(&machine, queryEntity, "onEntityCollidePreSolve", countSensorBegin);
    bindMethod(&machine, nearEntity, "onEntityCollidePreSolve", countSensorBegin);
    for (auto* entity : {queryEntity, nearEntity}) {
        bindMethod(&machine, entity, "onEntityCollide", countPairCollide);
        bindMethod(&machine, entity, "onEntityTouch", countPairTouch);
        bindMethod(&machine, entity, "onEntitySeparate", countPairSeparate);
    }
    queryEntity->Set(&machine, "_testContactOther", gmVariable(nearEntity));
    nearEntity->Set(&machine, "_testContactOther", gmVariable(queryEntity));
    auto* queryPhysics = (gmTableObject*)GM_MOBJECT(&machine,
        queryEntity->Get(&machine, "PhysicsData").m_value.m_ref);
    queryEntity->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("Platformer_Player")));
    gmTableObject* previousPlayerPhysics = g_playerPhysics;
    g_playerPhysics = queryPhysics;
    resetGeometryIndex();
    stepHostMotion(machine, 16.666666f);
    if (fillShapeContacts(&machine, queryPhysics, nearEntity, nullptr) != 0 ||
        anyPhysicsCollision(&machine, queryPhysics)) {
        std::fprintf(stderr, "Box2D collision query returned an AABB-only proximity\n");
        return false;
    }
    unsetenv("SS_BOX2D_JOINTS");
    const int approximateContacts = fillShapeContacts(&machine, queryPhysics, nearEntity, nullptr);
    setenv("SS_BOX2D_JOINTS", "1", 1);
    if (!approximateContacts) {
        std::fprintf(stderr, "contact query fixture did not exercise the host proximity tolerance\n");
        return false;
    }
    nearBody->Set(&machine, "x", gmVariable(-139.2f));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    dispatchPlayerTouches(machine);
    if (sensorBeginCalls != 2 || !sensorBeginSawContact ||
        fieldFloat(queryEntity, &machine, "_testCollide", 0) != 1 ||
        fieldFloat(nearEntity, &machine, "_testCollide", 0) != 1 ||
        fieldFloat(queryEntity, &machine, "_testTouch", 0) != 0) {
        std::fprintf(stderr, "sensor begin did not invoke both callbacks with a live contact\n");
        return false;
    }
    stepHostMotion(machine, 16.666666f);
    dispatchPlayerTouches(machine);
    if (sensorBeginCalls != 2 || fieldFloat(queryEntity, &machine, "_testCollide", 0) != 2 ||
        fieldFloat(nearEntity, &machine, "_testCollide", 0) != 2) {
        std::fprintf(stderr, "same-frame physics step did not retain the entry frame\n");
        return false;
    }
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    dispatchPlayerTouches(machine);
    if (sensorBeginCalls != 2 || fieldFloat(queryEntity, &machine, "_testTouch", 0) != 1 ||
        fieldFloat(nearEntity, &machine, "_testTouch", 0) != 1 ||
        fieldFloat(queryEntity, &machine, "_testCollide", 0) != 2) {
        std::fprintf(stderr, "sensor begin callback repeated during persistent contact\n");
        return false;
    }
    auto* nearShapes = (gmTableObject*)GM_MOBJECT(&machine, nearBody->Get(&machine, "_hostShapes").m_value.m_ref);
    auto* secondSensor = machine.AllocTableObject();
    nearShapes->Set(&machine, 1, gmVariable(secondSensor));
    secondSensor->Set(&machine, "_hostBody", gmVariable(nearBody));
    secondSensor->Set(&machine, "_hostShapeID", gmVariable(108));
    secondSensor->Set(&machine, "r", gmVariable(0.2f));
    secondSensor->Set(&machine, "x", gmVariable(-0.2f));
    secondSensor->Set(&machine, "sensor", gmVariable(1));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (sensorBeginCalls != 4 || !sensorBeginSawContact ||
        fieldFloat(queryEntity, &machine, "_testCollide", 0) != 2 ||
        fieldFloat(queryEntity, &machine, "_testSeparate", 0) != 0) {
        std::fprintf(stderr, "a second fixture entry did not invoke both begin callbacks\n");
        return false;
    }
    nearShapes->Set(&machine, 1, gmVariable(GM_NULL, 0));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (sensorBeginCalls != 4 || fieldFloat(queryEntity, &machine, "_testSeparate", 0) != 0) {
        std::fprintf(stderr, "retiring a compound sensor repeated the surviving contact callback\n");
        return false;
    }
    const gmVariable nearArg(nearEntity);
    gmVariable info, shapeInfo, result;
    const gmVariable nearShapeID(105), index(0), badPoint(1);
    const gmVariable badPointArgs[] = {index, badPoint};
    if (!anyPhysicsCollision(&machine, queryPhysics) ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_getCollisionInfo),
                            gmVariable(queryPhysics), &nearArg, 1, &info)) ||
        failed(callMethod(machine, info, "getShapeCollisionInfo", &nearShapeID, 1, &shapeInfo)) ||
        failed(callMethod(machine, shapeInfo, "getNumContacts", &index, 1, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 1 ||
        failed(callMethod(machine, shapeInfo, "getContactNormal", &index, 1, &result)) ||
        result.m_type != GM_TABLE ||
        fieldFloat((gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref), &machine, "x", 0) > -0.99f ||
        failed(callMethod(machine, shapeInfo, "getContactPos", badPointArgs, 2, &result)) ||
        result.m_type != GM_TABLE ||
        fieldFloat((gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref), &machine, "x", 1) != 0) {
        std::fprintf(stderr, "Box2D sensor contact did not expose its native manifold\n");
        return false;
    }
    gmVariable iterator;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_collidingEntities),
                            gmVariable(queryPhysics), nullptr, 0, &iterator)) ||
        failed(callMethod(machine, iterator, "isValid", nullptr, 0, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 1 ||
        failed(callMethod(machine, iterator, "get", nullptr, 0, &result)) ||
        result.m_type != GM_TABLE || GM_MOBJECT(&machine, result.m_value.m_ref) != nearEntity ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        failed(callMethod(machine, iterator, "isValid", nullptr, 0, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 0) {
        std::fprintf(stderr, "player collision iterator did not use native sensor contacts\n");
        return false;
    }
    nearBody->Set(&machine, "x", gmVariable(-138.99f));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (fieldFloat(queryEntity, &machine, "_testSeparate", 0) != 1 ||
        fieldFloat(nearEntity, &machine, "_testSeparate", 0) != 1 ||
        fillShapeContacts(&machine, queryPhysics, nearEntity, nullptr) != 0 ||
        anyPhysicsCollision(&machine, queryPhysics) ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_collidingEntities),
                            gmVariable(queryPhysics), nullptr, 0, &iterator)) ||
        failed(callMethod(machine, iterator, "isValid", nullptr, 0, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 0) {
        std::fprintf(stderr, "ended Box2D contact remained in collision queries\n");
        return false;
    }
    nearBody->Set(&machine, "x", gmVariable(-139.2f));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (sensorBeginCalls != 6 || !sensorBeginSawContact ||
        fieldFloat(queryEntity, &machine, "_testCollide", 0) != 3 ||
        fieldFloat(nearEntity, &machine, "_testCollide", 0) != 3) {
        std::fprintf(stderr, "sensor contact re-entry did not invoke both begin callbacks\n");
        return false;
    }
    auto* nearPhysics = (gmTableObject*)GM_MOBJECT(&machine,
        nearEntity->Get(&machine, "PhysicsData").m_value.m_ref);
    auto* extraBody = makeBody(nearEntity, -500, 0, 0, 1001);
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    const auto extraBodyId = box2dIdentity(machine, extraBody);
    if (!g_box2dProbe->bridge.body(extraBodyId)) return false;
    reentrantRetirementPhysics = nearPhysics;
    reentrantRetirementAttempted = false;
    removePhysicsBodies(&machine, nearPhysics, 0);
    reentrantRetirementPhysics = nullptr;
    if (!reentrantRetirementAttempted || !separationQueriesCorrect ||
        fieldFloat(queryEntity, &machine, "_testSeparate", 0) != 2 ||
        fieldFloat(nearEntity, &machine, "_testSeparate", 0) != 2 ||
        g_box2dProbe->bridge.body(box2dIdentity(machine, nearBody)) ||
        fieldFloat(extraBody, &machine, "_hostRetired", 0) != 1 ||
        physicsBodyList(&machine, nearPhysics)->Count() != 0 ||
        !g_box2dProbe->bridge.body(extraBodyId)) {
        std::fprintf(stderr, "unlocked body removal did not immediately separate both entities safely\n");
        return false;
    }
    checkLiveSeparation = false;
    for (int i = 0; i < all->Count(); ++i)
        if (all->Get(i).m_type == GM_TABLE && GM_MOBJECT(&machine, all->Get(i).m_value.m_ref) == nearEntity)
            all->Set(&machine, i, gmVariable(GM_NULL, 0));
    queryEntity->Set(&machine, "_testContactOther", gmVariable(GM_NULL, 0));
    machine.CollectGarbage(true);
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (!separationQueriesCorrect || fieldFloat(queryEntity, &machine, "_testSeparate", 0) != 2 ||
        fieldFloat(nearEntity, &machine, "_testSeparate", 0) != 2 ||
        g_box2dProbe->bridge.body(extraBodyId)) {
        std::fprintf(stderr, "retiring the last fixture did not separate both entities\n");
        return false;
    }
    auto* ignoredEntity = makeEntity(false);
    auto* ignoredBody = makeBody(ignoredEntity, -139.2f, 0, 0, 109);
    shapeOf(ignoredBody)->Set(&machine, "sensor", gmVariable(1));
    bindMethod(&machine, ignoredEntity, "onEntityCollide", countPairCollide);
    bindMethod(&machine, ignoredEntity, "onEntityTouch", countPairTouch);
    bindMethod(&machine, ignoredEntity, "onEntitySeparate", countPairSeparate);
    machine.GetGlobals()->Set(&machine, "__ss_physicsIgnoreFrames", gmVariable(1));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (fieldFloat(ignoredEntity, &machine, "_testCollide", 0) != 0 ||
        fieldFloat(ignoredEntity, &machine, "_testTouch", 0) != 0) {
        std::fprintf(stderr, "ignored physics frame dispatched an entity pair event\n");
        return false;
    }
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (fieldFloat(ignoredEntity, &machine, "_testCollide", 0) != 0 ||
        fieldFloat(ignoredEntity, &machine, "_testTouch", 0) != 1) {
        std::fprintf(stderr, "contact created on an ignored frame did not resume as a touch\n");
        return false;
    }
    machine.GetGlobals()->Set(&machine, "__ss_physicsIgnoreFrames", gmVariable(1));
    ignoredBody->Set(&machine, "x", gmVariable(-138.99f));
    ++g_currentTick;
    stepHostMotion(machine, 16.666666f);
    if (fieldFloat(ignoredEntity, &machine, "_testSeparate", 0) != 1) {
        std::fprintf(stderr, "ignored physics frame suppressed inline separation\n");
        return false;
    }
    g_playerPhysics = previousPlayerPhysics;
    auto* boxEntity = makeEntity(false);
    auto* boxBody = makeBody(boxEntity, -160, 0, 1, 106);
    boxEntity->Set(&machine, "mainpb", gmVariable(boxBody));
    auto* otherBoxEntity = makeEntity(false);
    auto* otherBoxBody = makeBody(otherBoxEntity, -158.1f, 0, 0, 107);
    for (auto* box : {boxBody, otherBoxBody}) {
        auto* boxShape = shapeOf(box);
        boxShape->Set(&machine, "r", gmVariable(0.0f));
        boxShape->Set(&machine, "box", gmVariable(1));
        boxShape->Set(&machine, "w", gmVariable(2.0f));
        boxShape->Set(&machine, "h", gmVariable(2.0f));
    }
    shapeOf(otherBoxBody)->Set(&machine, "sensor", gmVariable(1));
    auto* boxPhysics = (gmTableObject*)GM_MOBJECT(&machine,
        boxEntity->Get(&machine, "PhysicsData").m_value.m_ref);
    resetGeometryIndex();
    stepHostMotion(machine, 16.666666f);
    const gmVariable boxOther(otherBoxEntity), boxShapeID(107);
    gmVariable point0, point1;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_getCollisionInfo),
                            gmVariable(boxPhysics), &boxOther, 1, &info)) ||
        failed(callMethod(machine, info, "getShapeCollisionInfo", &boxShapeID, 1, &shapeInfo)) ||
        failed(callMethod(machine, shapeInfo, "getNumContacts", &index, 1, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 2 ||
        failed(callMethod(machine, shapeInfo, "getNumContacts", &badPoint, 1, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 0 ||
        failed(callMethod(machine, shapeInfo, "getContactPos", &index, 1, &point0)) ||
        failed(callMethod(machine, shapeInfo, "getContactPos", badPointArgs, 2, &point1)) ||
        point0.m_type != GM_TABLE || point1.m_type != GM_TABLE ||
        std::fabs(fieldFloat((gmTableObject*)GM_MOBJECT(&machine, point0.m_value.m_ref), &machine, "y", 0) -
                  fieldFloat((gmTableObject*)GM_MOBJECT(&machine, point1.m_value.m_ref), &machine, "y", 0)) < 1.0f) {
        std::fprintf(stderr, "two-point Box2D manifold was not exposed to collision queries\n");
        return false;
    }
    joint->Set(&machine, "_hostLiveLower", gmVariable(2.0f));
    joint->Set(&machine, "_hostLiveUpper", gmVariable(-2.0f));
    movingBody->Set(&machine, "vx", gmVariable(0.0f));
    if (failed(callMethod(machine, gmVariable(movingBody), "applyForce", &pendingForce, 1, nullptr)))
        return false;
    stepHostMotion(machine, 16.666666f);
    if (g_box2dProbe ||
        std::fabs(fieldFloat(movingBody, &machine, "vx", 0) + 0.008333333f) > 0.0001f) {
        std::fprintf(stderr, "forces were lost when the Box2D snapshot fell back to the host\n");
        return false;
    }
    retireJoints(&machine, nullptr, joint);
    step();
    unsetenv("SS_BOX2D_JOINTS");
    resetGeometryIndex();
    return true;
}

int main() {
    gmMachine machine;
    if (!shapeDefinitionMaterials(machine)) {
        std::fprintf(stderr, "shape definition player friction reset or copy failed\n");
        return 1;
    }
    if (!bodyControlIntervals(machine)) {
        std::fprintf(stderr, "body controls did not use the correct physics-step interval\n");
        return 1;
    }
    if (!bodyBulletBinding(machine)) {
        std::fprintf(stderr, "body bullet getter or setter failed\n");
        return 1;
    }
    if (!removeBodyIdentity(machine)) return 1;
    if (!unjointedWorld(machine)) return 1;
    if (!relativeJointWorld(machine)) return 1;
    const gmVariable type(1);
    gmVariable joint;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_createJoint),
                            gmVariable(GM_NULL, 0), &type, 1, &joint)) || joint.m_type != GM_TABLE)
        return 1;
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, joint.m_value.m_ref);
    if (fieldFloat(table, &machine, "needsHighAccuracy", 0) != 0) return 1;
    const gmVariable disabled(0);
    if (failed(callMethod(machine, joint, "setIsNeedsHighAccuracy", &disabled, 1, nullptr)) ||
        fieldFloat(table, &machine, "needsHighAccuracy", 0) != 1) {
        std::fprintf(stderr, "native joint high-accuracy setter must set the flag even for zero\n");
        return 1;
    }
    return persistentVehicle(machine, table) ? 0 : 1;
}
