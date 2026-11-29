#include "../src/box2d_world_bridge.hpp"

#include <cstdio>

static bool expect(bool condition, const char* message) {
    if (!condition) std::fprintf(stderr, "%s\n", message);
    return condition;
}

static void capture(Box2DWorldBridge::Body& spec, b2Body* body) {
    spec.x = body->GetPosition().x;
    spec.y = body->GetPosition().y;
    spec.angle = body->GetAngle();
    spec.vx = body->GetLinearVelocity().x;
    spec.vy = body->GetLinearVelocity().y;
    spec.omega = body->GetAngularVelocity();
    spec.sleeping = body->IsSleeping();
}

int main() {
    using Bridge = Box2DWorldBridge;
    Bridge bridge;
    Bridge::Fixture circle;
    circle.id = 1;
    circle.radius = 1;
    Bridge::Body fixed;
    fixed.id = 1;
    fixed.fixtures.push_back(circle);
    Bridge::Body moving;
    moving.id = 2;
    moving.x = 1.5f;
    moving.mass = 1;
    moving.inertia = 1;
    moving.fixtures.push_back(circle);
    std::vector<Bridge::Body> bodies{fixed, moving};
    std::vector<Bridge::Joint> joints;
    if (!expect(bridge.sync(bodies, joints), "initial synchronization failed")) return 1;
    b2Body* body = bridge.body(2);
    b2Fixture* fixture = bridge.fixture(2, 1);
    bodies[1].bullet = true;
    if (!expect(bridge.sync(bodies, joints) && bridge.body(2) == body && body->IsBullet(),
                "bullet mode must update the existing body")) return 1;
    bodies[1].bullet = false;
    if (!expect(bridge.sync(bodies, joints) && !body->IsBullet(),
                "bullet mode must be reversible")) return 1;
    bridge.world().Step(1, 2, 2);
    bridge.world().Step(1, 2, 2);
    b2Contact* contact = bridge.world().GetContactList();
    if (!expect(contact && contact->IsTouching(), "expected initial contact")) return 1;
    body->SetLinearVelocity(b2Vec2(-0.02f, 0));
    bridge.world().Step(1, 2, 2);
    if (!expect(contact->GetManifold()->m_pointCount > 0 &&
                contact->GetManifold()->m_points[0].m_normalImpulse > 0,
                "expected a cached collision impulse")) return 1;
    const float impulse = contact->GetManifold()->m_points[0].m_normalImpulse;
    capture(bodies[1], body);
    if (!expect(bridge.sync(bodies, joints) && bridge.body(2) == body &&
                bridge.fixture(2, 1) == fixture && bridge.world().GetContactList() == contact &&
                contact->GetManifold()->m_points[0].m_normalImpulse == impulse,
                "unchanged contacts and cached impulses must persist")) return 1;

    bodies[0].fixtures[0].sensor = true;
    bodies[1].fixtures[0].sensor = true;
    if (!expect(bridge.sync(bodies, joints) && !contact->IsSolid(), "sensor enable failed")) return 1;
    bodies[0].fixtures[0].sensor = false;
    if (!expect(bridge.sync(bodies, joints) && !contact->IsSolid(),
                "a contact remains a sensor while either fixture is a sensor")) return 1;
    bodies[1].fixtures[0].sensor = false;
    if (!expect(bridge.sync(bodies, joints) && contact->IsSolid(), "sensor disable failed")) return 1;
    body->PutToSleep();
    capture(bodies[1], body);
    bodies[1].fixtures[0].sensor = true;
    if (!expect(bridge.sync(bodies, joints) && !body->IsSleeping(),
                "changing sensor state must wake the owning body")) return 1;
    bodies[1].sleeping = false;
    bodies[1].fixtures[0].sensor = false;
    bodies[1].fixtures[0].mask = 0;
    if (!expect(bridge.sync(bodies, joints), "filter synchronization failed")) return 1;
    bridge.world().Step(1, 2, 2);
    if (!expect(!bridge.world().GetContactList(), "changed filter must retire contact")) return 1;

    Bridge::Body third;
    third.id = 3;
    third.x = 4;
    third.mass = 1;
    third.inertia = 1;
    third.fixtures.push_back(circle);
    bodies.push_back(third);
    Bridge::Joint joint;
    joint.id = 1;
    joint.a = 2;
    joint.b = 3;
    joint.ax = 1;
    joint.bx = -1;
    joints.push_back(joint);
    capture(bodies[1], body);
    if (!expect(bridge.sync(bodies, joints), "joint creation failed")) return 1;
    b2Joint* originalJoint = bridge.joint(1);
    joints[0].limit = true;
    joints[0].lower = -1;
    joints[0].upper = 1;
    joints[0].highAccuracy = true;
    joints[0].collideConnected = true;
    if (!expect(bridge.sync(bodies, joints) && bridge.joint(1) == originalJoint &&
                static_cast<b2RevoluteJoint*>(originalJoint)->IsLimitEnabled() &&
                static_cast<b2RevoluteJoint*>(originalJoint)->GetLowerLimit() == -1 &&
                static_cast<b2RevoluteJoint*>(originalJoint)->GetUpperLimit() == 1 &&
                originalJoint->GetCollideConnected(),
                "live joint limits must update without replacing the joint")) return 1;
    const auto changedJoint = joints;
    joints.clear();
    if (!expect(bridge.sync(bodies, joints) && !bridge.joint(1), "joint retirement failed")) return 1;
    joints = changedJoint;
    if (!expect(bridge.sync(bodies, joints) && bridge.joint(1) &&
                static_cast<b2RevoluteJoint*>(bridge.joint(1))->IsLimitEnabled(),
                "recreated joints must use the current definition")) return 1;
    originalJoint = bridge.joint(1);

    auto invalid = bodies;
    invalid[1].fixtures[0].vertices = {{0, 0}, {2, 0}, {1, 0.5f}, {2, 2}, {0, 2}};
    if (!expect(!bridge.sync(invalid, joints) && bridge.body(2) == body && bridge.joint(1) == originalJoint,
                "unsupported geometry must not partially mutate the world")) return 1;
    invalid = bodies;
    invalid[1].inertia = -1;
    if (!expect(!bridge.sync(invalid, joints) && bridge.body(2) == body && bridge.joint(1) == originalJoint,
                "invalid mass data must not partially mutate the world")) return 1;
    joints.clear();
    bodies.erase(bodies.begin() + 2);
    if (!expect(bridge.sync(bodies, joints) && !bridge.body(3) && !bridge.joint(1),
                "removed bodies and joints must retire")) return 1;

    bodies[1].x = 10;
    bodies[1].y = 0;
    bodies[1].vx = bodies[1].vy = bodies[1].omega = 0;
    if (!expect(bridge.sync(bodies, joints), "sleep setup failed")) return 1;
    for (int i = 0; i < 10; ++i) {
        bridge.world().Step(16.666666f, 2, 2);
        capture(bodies[1], body);
        if (!expect(bridge.sync(bodies, joints), "sleep synchronization failed")) return 1;
    }
    if (!expect(body->IsSleeping(), "unchanged sync must preserve accumulated sleep time")) return 1;
    body->SetLinearVelocity(b2Vec2(0.01f, 0));
    capture(bodies[1], body);
    if (!expect(bridge.sync(bodies, joints) && body->IsSleeping() &&
                body->GetLinearVelocity().x == 0.01f,
                "sleeping bodies may have velocity assigned without being awakened")) return 1;
    const float sleepingX = body->GetPosition().x;
    bridge.world().Step(16.666666f, 2, 2);
    if (!expect(body->IsSleeping() && body->GetPosition().x == sleepingX,
                "a sleeping body must not integrate velocity until awakened")) return 1;
    bodies[1].sleeping = false;
    bodies[1].vx = 0.01f;
    if (!expect(bridge.sync(bodies, joints) && !body->IsSleeping() &&
                body->GetLinearVelocity().x == 0.01f, "explicit wake and velocity failed")) return 1;
    Bridge::Joint pin;
    pin.id = 2;
    pin.a = 2;
    pin.type = Bridge::Joint::Type::Pin;
    pin.ax = 0;
    pin.ay = 0;
    pin.bx = body->GetPosition().x;
    pin.by = body->GetPosition().y;
    pin.limit = true;
    pin.lower = pin.upper = 0;
    joints.push_back(pin);
    if (!expect(bridge.sync(bodies, joints) && bridge.joint(pin.id),
                "world pin joint creation failed")) return 1;
    body->SetLinearVelocity(b2Vec2(0.01f, 0));
    body->SetAngularVelocity(0.1f);
    bridge.world().Step(16.666666f, 2, 2);
    if (!expect(std::fabs(body->GetPosition().x - pin.bx) < 0.0001f &&
                std::fabs(body->GetPosition().y - pin.by) < 0.0001f &&
                std::fabs(body->GetAngle()) < 0.0001f,
                "world pin must preserve its anchor and enabled angular limit")) return 1;
    body->SetUserData(body);
    fixture->SetUserData(fixture);
    bridge.clearUserData();
    if (!expect(!body->GetUserData() && !fixture->GetUserData(), "transient user data was retained")) return 1;
    {
        struct Listener : b2ContactListener {
            int ended = 0;
            void EndContact(b2Contact*) override { ++ended; }
        } listener;
        Bridge scoped;
        std::vector<Bridge::Body> overlapping{fixed, moving};
        if (!expect(scoped.sync(overlapping, {}), "listener test setup failed")) return 1;
        scoped.world().Step(1, 2, 2);
        scoped.world().Step(1, 2, 2);
        if (!expect(scoped.world().GetContactList(), "listener test requires a contact")) return 1;
        scoped.setContactListener(&listener);
        scoped.clearUserData();
        overlapping.pop_back();
        if (!expect(scoped.sync(overlapping, {}) && listener.ended == 0,
                    "cleared callback listeners must not receive retirement events")) return 1;
    }
    {
        Bridge tracked;
        Bridge::Fixture left;
        left.id = 10;
        left.radius = 0.7f;
        left.x = -0.5f;
        left.sensor = true;
        Bridge::Fixture right = left;
        right.id = 11;
        right.x = 0.5f;
        Bridge::Body ground;
        ground.id = 10;
        ground.entity = 100;
        ground.fixtures = {left, right};
        Bridge::Body dynamic;
        dynamic.id = 20;
        dynamic.entity = 200;
        dynamic.mass = dynamic.inertia = 1;
        Bridge::Fixture player;
        player.id = 10;
        player.radius = 0.8f;
        dynamic.fixtures = {player};
        std::vector<Bridge::Body> scene{ground, dynamic};
        struct Listener : b2ContactListener {
            explicit Listener(Bridge& bridge) : bridge(bridge) {}
            void BeginContact(b2Contact* contact) override {
                ++began;
                valid &= bridge.contacts().contains(contact);
            }
            void EndContact(b2Contact* contact) override {
                ++ended;
                valid &= !bridge.contacts().contains(contact);
            }
            Bridge& bridge;
            int began = 0, ended = 0;
            bool valid = true;
        } listener(tracked);
        tracked.setContactListener(&listener);
        tracked.setFrame(17);
        if (!expect(tracked.sync(scene, {}), "compound contact setup failed")) return 1;
        tracked.world().Step(1, 2, 2);
        if (!expect(listener.valid && listener.began == 2 && tracked.contacts().size() == 2,
                    "compound sensor contacts must be tracked before begin callbacks")) return 1;
        const auto key = std::pair<Bridge::Id, Bridge::Id>{100, 200};
        if (!expect(tracked.entityPairs().size() == 1 &&
                    tracked.entityPairs().at(key).contactCount == 2 &&
                    tracked.entityPairs().at(key).beganFrame == 17,
                    "compound contacts must share the original entity-pair frame")) return 1;
        std::unordered_set<Bridge::Id> fixedFixtures;
        for (const auto& [contact, record] : tracked.contacts()) {
            if (!expect(contact->IsTouching() &&
                        ((record.a.body == 10 && record.b.body == 20 && record.b.fixture == 10) ||
                         (record.b.body == 10 && record.a.body == 20 && record.a.fixture == 10)),
                        "contact identity must distinguish bodies with equal fixture IDs")) return 1;
            fixedFixtures.insert(record.a.body == 10 ? record.a.fixture : record.b.fixture);
        }
        if (!expect(fixedFixtures == std::unordered_set<Bridge::Id>{10, 11},
                    "compound contact identities were lost")) return 1;
        scene[0].fixtures.erase(scene[0].fixtures.begin());
        tracked.setFrame(18);
        if (!expect(tracked.sync(scene, {}) && listener.valid && listener.ended == 1 &&
                    tracked.contacts().size() == 1 && tracked.entityPairs().at(key).contactCount == 1 &&
                    tracked.entityPairs().at(key).beganFrame == 17,
                    "fixture retirement must remove only its contact before end callbacks")) return 1;
        scene[0].fixtures.push_back(left);
        if (!expect(tracked.sync(scene, {}), "compound fixture recreation failed")) return 1;
        tracked.world().Step(1, 2, 2);
        if (!expect(listener.began == 3 && tracked.contacts().size() == 2 &&
                    tracked.entityPairs().at(key).contactCount == 2 &&
                    tracked.entityPairs().at(key).beganFrame == 17,
                    "recreated fixture must enter the contact map")) return 1;
        tracked.clearUserData();
        scene.erase(scene.begin());
        if (!expect(tracked.sync(scene, {}) && tracked.contacts().empty() &&
                    tracked.entityPairs().empty() && listener.ended == 1,
                    "body retirement must clear tracked contacts without retaining callbacks")) return 1;
        scene.insert(scene.begin(), ground);
        tracked.setFrame(19);
        if (!expect(tracked.sync(scene, {}), "entity-pair re-entry setup failed")) return 1;
        tracked.world().Step(1, 2, 2);
        if (!expect(tracked.entityPairs().at(key).contactCount == 2 &&
                    tracked.entityPairs().at(key).beganFrame == 19,
                    "a new entity pair must record its re-entry frame")) return 1;
    }
    {
        Bridge tracked;
        Bridge::Fixture shape;
        shape.id = 1;
        shape.radius = 1;
        shape.sensor = true;
        Bridge::Body a;
        a.id = 1;
        a.entity = 11;
        a.fixtures = {shape};
        Bridge::Body b = a;
        b.id = 2;
        b.entity = 22;
        b.mass = b.inertia = 1;
        Bridge::Joint joint;
        joint.id = 3;
        joint.a = 1;
        joint.b = 2;
        joint.collideConnected = true;
        const std::vector<Bridge::Body> bodies{a, b};
        const std::vector<Bridge::Joint> joints{joint};
        struct Listener : b2ContactListener {
            Bridge& bridge;
            const std::vector<Bridge::Body>& bodies;
            const std::vector<Bridge::Joint>& joints;
            int began = 0, ended = 0;
            bool safe = true;
            Listener(Bridge& bridge, const std::vector<Bridge::Body>& bodies,
                     const std::vector<Bridge::Joint>& joints)
                : bridge(bridge), bodies(bodies), joints(joints) {}
            void BeginContact(b2Contact*) override {
                ++began;
                safe &= !bridge.retireBody(1);
            }
            void EndContact(b2Contact* contact) override {
                ++ended;
                safe &= bridge.endingContact() && bridge.fixtureIdentity(contact->GetFixtureA()) &&
                    bridge.fixtureIdentity(contact->GetFixtureB()) && !bridge.retireBody(1) &&
                    !bridge.retireBody(2) && !bridge.retireJoint(3) && !bridge.sync(bodies, joints);
            }
        } listener(tracked, bodies, joints);
        tracked.setContactListener(&listener);
        if (!expect(tracked.sync(bodies, joints), "immediate body retirement setup failed")) return 1;
        tracked.world().Step(1, 2, 2);
        b2Fixture* removedFixture = tracked.fixture(1, 1);
        if (!expect(listener.safe && listener.began == 1 && tracked.retireBody(1) &&
                    listener.safe && listener.ended == 1 && !tracked.body(1) &&
                    tracked.body(2) && !tracked.joint(3) && !tracked.fixtureIdentity(removedFixture) &&
                    tracked.contacts().empty() && tracked.entityPairs().empty(),
                    "immediate body retirement must retain callback identities and reject reentrancy"))
            return 1;
    }
    {
        Bridge continuous;
        Bridge::Fixture small;
        small.id = 1;
        small.radius = 0.1f;
        Bridge::Body first;
        first.id = 1;
        first.x = -5;
        first.vx = 0.5f;
        first.mass = first.inertia = 1;
        first.bullet = true;
        first.fixtures.push_back(small);
        Bridge::Body second = first;
        second.id = 2;
        second.x = 5;
        second.vx = -0.5f;
        second.bullet = false;
        if (!expect(continuous.sync({first, second}, {}) && continuous.body(1)->IsBullet(),
                    "bullet mode must be present at body creation")) return 1;
        continuous.world().Step(16.666666f, 2, 2);
        if (!expect(continuous.body(1)->GetPosition().x < continuous.body(2)->GetPosition().x,
                    "bullet body must not tunnel through another dynamic body")) return 1;
        Bridge discrete;
        first.bullet = false;
        if (!expect(discrete.sync({first, second}, {}), "discrete collision setup failed")) return 1;
        discrete.world().Step(16.666666f, 2, 2);
        if (!expect(discrete.body(1)->GetPosition().x > discrete.body(2)->GetPosition().x,
                    "the dynamic crossing must require bullet mode")) return 1;
    }
    {
        Bridge distanceWorld;
        Bridge::Body a;
        a.id = 1;
        a.mass = a.inertia = 1;
        a.fixtures.push_back(circle);
        Bridge::Body b = a;
        b.id = 2;
        b.x = 4;
        b.vx = 0.1f;
        Bridge::Joint distance;
        distance.id = 3;
        distance.a = 1;
        distance.b = 2;
        distance.type = Bridge::Joint::Type::Distance;
        distance.length = 4;
        distance.highAccuracy = true;
        std::vector<Bridge::Body> pair{a, b};
        std::vector<Bridge::Joint> links{distance};
        if (!expect(distanceWorld.sync(pair, links), "distance joint setup failed")) return 1;
        b2Joint* saved = distanceWorld.joint(3);
        if (!expect(saved && saved->GetType() == e_distanceJoint &&
                    static_cast<b2DistanceJoint*>(saved)->m_length == 4,
                    "distance joint definition was not copied")) return 1;
        distanceWorld.world().Step(16.666666f, 2, 2);
        const float span = (distanceWorld.body(2)->GetPosition() - distanceWorld.body(1)->GetPosition()).Length();
        if (!expect(std::fabs(span - 4) < 0.01f, "distance joint did not constrain its anchors")) return 1;
        capture(pair[0], distanceWorld.body(1));
        capture(pair[1], distanceWorld.body(2));
        if (!expect(distanceWorld.sync(pair, links) && distanceWorld.joint(3) == saved,
                    "distance joint must persist across unchanged snapshots")) return 1;
        links.clear();
        if (!expect(distanceWorld.sync(pair, links) && !distanceWorld.joint(3),
                    "distance joint did not retire")) return 1;
    }
    {
        Bridge tracked;
        Bridge::Fixture sensor = circle;
        sensor.sensor = true;
        Bridge::Body a;
        a.id = 1;
        a.fixtures = {sensor};
        Bridge::Body b = a;
        b.id = 2;
        b.x = 1.5f;
        b.mass = b.inertia = 1;
        Bridge::Joint link;
        link.id = 3;
        link.a = 1;
        link.b = 2;
        link.type = Bridge::Joint::Type::Relative;
        link.collideConnected = true;
        std::vector<Bridge::Body> pair{a, b};
        struct Listener : b2ContactListener {
            explicit Listener(Bridge& bridge) : bridge(bridge) {}
            void BeginContact(b2Contact*) override {
                ++begins;
                retiredInStep = bridge.retireJoint(3);
            }
            void EndContact(b2Contact*) override {
                ++ends;
                retiredInSync = bridge.retireJoint(3);
            }
            Bridge& bridge;
            int begins = 0, ends = 0;
            bool retiredInStep = false, retiredInSync = false;
        } listener(tracked);
        if (!expect(tracked.sync(pair, {link}), "joint retirement setup failed")) return 1;
        tracked.setContactListener(&listener);
        tracked.world().Step(1, 2, 2);
        tracked.world().Step(1, 2, 2);
        if (!expect(listener.begins == 1 && !listener.retiredInStep && tracked.joint(3),
                    "joint retirement must not mutate a locked world")) return 1;
        pair[0].fixtures.clear();
        capture(pair[1], tracked.body(2));
        if (!expect(tracked.sync(pair, {link}) && listener.ends == 1 && !listener.retiredInSync &&
                    tracked.joint(3), "joint retirement must not mutate an active synchronization")) return 1;
        if (!expect(tracked.retireJoint(3) && !tracked.joint(3),
                    "unlocked joint retirement must be immediate")) return 1;
        tracked.setContactListener(nullptr);
    }
    return 0;
}
