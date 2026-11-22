#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

bool objectIDRegistryContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("getEntity", gm_entityByID, "EntityManager");
    machine.RegisterLibraryFunction("getEntityFromUID", gm_entityByUID, "EntityManager");
    machine.RegisterLibraryFunction("isEntityIDValid", gm_entityIDValid, "EntityManager");
    machine.RegisterLibraryFunction("flush", gm_entityFlush, "EntityManager");
    machine.RegisterLibraryFunction("deleteAllEntities", gm_deleteAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("contractCollect", [](gmThread* thread) -> int {
        thread->GetMachine()->CollectGarbage(true);
        return GM_OK;
    });
    if (machine.ExecuteString(R"GM(
        global objectIDOK=1;
        global ObjectIDFixture=function(e) {
            contractCollect();
            global factoryID=e.getObjectID();
            if (factoryID!=e.objectID || ?EntityManager.getEntity(factoryID) ||
                EntityManager.isEntityIDValid(factoryID)) { objectIDOK=-1; }
            return {Entity=e};
        };
        global first=EntityManager.createEntity("ObjectIDFixture");
        global firstID=first.getObjectID();
        global second=EntityManager.createEntity("OtherObjectIDFixture");
        global secondID=second.getObjectID();
        if (firstID!=1 || secondID!=2 || EntityManager.getEntity(firstID)!=first._hostBehavior ||
            EntityManager.isEntityIDValid(firstID)) { objectIDOK=-2; }
        EntityManager.flush();
        if (!EntityManager.isEntityIDValid(firstID) ||
            !EntityManager.isEntityIDValid(1.75) || ?EntityManager.getEntity(1.0)) { objectIDOK=-3; }
        first.objectID=secondID;
        first._hostBehavior.objectID=99;
        if (first.getObjectID()!=firstID || first._hostBehavior.getObjectID()!=firstID ||
            EntityManager.getEntity(firstID)!=first._hostBehavior ||
            EntityManager.getEntity(secondID)!=second._hostBehavior || ?EntityManager.getEntity(99)) {
            objectIDOK=-4;
        }
        first.tagForDeletion();
        if (!EntityManager.isEntityIDValid(firstID) ||
            EntityManager.getEntity(firstID)!=first._hostBehavior) { objectIDOK=-5; }
        EntityManager.flush();
        if (EntityManager.isEntityIDValid(firstID) || ?EntityManager.getEntity(firstID) ||
            first.getObjectID()!=firstID) { objectIDOK=-6; }
        global __ss_nextObjectID=16777216;
        global large=EntityManager.createEntity("LargeObjectIDFixture");
        global adjacent=EntityManager.createEntity("AdjacentObjectIDFixture");
        if (EntityManager.getEntity(16777216)!=large._hostBehavior ||
            EntityManager.getEntity(16777217)!=adjacent._hostBehavior) { objectIDOK=-7; }
        adjacent.tagForDeletion();
        EntityManager.flush();
        if (!EntityManager.isEntityIDValid(16777216) ||
            EntityManager.isEntityIDValid(16777217) || ?EntityManager.getEntity(16777217)) {
            objectIDOK=-8;
        }
        EntityManager.deleteAllEntities();
        if (?EntityManager.getEntity(secondID) || ?EntityManager.getEntity(16777216)) { objectIDOK=-9; }
        global fresh=EntityManager.createEntity("RootedObjectIDFixture");
        global freshID=fresh.getObjectID();
        if (freshID!=16777218) { objectIDOK=-10; }
        EntityManager.flush();
        global fresh=null;
        global __ss_all={};
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    machine.CollectGarbage(true);
    if (machine.ExecuteString(R"GM(
        if (EntityManager.getEntity(freshID).getObjectID()!=freshID ||
            !EntityManager.isEntityIDValid(freshID)) { objectIDOK=-11; }
        EntityManager.getEntity(freshID).tagForDeletion();
        EntityManager.flush();
        if (EntityManager.isEntityIDValid(freshID) || ?EntityManager.getEntity(freshID)) { objectIDOK=-12; }
        global retained=EntityManager.createEntity("RetainedObjectIDFixture");
        global retainedID=retained.getObjectID();
        retained.setUIDData(700);
        global __ss_all={};
        EntityManager.deleteAllEntities();
        retained.setUIDData(701);
        if (!retained.isTaggedForDeletion() || ?EntityManager.getEntity(retainedID) ||
            ?EntityManager.getEntityFromUID(700) || ?EntityManager.getEntityFromUID(701)) {
            objectIDOK=-13;
        }
        global FailedObjectIDFixture=function(e) {
            e.setUIDData(990);
            global failedID=e.getObjectID();
            local invalid=null;
            invalid();
        };
        global failed=EntityManager.createEntity("FailedObjectIDFixture");
        if (?failed || ?EntityManager.getEntity(failedID) ||
            EntityManager.isEntityIDValid(failedID) || ?EntityManager.getEntityFromUID(990)) {
            objectIDOK=-14;
        }
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    const gmVariable result = machine.GetGlobals()->Get(&machine, "objectIDOK");
    if (result.m_type != GM_INT || result.m_value.m_int != 1) {
        std::fprintf(stderr, "entity object ID contract failed: %d\n",
            result.m_type == GM_INT ? result.m_value.m_int : -99);
        return false;
    }
    return true;
}

bool automaticEntityFlushContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("getEntity", gm_entityByID, "EntityManager");
    machine.RegisterLibraryFunction("isEntityIDValid", gm_entityIDValid, "EntityManager");
    machine.RegisterLibraryFunction("setEntityPerfCost", gm_setEntityPerfCost, "EntityManager");
    if (machine.ExecuteString(R"GM(
        global frameOK=1;
        global controller=EntityManager.createEntity("FrameController");
        global controllerID=controller.getObjectID();
        if (EntityManager.isEntityIDValid(controllerID) ||
            EntityManager.getEntity(controllerID)!=controller._hostBehavior) { frameOK=-1; }
    )GM") != 0) return false;
    machine.Execute(16);
    stepEntityManager(machine);
    if (machine.ExecuteString(R"GM(
        if (!EntityManager.isEntityIDValid(controllerID)) { frameOK=-2; }
        controller.setIsEnabled(false);
        if (controller.isEnabled() || controller._hostBehavior.isEnabled()) { frameOK=-10; }
        controller._hostBehavior.setIsEnabled(true);
        if (!controller.isEnabled() || !controller._hostBehavior.isEnabled()) { frameOK=-11; }
        global player={
            entityControllerEntityID=controllerID,
            controlled=true,
            update=function() {
                if (!EntityManager.isEntityIDValid(this.entityControllerEntityID)) {
                    this.controlled=false;
                }
            }
        };
        player.update();
        if (!player.controlled) { frameOK=-3; }
        controller.tagForDeletion();
        if (!EntityManager.isEntityIDValid(controllerID)) { frameOK=-4; }
    )GM") != 0) return false;
    machine.CollectGarbage(true);
    machine.Execute(16);
    stepEntityManager(machine);
    if (machine.ExecuteString(R"GM(
        player.update();
        if (player.controlled || EntityManager.isEntityIDValid(controllerID) ||
            ?EntityManager.getEntity(controllerID)) { frameOK=-5; }
        global next=EntityManager.createEntity("NextFrameController");
        global nextID=next.getObjectID();
        if (EntityManager.isEntityIDValid(nextID)) { frameOK=-6; }
    )GM") != 0) return false;
    stepEntityManager(machine);
    stepEntityManager(machine);
    if (machine.ExecuteString(R"GM(
        if (!EntityManager.isEntityIDValid(nextID) || tableCount(__ss_entityOrder)!=1) {
            frameOK=-7;
        }
        global costController=EntityManager.createEntity("CostController");
        if (EntityManager.isEntityIDValid(costController.getObjectID())) { frameOK=-8; }
        next.tagForDeletion();
        EntityManager.setEntityPerfCost("CostController", 5, 2);
        if (!EntityManager.isEntityIDValid(costController.getObjectID()) ||
            EntityManager.isEntityIDValid(nextID) || ?EntityManager.getEntity(nextID) ||
            tableCount(__ss_entityOrder)!=1) { frameOK=-9; }
    )GM") != 0) return false;
    return fieldFloat(machine.GetGlobals(), &machine, "frameOK", 0) == 1;
}

bool constructorEnumerationContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("getAllEntities", gm_getAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("getRandomEntity", gm_getRandomEntity, "EntityManager");
    machine.RegisterLibraryFunction("getNumEntities", gm_entityCount, "EntityManager");
    if (machine.ExecuteString(R"GM(
        global enumerationOK=1;
        global ReplaceFixture=function(e) {
            return {
                Entity=e,
                constructor=function() {
                    global enumerationOK;
                    local it=EntityManager.getAllEntities("ReplaceFixture");
                    if (EntityManager.getNumEntities()>1) { enumerationOK=-6; }
                    while (it.isValid()) {
                        if (it.get().Entity==this.Entity) { enumerationOK=-1; }
                        it.get().tagForDeletion();
                        it.goToNext();
                    }
                }
            };
        };
        global original=EntityManager.createEntity("ReplaceFixture");
        if (original.isTaggedForDeletion() || EntityManager.getAllEntities().isValid() ||
            ?EntityManager.getRandomEntity("ReplaceFixture")) { enumerationOK=-2; }
        if (EntityManager.getNumEntities()!=1 || EntityManager.getNumEntities(null)!=1 ||
            EntityManager.getNumEntities("ReplaceFixture")!=1 ||
            EntityManager.getNumEntities(original.getType())!=1 ||
            EntityManager.getNumEntities("MissingFixture")!=0) { enumerationOK=-7; }
    )GM") != 0) return false;
    stepEntityManager(machine);
    if (machine.ExecuteString(R"GM(
        global replacement=EntityManager.createEntity("ReplaceFixture");
        if (!original.isTaggedForDeletion() || replacement.isTaggedForDeletion() ||
            EntityManager.getAllEntities("ReplaceFixture").get()!=original._hostBehavior) {
            enumerationOK=-3;
        }
        if (EntityManager.getNumEntities()!=2 ||
            EntityManager.getNumEntities("ReplaceFixture")!=2) { enumerationOK=-8; }
    )GM") != 0) return false;
    stepEntityManager(machine);
    if (machine.ExecuteString(R"GM(
        local it=EntityManager.getAllEntities("ReplaceFixture");
        if (!it.isValid() || it.get()!=replacement._hostBehavior) { enumerationOK=-4; }
        it.goToNext();
        if (it.isValid() ||
            EntityManager.getRandomEntity("ReplaceFixture")!=replacement._hostBehavior) {
            enumerationOK=-5;
        }
        if (EntityManager.getNumEntities()!=1) { enumerationOK=-9; }
    )GM") != 0) return false;
    return fieldFloat(machine.GetGlobals(), &machine, "enumerationOK", 0) == 1;
}

bool orderedEntityContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("flush", gm_entityFlush, "EntityManager");
    machine.RegisterLibraryFunction("deleteAllEntities", gm_deleteAllEntities, "EntityManager");
    if (machine.ExecuteString(R"GM(
        global nested=0;
        global QueueFixture=function(e) {
            if (!nested) {
                global nested=1;
                global child=EntityManager.createEntity("QueueFixture");
            }
            return {Entity=e};
        };
        global parent=EntityManager.createEntity("QueueFixture");
    )GM") != 0) return false;
    const gmVariable parent = machine.GetGlobals()->Get(&machine, "parent");
    const gmVariable child = machine.GetGlobals()->Get(&machine, "child");
    for (const gmVariable& value : {parent, child}) {
        auto* shell = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        auto* behavior = behaviorForEntityShell(&machine, shell);
        auto* physics = machine.AllocTableObject();
        shell->Set(&machine, "PhysicsData", gmVariable(physics));
        behavior->Set(&machine, "PhysicsData", gmVariable(physics));
        physicsBodyList(&machine, physics)->Set(&machine, 0, makeBody(&machine));
    }
    gmVariable result;
    const gmVariable args[] = {gmVariable(machine.AllocStringObject("QueueFixture")), parent};
    auto nearest = [&]() {
        return !failed(callFunction(machine, machine.AllocFunctionObject(gm_aiFindClosestEntity),
            gmVariable(GM_NULL, 0), args, 2, &result));
    };
    auto is = [&](const gmVariable& value) {
        return result.m_type == GM_TABLE && result.m_value.m_ref ==
            gmVariable(behaviorForEntityShell(&machine,
                (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref))).m_value.m_ref;
    };
    if (!nearest() || result.m_type != GM_NULL ||
        machine.ExecuteString("EntityManager.flush(); EntityManager.flush();") != 0 ||
        !nearest() || !is(child)) return false;
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(machine.AllocTableObject()));
    machine.CollectGarbage(true);
    if (!nearest() || !is(child) ||
        machine.ExecuteString("child.tagForDeletion(); EntityManager.flush();") != 0 ||
        !nearest() || !is(parent) ||
        machine.ExecuteString("EntityManager.deleteAllEntities(); EntityManager.flush();") != 0)
        return false;
    const gmVariable point[] = {makeVec(&machine, 0, 0)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_aiFindClosestPlayer),
            gmVariable(GM_NULL, 0), point, 1, &result)) || result.m_type != GM_NULL) return false;
    return true;
}

bool uidRegistryContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("getEntityFromUID", gm_entityByUID, "EntityManager");
    machine.RegisterLibraryFunction("flush", gm_entityFlush, "EntityManager");
    machine.RegisterLibraryFunction("deleteAllEntities", gm_deleteAllEntities, "EntityManager");
    const char* script = R"GM(
        global uidOK = 1;
        global UIDFixture = function(e) {
            e.setUIDData(37);
            return { Entity=e, constructor=function() {
                this.foundDuringConstructor=EntityManager.getEntityFromUID(37)==this;
            } };
        };
        global first=EntityManager.createEntity("UIDFixture");
        if (!first._hostBehavior.foundDuringConstructor ||
            EntityManager.getEntityFromUID(37)!=first._hostBehavior) { uidOK = -1; }
        first._hostBehavior.configureData={uid=99};
        if (?EntityManager.getEntityFromUID(99) ||
            EntityManager.getEntityFromUID(37)!=first._hostBehavior) { uidOK = -2; }
        first._hostBehavior.setUIDData(41.75);
        if (EntityManager.getEntityFromUID(41)!=first._hostBehavior ||
            EntityManager.getEntityFromUID(37)!=first._hostBehavior) { uidOK = -3; }
        global second=EntityManager.createEntity("UIDFixture");
        if (EntityManager.getEntityFromUID(37)!=second._hostBehavior) { uidOK = -4; }
        first.setUIDData(37);
        if (EntityManager.getEntityFromUID(37)!=first._hostBehavior) { uidOK = -5; }
        EntityManager.flush();
        if (EntityManager.getEntityFromUID(37)!=first._hostBehavior ||
            EntityManager.getEntityFromUID(41)!=first._hostBehavior) { uidOK = -6; }
        second.setUIDData(16777217);
        first.setUIDData(16777216);
        if (EntityManager.getEntityFromUID(16777216)!=first._hostBehavior ||
            EntityManager.getEntityFromUID(16777217)!=second._hostBehavior) { uidOK = -7; }
        first.setUIDData(-7);
        if (EntityManager.getEntityFromUID(-7)!=first._hostBehavior) { uidOK = -8; }
        // 0x1c6ad4 reads a non-float payload without a type check: null stores ID 0.
        global nullUID=EntityManager.createEntity("OtherUIDFixture");
        nullUID.setUIDData(null);
        if (EntityManager.getEntityFromUID(0)!=nullUID._hostBehavior) { uidOK = -16; }
        second.tagForDeletion();
        if (EntityManager.getEntityFromUID(16777217)!=second._hostBehavior) { uidOK = -9; }
        EntityManager.flush();
        if (?EntityManager.getEntityFromUID(16777217)) { uidOK = -15; }
        second.setUIDData(20);
        if (?EntityManager.getEntityFromUID(20) ||
            EntityManager.getEntityFromUID(-7)!=first._hostBehavior) { uidOK = -10; }
        global third=EntityManager.createEntity("OtherUIDFixture");
        third.setUIDData(-7);
        first.tagForDeletion();
        EntityManager.flush();
        if (?EntityManager.getEntityFromUID(-7) || ?EntityManager.getEntityFromUID(37) ||
            ?EntityManager.getEntityFromUID(41) || ?EntityManager.getEntityFromUID(16777216)) { uidOK = -11; }
        third.setUIDData(50);
        global __ss_active={player=third._hostBehavior};
        EntityManager.deleteAllEntities();
        EntityManager.flush();
        third.setUIDData(51);
        if (?EntityManager.getEntityFromUID(50) || ?EntityManager.getEntityFromUID(51) ||
            tableCount(__ss_all)!=0) { uidOK = -12; }
        global fresh=EntityManager.createEntity("OtherUIDFixture");
        fresh.setUIDData(50);
        if (EntityManager.getEntityFromUID(50)!=fresh._hostBehavior) { uidOK = -13; }
        global freshID=fresh.getObjectID();
        global fresh=null;
        global __ss_all={};
    )GM";
    if (machine.ExecuteString(script) != 0) {
        dumpLog(machine);
        return false;
    }
    machine.CollectGarbage(true);
    if (machine.ExecuteString(R"GM(
        if (EntityManager.getEntityFromUID(50).getObjectID()!=freshID) { uidOK = -14; }
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    const gmVariable result = machine.GetGlobals()->Get(&machine, "uidOK");
    if (result.m_type != GM_INT || result.m_value.m_int != 1) {
        std::fprintf(stderr, "entity UID registry contract failed: %d\n",
            result.m_type == GM_INT ? result.m_value.m_int : -99);
        return false;
    }
    return true;
}

bool callbackBridgeContract() {
    gmMachine machine;
    machine.RegisterTypeOperator(GM_TABLE, O_GETDOT, nullptr, opTableGetDot);
    machine.RegisterTypeOperator(GM_TABLE, O_SETDOT, nullptr, opTableSetDot);
    machine.RegisterTypeOperator(GM_TABLE, O_GETIND, nullptr, opTableGetInd);
    machine.RegisterTypeOperator(GM_TABLE, O_SETIND, nullptr, opTableSetInd);
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    if (machine.ExecuteString(R"GM(
        global callbackOK=1;
        global CallbackFixture=function(e) {
            return {
                Entity=e,
                calls=0,
                update=function() { this.calls+=1; },
                onMusicTrigger=function() { this.calls+=10; },
                configure=function() { this.calls+=100; },
            };
        };
        global shell=EntityManager.createEntity("CallbackFixture");
        shell.previewUpdate=shell.update;
        shell.previewMusic=shell.onMusicTrigger;
        shell.savedConfigure=shell.configure;
        shell.update=null;
        shell.onMusicTrigger=null;
        shell.configure=null;
        if (?shell.update || ?shell._hostBehavior.update ||
            ?shell.onMusicTrigger || ?shell._hostBehavior.onMusicTrigger ||
            ?shell.configure || ?shell._hostBehavior.configure) { callbackOK=-1; }
        shell.previewUpdate();
        shell.previewMusic();
        shell.savedConfigure();
        if (shell._hostBehavior.calls!=111) { callbackOK=-2; }
        shell["onMusicTrigger"]=function() { this.calls+=1000; };
        shell._hostBehavior.onMusicTrigger();
        shell["onMusicTrigger"]();
        if (shell._hostBehavior.calls!=2111) { callbackOK=-3; }
        shell._hostBehavior.onMusicTrigger=null;
        if (?shell.onMusicTrigger) { callbackOK=-4; }
        shell._hostBehavior.update=shell.previewUpdate;
        shell.update();
        shell._hostBehavior.update=null;
        if (?shell.update) { callbackOK=-5; }
        global unconfigured=EntityManager.createEntity("CallbackFixture");
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    const gmVariable unconfigured = machine.GetGlobals()->Get(&machine, "unconfigured");
    auto* behavior = behaviorForEntityShell(&machine,
        (gmTableObject*)GM_MOBJECT(&machine, unconfigured.m_value.m_ref));
    ensureEntityConfigured(machine, behavior);
    ensureEntityInited(machine, behavior);
    if (machine.ExecuteString(R"GM(
        if (unconfigured.calls!=0 || unconfigured.isEnabled()) { callbackOK=-6; }
        unconfigured.configure();
        if (unconfigured.calls!=100) { callbackOK=-7; }
        unconfigured.setIsEnabled(1);
        if (!unconfigured.isEnabled()) { callbackOK=-8; }
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    const gmVariable result = machine.GetGlobals()->Get(&machine, "callbackOK");
    if (result.m_type != GM_INT || result.m_value.m_int != 1) {
        std::fprintf(stderr, "entity callback bridge contract failed: %d\n",
                     result.m_type == GM_INT ? result.m_value.m_int : -99);
        return false;
    }
    return true;
}

bool destructorContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("flush", gm_entityFlush, "EntityManager");
    machine.RegisterLibraryFunction("deleteAllEntities", gm_deleteAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("collectDuringDestruction", [](gmThread* thread) -> int {
        thread->GetMachine()->CollectGarbage(true);
        return GM_OK;
    });
    if (machine.ExecuteString(R"GM(
        global destructorOK=1;
        global destructions=0;
        global callbacks={};
        global DestructorFixture=function(e) {
            return {
                Entity=e,
                constructor=function() { callbacks[this.Entity.getObjectID()]=this; },
                destructor=function() {
                    global destructions;
                    destructions+=1;
                    callbacks[this.Entity.getObjectID()]=null;
                    if (?this.child) { this.child.tagForDeletion(); }
                    if (this.replaceRegistry) {
                        global __ss_all={};
                        collectDuringDestruction();
                    }
                },
            };
        };
        global parent=EntityManager.createEntity("DestructorFixture");
        global child=EntityManager.createEntity("DestructorFixture");
        parent._hostBehavior.child=child;
        parent._hostBehavior.replaceRegistry=1;
        EntityManager.flush();
        parent.tagForDeletion();
        parent.tagForDeletion();
        if (destructions!=0 || tableCount(callbacks)!=2) { destructorOK=-1; }
        EntityManager.flush();
        if (destructions!=2 || tableCount(callbacks)!=0) { destructorOK=-2; }
        EntityManager.flush();
        if (destructions!=2) { destructorOK=-3; }
        global pending=EntityManager.createEntity("DestructorFixture");
        EntityManager.deleteAllEntities();
        EntityManager.flush();
        EntityManager.deleteAllEntities();
        if (destructions!=3 || tableCount(callbacks)!=0) { destructorOK=-4; }
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    const gmVariable result = machine.GetGlobals()->Get(&machine, "destructorOK");
    if (result.m_type != GM_INT || result.m_value.m_int != 1) {
        const auto callbacks = machine.GetGlobals()->Get(&machine, "callbacks");
        std::fprintf(stderr, "entity destructor contract failed: %d destructions=%g callbacks=%d\n",
                     result.m_type == GM_INT ? result.m_value.m_int : -99,
                     fieldFloat(machine.GetGlobals(), &machine, "destructions", 0),
                     callbacks.m_type == GM_TABLE ?
                         ((gmTableObject*)GM_MOBJECT(&machine, callbacks.m_value.m_ref))->Count() : -1);
        return false;
    }
    return true;
}

int main() {
    if (!callbackBridgeContract()) return 1;
    if (!destructorContract()) return 1;
    if (!automaticEntityFlushContract()) {
        std::fprintf(stderr, "automatic entity flush contract failed\n");
        return 1;
    }
    if (!constructorEnumerationContract()) {
        std::fprintf(stderr, "constructor enumeration contract failed\n");
        return 1;
    }
    if (!objectIDRegistryContract()) return 1;
    if (!orderedEntityContract()) {
        std::fprintf(stderr, "entity queue ordering contract failed\n");
        return 1;
    }
    if (!uidRegistryContract()) return 1;
    gmMachine machine;
    machine.RegisterLibraryFunction("setEntityPerfCost", gm_setEntityPerfCost, "EntityManager");
    machine.RegisterLibraryFunction("getEntityPerfCost", gm_getEntityPerfCost, "EntityManager");
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("createEntityAsPlayer", gm_createEntityAsPlayer, "EntityManager");
    machine.RegisterLibraryFunction("getAllPlayerEntities", gm_getAllPlayers, "EntityManager");
    machine.RegisterLibraryFunction("getAllPlayerEntitiesRandomly", gm_getAllPlayersRandomly, "EntityManager");
    machine.RegisterLibraryFunction("getRandomPlayer", gm_getRandomPlayer, "EntityManager");
    machine.RegisterLibraryFunction("getRandomEntity", gm_getRandomEntity, "EntityManager");
    machine.RegisterLibraryFunction("getRandomReal", gm_randReal, "GameSystem");
    machine.RegisterLibraryFunction("getNumPlayers", gm_playerCount, "EntityManager");
    machine.RegisterLibraryFunction("deleteAllEntities", gm_deleteAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("flush", gm_entityFlush, "EntityManager");
    const char* script = R"GM(
        global ok = 1;
        local empty = EntityManager.getEntityPerfCost("missing");
        if (empty.cost != 0 || empty.firstInstCost != 0 || empty.additionalInstCost != 0) { ok = 0; }
        EntityManager.setEntityPerfCost("A", 12, 3);
        EntityManager.setEntityPerfCost("B", 8);
        local a = EntityManager.getEntityPerfCost("A");
        local b = EntityManager.getEntityPerfCost("B");
        if (a.cost != 12 || a.firstInstCost != 12 || a.additionalInstCost != 3) { ok = 0; }
        if (b.cost != 8 || b.firstInstCost != 8 || b.additionalInstCost != 8) { ok = 0; }
        a.cost = 99;
        if (EntityManager.getEntityPerfCost("A").cost != 12) { ok = 0; }
        EntityManager.setEntityPerfCost("A", -5, 0);
        a = EntityManager.getEntityPerfCost("A");
        if (a.cost != -5 || a.firstInstCost != -5 || a.additionalInstCost != -5) { ok = 0; }
        if (EntityManager.getEntityPerfCost("B").cost != 8) { ok = 0; }
        global Fixture_Player = function(e) {
            return { Entity=e, constructor=function() {
                this.constructorPlayer=this.Entity.isPlayer() && this.isPlayer();
                this.constructorTable=this.Entity.getTable()==this;
            } };
        };
        if (EntityManager.getNumPlayers() != 0 || ?EntityManager.getRandomPlayer()) { ok = -1; }
        local ordinary=EntityManager.createEntity("Fixture_Player");
        local first=EntityManager.createEntityAsPlayer("Fixture_Player");
        local second=EntityManager.createEntityAsPlayer("OtherType");
        if (ordinary.isPlayer()) { ok = -20; }
        if (ordinary._hostBehavior.isPlayer()) { ok = -21; }
        if (!first.isPlayer()) { ok = -22; }
        if (!first._hostBehavior.isPlayer()) { ok = -23; }
        if (!first._hostBehavior.constructorPlayer) { ok = -24; }
        if (!first._hostBehavior.constructorTable ||
            first.getTable()!=first._hostBehavior ||
            first._hostBehavior.getTable()!=first._hostBehavior) { ok = -27; }
        if (!second.isPlayer()) { ok = -25; }
        if (EntityManager.getNumPlayers() != 0) { ok = -28; }
        EntityManager.flush();
        if (EntityManager.getNumPlayers() != 2) { ok = -26; }
        local iter=EntityManager.getAllPlayerEntities();
        if (!iter.isValid() || iter.get()!=first._hostBehavior) { ok = -3; }
        iter.goToNext();
        if (!iter.isValid() || iter.get()!=second._hostBehavior) { ok = -4; }
        iter.goToNext();
        if (iter.isValid()) { ok = -5; }
        iter.reset();
        if (!iter.isValid() || iter.get()!=first._hostBehavior) { ok = -6; }
        local random=EntityManager.getAllPlayerEntitiesRandomly();
        if (!random.isValid() || random.get()!=first._hostBehavior) { ok = -10; }
        local seenFirst=0;
        local seenSecond=0;
        while (random.isValid()) {
            local item=random.get();
            if (item==first._hostBehavior) { seenFirst+=1; }
            if (item==second._hostBehavior) { seenSecond+=1; }
            random.goToNext();
        }
        if (seenFirst!=1 || seenSecond!=1) { ok = -7; }
        local pick=EntityManager.getRandomPlayer();
        if (pick!=second._hostBehavior) { ok = -8; }
        if (EntityManager.getRandomEntity("Fixture_Player")!=first._hostBehavior) { ok = -11; }
        EntityManager.deleteAllEntities();
        if (EntityManager.getNumPlayers()!=0 || EntityManager.getAllPlayerEntities().isValid()) { ok = -9; }
    )GM";
    g_gameRandom.seed(1);
    if (machine.ExecuteString(script) != 0) {
        dumpLog(machine);
        return 1;
    }
    gmVariable result = machine.GetGlobals()->Get(&machine, "ok");
    if (result.m_type != GM_INT || result.m_value.m_int != 1) {
        std::fprintf(stderr, "entity manager contract failed: %d\n",
                     result.m_type == GM_INT ? result.m_value.m_int : -99);
        return 1;
    }
    if (g_gameRandom() != 491263u) return 1;
    g_gameRandom.seed(1);
    if (machine.ExecuteString(R"GM(
        global single=EntityManager.createEntityAsPlayer("Fixture_Player");
        EntityManager.flush();
        if (EntityManager.getRandomPlayer()!=single._hostBehavior) { ok = -12; }
        local it=EntityManager.getAllPlayerEntitiesRandomly();
        if (!it.isValid() || it.get()!=single._hostBehavior) { ok = -13; }
        if (EntityManager.getRandomEntity("Fixture_Player")!=single._hostBehavior) { ok = -18; }
        if (EntityManager.getRandomEntity(single.getType())!=single._hostBehavior ||
            ?EntityManager.getRandomEntity(-1)) { ok = -19; }
    )GM") != 0 || machine.GetGlobals()->Get(&machine, "ok").m_value.m_int != 1 ||
        g_gameRandom() != 491263u) return 1;
    if (machine.ExecuteString(R"GM(
        global middle=EntityManager.createEntityAsPlayer("Fixture_Player");
        global last=EntityManager.createEntityAsPlayer("Fixture_Player");
        EntityManager.flush();
    )GM") != 0) return 1;
    g_gameRandom.seed(1);
    if (machine.ExecuteString(R"GM(
        local it=EntityManager.getAllPlayerEntitiesRandomly();
        if (it.get()!=single._hostBehavior) { ok = -14; }
        it.goToNext();
        if (it.get()!=last._hostBehavior) { ok = -15; }
        it.goToNext();
        if (it.get()!=middle._hostBehavior) { ok = -16; }
        it.goToNext();
        if (it.isValid()) { ok = -17; }
        global followingRandom=GameSystem.getRandomReal();
    )GM") != 0 || machine.GetGlobals()->Get(&machine, "ok").m_value.m_int != 1)
        return 1;
    const gmVariable following = machine.GetGlobals()->Get(&machine, "followingRandom");
    if (following.m_type != GM_FLOAT ||
        following.m_value.m_float != static_cast<float>(uint32_t(4005303368u)) * 0x1p-32f)
        return 1;
    return 0;
}
