#include <Box2D/Box2D.h>
#include <Box2D/Collision/b2Distance.h>
#include <Box2D/Common/b2StackAllocator.h>
#include <Box2D/Dynamics/Contacts/b2ContactSolver.h>
#include <Box2D/Dynamics/b2Island.h>
#include <Box2D/Dynamics/b2TimeStep.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

static b2Body* circle(b2World& world, float x, float radius, float density, float restitution = 0) {
    b2BodyDef bodyDef;
    bodyDef.position.Set(x, 0);
    b2Body* body = world.CreateBody(&bodyDef);
    b2CircleShape shape;
    shape.m_radius = radius;
    b2FixtureDef fixture;
    fixture.shape = &shape;
    fixture.density = density;
    fixture.restitution = restitution;
    body->CreateFixture(&fixture);
    return body;
}

static bool near(float a, float b, float tolerance = 0.001f) {
    return std::fabs(a - b) <= tolerance;
}

class CountingJoint final : public b2Joint {
public:
    explicit CountingJoint(const b2JointDef& def) : b2Joint(&def) {}
    b2Vec2 GetAnchor1() const override { return b2Vec2(0, 0); }
    b2Vec2 GetAnchor2() const override { return b2Vec2(0, 0); }
    b2Vec2 GetReactionForce(float32) const override { return b2Vec2(0, 0); }
    float32 GetReactionTorque(float32) const override { return 0; }
    void InitVelocityConstraints(const b2TimeStep&) override {}
    void SolveVelocityConstraints(const b2TimeStep&) override { ++velocityCount; }
    bool SolvePositionConstraints(float32) override { ++positionCount; return false; }
    int velocityCount = 0;
    int positionCount = 0;
};

class VelocityKickJoint final : public b2Joint {
public:
    explicit VelocityKickJoint(const b2JointDef& def) : b2Joint(&def) {}
    b2Vec2 GetAnchor1() const override { return b2Vec2(0, 0); }
    b2Vec2 GetAnchor2() const override { return b2Vec2(0, 0); }
    b2Vec2 GetReactionForce(float32) const override { return b2Vec2(0, 0); }
    float32 GetReactionTorque(float32) const override { return 0; }
    void InitVelocityConstraints(const b2TimeStep&) override {}
    void SolveVelocityConstraints(const b2TimeStep&) override {
        m_bodyA->SetLinearVelocity(m_bodyA->GetLinearVelocity() + b2Vec2(0.1f, 0));
    }
    bool SolvePositionConstraints(float32) override { return true; }
};

static bool islandIterations(bool highAccuracy, int velocity, int position) {
    b2World world(b2Vec2(0, 0), false);
    b2BodyDef bodyDef;
    b2JointDef def;
    def.body1 = world.CreateBody(&bodyDef);
    def.body2 = world.CreateBody(&bodyDef);
    def.needsHighAccuracy = highAccuracy;
    CountingJoint joint(def);
    b2StackAllocator allocator;
    b2Island island(2, 0, 1, &allocator, nullptr);
    island.Add(def.body1);
    island.Add(def.body2);
    island.Add(&joint);
    b2TimeStep step{};
    step.dt = step.inv_dt = 1;
    step.velocityIterations = 2;
    step.positionIterations = 2;
    island.Solve(step, b2Vec2(0, 0), false);
    return joint.velocityCount == velocity && joint.positionCount == position;
}

static bool fixtureExtensions() {
    b2World world(b2Vec2(0, 0), false);
    circle(world, 0, 1, 0);
    circle(world, 1.5f, 1, 1);
    world.Step(0, 2, 2);
    b2Contact* contact = world.GetContactList();
    if (!contact || !contact->IsTouching()) return false;
    b2Fixture* a = contact->GetFixtureA();
    b2Fixture* b = contact->GetFixtureB();
    a->SetFriction(4);
    a->SetFrictionForPlayer(9);
    b->SetFriction(16);
    b->SetFrictionForPlayer(25);
    a->SetRestitution(0.2f);
    b->SetRestitution(0.8f);
    b2StackAllocator allocator;
    b2TimeStep step{};
    auto material = [&]() {
        b2ContactSolver solver(step, &contact, 1, &allocator);
        return std::pair{solver.m_constraints[0].friction, solver.m_constraints[0].restitution};
    };
    if (!near(material().first, 8)) return false;
    b->SetPlayer(true);
    if (!near(material().first, 12)) return false;
    a->SetPlayer(true);
    if (!near(material().first, 12)) return false;
    b->SetPlayer(false);
    if (!near(material().first, 10)) return false;
    a->SetRestitutionDisabled(true);
    if (!near(material().second, 0) || a->IsRestitutionDisabled() ||
        !near(material().second, 0.8f)) return false;
    b2Filter filterA = a->GetFilterData();
    b2Filter filterB = b->GetFilterData();
    filterA.categoryBits = filterA.maskBits = filterB.categoryBits = filterB.maskBits = 0;
    filterA.groupIndex = 65537;
    filterB.groupIndex = 1;
    a->SetFilterData(filterA);
    b->SetFilterData(filterB);
    b2ContactFilter filter;
    if (filter.ShouldCollide(a, b)) return false;
    filterB.groupIndex = 65537;
    b->SetFilterData(filterB);
    if (!filter.ShouldCollide(a, b)) return false;
    filterA.categoryBits = filterA.maskBits = filterB.categoryBits = filterB.maskBits = 1;
    filterA.groupIndex = filterB.groupIndex = -65537;
    a->SetFilterData(filterA);
    b->SetFilterData(filterB);
    return !filter.ShouldCollide(a, b);
}

static bool fixtureCreationOrder() {
    b2World world(b2Vec2(0, 0), false);
    b2BodyDef def;
    b2Body* body = world.CreateBody(&def);
    b2CircleShape shape;
    shape.m_radius = 1;
    b2Fixture* first = body->CreateFixture(&shape);
    b2Fixture* second = body->CreateFixture(&shape);
    b2Fixture* third = body->CreateFixture(&shape);
    if (body->GetFixtureList() != first || first->GetNext() != second ||
        second->GetNext() != third || third->GetNext()) return false;
    body->DestroyFixture(second);
    b2Fixture* fourth = body->CreateFixture(&shape);
    return body->GetFixtureList() == first && first->GetNext() == third &&
        third->GetNext() == fourth && !fourth->GetNext();
}

static bool restitutionLifecycle() {
    struct Listener : b2ContactListener {
        bool disable = true;
        int calls = 0;
        void PreSolve(b2Contact* contact, const b2Manifold*) override {
            if (!contact->IsTouching()) return;
            ++calls;
            if (disable) contact->Disable();
        }
    } listener;
    b2World world(b2Vec2(0, 0), false);
    world.SetContactListener(&listener);
    circle(world, 0, 1, 0, 0.8f);
    b2Body* moving = circle(world, 10, 1, 1, 0.8f);
    b2Fixture* fixture = moving->GetFixtureList();
    fixture->SetRestitutionDisabled(true);
    world.Step(1, 2, 2);
    if (!fixture->IsRestitutionDisabled()) return false;
    moving->SetTransform(b2Vec2(1.5f, 0), 0);
    world.Step(1, 2, 2);
    world.Step(1, 2, 2);
    if (!listener.calls || !fixture->IsRestitutionDisabled()) return false;
    listener.disable = false;
    world.Step(1, 2, 2);
    return !fixture->IsRestitutionDisabled();
}

static bool relativeJointSolver() {
    b2World world(b2Vec2(0, 0), false);
    b2Body* a = circle(world, 0, 0.1f, 1);
    b2Body* b = circle(world, 10, 0.1f, 1);
    a->SetLinearVelocity(b2Vec2(0.3f, -0.2f));
    b->SetLinearVelocity(b2Vec2(1, 0.4f));
    b2RelativeJointDef def;
    def.body1 = a;
    def.body2 = b;
    auto* joint = static_cast<b2RelativeJoint*>(world.CreateJoint(&def));
    joint->SetRelativeVelocity(b2Vec2(50, -30));
    a->SetLinearVelocity(b2Vec2(0.7f, 0.1f));
    b->SetAngularVelocity(0.1f);
    world.Step(1, 0, 2);
    if (!near(b->GetLinearVelocity().x, 1) || !near(b->GetLinearVelocity().y, 0.4f))
        return false;
    world.Step(1, 2, 2);
    if (!near(b->GetLinearVelocity().x, 1.4f) || !near(b->GetLinearVelocity().y, 0.7f) ||
        !near(b->GetAngularVelocity(), 0.1f)) return false;
    a->SetLinearVelocity(b2Vec2(0.9f, -0.1f));
    b->SetLinearVelocity(b2Vec2(2, 3));
    world.Step(1, 2, 2);
    if (!near(b->GetLinearVelocity().x, 2.2f) || !near(b->GetLinearVelocity().y, 2.8f) ||
        !near(joint->GetReactionForce(1).Length(), 0) || joint->GetReactionTorque(1) != 0)
        return false;
    world.DestroyBody(a);
    return world.GetJointCount() == 0;
}

static bool relativeJointIterationOrder() {
    b2World world(b2Vec2(0, 0), false);
    b2Body* a = circle(world, 0, 0.1f, 1);
    b2Body* b = circle(world, 10, 0.1f, 1);
    b2RelativeJointDef relativeDef;
    relativeDef.body1 = a;
    relativeDef.body2 = b;
    b2RelativeJoint relative(&relativeDef);
    b2JointDef kickDef;
    kickDef.body1 = a;
    kickDef.body2 = b;
    VelocityKickJoint kick(kickDef);
    b2StackAllocator allocator;
    b2Island island(2, 0, 2, &allocator, nullptr);
    island.Add(a);
    island.Add(b);
    island.Add(&relative);
    island.Add(&kick);
    b2TimeStep step{};
    step.dt = step.inv_dt = 1;
    step.velocityIterations = 2;
    step.positionIterations = 2;
    island.Solve(step, b2Vec2(0, 0), false);
    if (!near(a->GetLinearVelocity().x, 0.2f) || !near(b->GetLinearVelocity().x, 0.1f))
        return false;
    island.Solve(step, b2Vec2(0, 0), false);
    return near(a->GetLinearVelocity().x, 0.4f) && near(b->GetLinearVelocity().x, 0.3f);
}

static bool bodyListOrder() {
    b2World world(b2Vec2(0, 0), false);
    b2BodyDef def;
    b2Body* a = world.CreateBody(&def);
    b2Body* b = world.CreateBody(&def);
    b2Body* c = world.CreateBody(&def);
    if (world.GetBodyList() != c || c->GetNext() != b || b->GetNext() != a)
        return false;
    b2MassData mass{1, b2Vec2(0, 0), 1};
    a->SetMassData(&mass);
    b->SetMassData(&mass);
    // Newly dynamic bodies move to the tail; the static body stays at the head.
    if (world.GetBodyList() != c || c->GetNext() != a || a->GetNext() != b || b->GetNext() != nullptr)
        return false;
    a->SetMassData(&(mass = b2MassData{0, b2Vec2(0, 0), 0}));
    // A body becoming static returns to the head.
    if (world.GetBodyList() != a || a->GetNext() != c || c->GetNext() != b)
        return false;
    world.DestroyBody(b);
    return c->GetNext() == nullptr;
}

int main() {
    if (!bodyListOrder()) {
        std::fprintf(stderr, "ELF body list order failed\n");
        return 1;
    }
    {
        void* allocation = b2Alloc(1);
        b2StackAllocator stack;
        void* first = stack.Allocate(1);
        void* second = stack.Allocate(8);
        const auto aligned = [](void* p) {
            return reinterpret_cast<std::uintptr_t>(p) % alignof(std::max_align_t) == 0;
        };
        const bool ok = aligned(allocation) && aligned(first) && aligned(second);
        stack.Free(second);
        stack.Free(first);
        b2Free(allocation);
        if (!ok) {
            std::fprintf(stderr, "Box2D allocation is not aligned for this host\n");
            return 1;
        }
    }
    if (b2_version.major != 2 || b2_version.minor != 1 || b2_version.revision != 0) {
        std::fprintf(stderr, "unexpected Box2D version: %d.%d.%d\n",
            b2_version.major, b2_version.minor, b2_version.revision);
        return 1;
    }
    if (!islandIterations(false, 2, 2) || !islandIterations(true, 60, 81)) {
        std::fprintf(stderr, "native high-accuracy island iteration counts failed\n");
        return 1;
    }
    if (!fixtureCreationOrder()) {
        std::fprintf(stderr, "native fixtures did not preserve creation order\n");
        return 1;
    }
    if (!fixtureExtensions()) {
        std::fprintf(stderr, "native fixture friction, restitution or collision-group behavior failed\n");
        return 1;
    }
    if (!restitutionLifecycle()) {
        std::fprintf(stderr, "restitution suppression must persist until a contact is solved\n");
        return 1;
    }
    if (!relativeJointSolver() || !relativeJointIterationOrder()) {
        std::fprintf(stderr, "native relative joint velocity transfer failed\n");
        return 1;
    }

    b2World world(b2Vec2(0, 0), true);
    b2BodyDef chassisDef;
    chassisDef.position.Set(4, 3);
    b2Body* chassis = world.CreateBody(&chassisDef);
    b2PolygonShape chassisShape;
    chassisShape.SetAsBox(1.0f, 0.25f);
    b2FixtureDef chassisFixture;
    chassisFixture.shape = &chassisShape;
    chassisFixture.density = 1.0f;
    chassis->CreateFixture(&chassisFixture);

    b2BodyDef wheelDef;
    wheelDef.position.Set(3, 2.5f);
    b2Body* wheel = world.CreateBody(&wheelDef);
    b2CircleShape wheelShape;
    wheelShape.m_radius = 0.3f;
    b2FixtureDef wheelFixture;
    wheelFixture.shape = &wheelShape;
    wheelFixture.density = 1.0f;
    wheel->CreateFixture(&wheelFixture);

    b2RevoluteJointDef jointDef;
    jointDef.Initialize(chassis, wheel, wheelDef.position);
    jointDef.enableLimit = true;
    jointDef.lowerAngle = 0;
    jointDef.upperAngle = 0;
    world.CreateJoint(&jointDef);

    for (int i = 0; i < 120; ++i) world.Step(1.0f / 60.0f, 2, 2);

    const b2Vec2 anchor = wheel->GetWorldCenter();
    const b2Vec2 chassisAnchor = chassis->GetWorldPoint(jointDef.localAnchor1);
    if ((anchor - chassisAnchor).Length() > 0.01f ||
        std::fabs(wheel->GetAngle() - chassis->GetAngle()) > 0.01f) {
        std::fprintf(stderr, "Box2D revolute joint drifted: anchor error=%g angle delta=%g\n",
            (anchor - chassisAnchor).Length(), wheel->GetAngle() - chassis->GetAngle());
        return 1;
    }

    {
        b2World world(b2Vec2(0, 0), false);
        b2Body* body = circle(world, 0, 1, 1);
        body->SetLinearVelocity(b2Vec2(6, 0));
        world.Step(16.0f, 2, 2);
        if (!near(body->GetPosition().x, 96.0f)) {
            std::fprintf(stderr, "native translation limit rejected 96-unit step: %g\n", body->GetPosition().x);
            return 1;
        }
        body->SetLinearVelocity(b2Vec2(20, 0));
        world.Step(16.0f, 2, 2);
        if (!near(body->GetPosition().x, 296.0f)) {
            std::fprintf(stderr, "native translation limit failed to cap at 200 units: %g\n", body->GetPosition().x);
            return 1;
        }
    }

    {
        std::vector<b2Vec2> vertices;
        for (int i = 0; i < 16; ++i) {
            const float angle = 2.0f * b2_pi * i / 16.0f;
            vertices.emplace_back(2.0f * std::cos(angle), 2.0f * std::sin(angle));
        }
        b2PolygonShape shape;
        shape.Set(vertices.data(), (int32)vertices.size());
        b2World world(b2Vec2(0, 0), false);
        b2BodyDef def;
        b2Body* body = world.CreateBody(&def);
        b2Fixture* fixture = body->CreateFixture(&shape);
        shape.SetAsBox(0.5f, 0.5f);
        const auto* copy = static_cast<const b2PolygonShape*>(fixture->GetShape());
        if (copy->GetVertexCount() != 16 || !near(copy->GetVertex(0).x, 2.0f) ||
            !fixture->TestPoint(b2Vec2(1.5f, 0))) {
            std::fprintf(stderr, "dynamic polygon fixture did not retain its cloned vertices\n");
            return 1;
        }
        b2CircleShape target;
        target.m_radius = 1;
        b2DistanceInput input;
        input.proxyA.Set(copy);
        input.proxyB.Set(&target);
        input.transformA.SetIdentity();
        input.transformB.SetIdentity();
        input.transformB.position.Set(5, 0);
        input.useRadii = true;
        b2SimplexCache cache{};
        b2DistanceOutput output{};
        b2Distance(&output, &cache, &input);
        if (!near(output.distance, 1.99f, 0.002f)) {
            std::fprintf(stderr, "dynamic polygon distance query failed: %g\n", output.distance);
            return 1;
        }
        b2Manifold manifold{};
        b2Transform circleTransform;
        circleTransform.SetIdentity();
        circleTransform.position.Set(2.5f, 0);
        b2CollidePolygonAndCircle(&manifold, copy, body->GetTransform(), &target, circleTransform);
        if (manifold.m_pointCount == 0) {
            std::fprintf(stderr, "dynamic polygon circle contact failed\n");
            return 1;
        }
        world.DestroyBody(body);
    }

    {
        b2World world(b2Vec2(0, 0), true);
        b2Body* body = circle(world, 0, 1, 1);
        body->SetLinearVelocity(b2Vec2(0.00002f, 0));
        for (int i = 0; i < 10; ++i) world.Step(16.0f, 2, 2);
        if (body->IsSleeping()) {
            std::fprintf(stderr, "body slept above native linear tolerance\n");
            return 1;
        }
        body->SetLinearVelocity(b2Vec2(0, 0));
        for (int i = 0; i < 6; ++i) world.Step(16.0f, 2, 2);
        if (body->IsSleeping()) {
            std::fprintf(stderr, "body slept before native 100-ms delay\n");
            return 1;
        }
        world.Step(16.0f, 2, 2);
        if (!body->IsSleeping()) {
            std::fprintf(stderr, "body did not sleep after native 100-ms delay\n");
            return 1;
        }
    }
    {
        b2World world(b2Vec2(0, 0), true);
        b2Body* body = circle(world, 0, 1, 1);
        body->SetAngularVelocity(0.00004f);
        for (int i = 0; i < 10; ++i) world.Step(16.0f, 2, 2);
        if (body->IsSleeping()) {
            std::fprintf(stderr, "body slept above native angular tolerance\n");
            return 1;
        }
    }

    {
        b2World world(b2Vec2(0, 0), false);
        circle(world, 0, 1, 0, 1);
        b2Body* body = circle(world, 1.99f, 1, 1, 1);
        body->SetLinearVelocity(b2Vec2(-0.001f, 0));
        world.Step(1.0f, 2, 1);
        if (body->GetLinearVelocity().x < 0.0009f) {
            std::fprintf(stderr, "native restitution threshold did not bounce: %g\n", body->GetLinearVelocity().x);
            return 1;
        }
    }
    {
        b2World world(b2Vec2(0, 0), false);
        circle(world, 0, 1, 0, 1);
        b2Body* body = circle(world, 1.99f, 1, 1, 1);
        body->SetLinearVelocity(b2Vec2(-0.0004f, 0));
        world.Step(1.0f, 2, 1);
        if (std::fabs(body->GetLinearVelocity().x) > 0.00001f) {
            std::fprintf(stderr, "native restitution threshold bounced too slowly: %g\n",
                body->GetLinearVelocity().x);
            return 1;
        }
    }

    {
        b2World world(b2Vec2(0, 0), false);
        world.SetContinuousPhysics(false);
        circle(world, 0, 1000, 0);
        b2Body* body = circle(world, 1, 1000, 1);
        world.Step(1.0f, 2, 1);
        if (!near(body->GetPosition().x, 21.0f)) {
            std::fprintf(stderr, "native contact correction did not clamp after Baumgarte: %g\n", body->GetPosition().x);
            return 1;
        }
    }
    {
        b2World world(b2Vec2(0, 0), false);
        b2Body* anchor = circle(world, 0, 1, 0);
        b2Body* body = circle(world, 10, 1, 1);
        b2DistanceJointDef joint;
        joint.Initialize(anchor, body, anchor->GetPosition(), body->GetPosition());
        world.CreateJoint(&joint);
        body->SetTransform(b2Vec2(100, 0), 0);
        world.Step(1.0f, 2, 1);
        if (!near(body->GetPosition().x, 80.0f)) {
            std::fprintf(stderr, "native distance-joint correction limit failed: %g\n", body->GetPosition().x);
            return 1;
        }
    }
    return 0;
}
