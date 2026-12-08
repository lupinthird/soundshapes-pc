#pragma once

#include <Box2D/Box2D.h>
#include <Box2D/Dynamics/Joints/b2PinJoint.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <cstddef>
#include <string>

class Box2DWorldBridge {
public:
    using Id = std::uint64_t;
    using Point = std::pair<float, float>;

    struct Fixture {
        // Exact kinds mirror the retail ShapeDef builders (ELF 0x3bc18 box,
        // 0x3be9c polygon, 0x3bccc edges): PS3 passes their geometry to
        // SetAsBox/Set/SetAsEdge without hulls, winding fixes or validation.
        // Legacy fixtures are host-synthesized and keep CCW-convex checks.
        enum class Kind { Legacy, Polygon, Edge, Box };
        Id id = 0;
        Kind kind = Kind::Legacy;
        std::vector<Point> vertices;
        float x = 0, y = 0, radius = 0;
        float halfWidth = 0, halfHeight = 0, angle = 0;
        float friction = 0.2f, frictionForPlayer = 0.3f, restitution = 0;
        std::uint16_t category = 1, mask = 65535;
        std::int32_t group = 0;
        bool sensor = false, player = false, disableRestitution = false;
    };

    struct Body {
        Id id = 0;
        Id entity = 0;
        float x = 0, y = 0, angle = 0, vx = 0, vy = 0, omega = 0;
        float mass = 0, centerX = 0, centerY = 0, inertia = 0;
        bool fixedRotation = false, allowSleep = true, sleeping = false, bullet = false;
        std::vector<Fixture> fixtures;
    };

    struct Joint {
        enum class Type { Revolute, Distance, Pin, Relative };
        Id id = 0, a = 0, b = 0;
        Type type = Type::Revolute;
        float ax = 0, ay = 0, bx = 0, by = 0, reference = 0;
        float lower = 0, upper = 0, length = 0, motorSpeed = 0, maxMotorTorque = 0;
        float previousVx = 0, previousVy = 0, relativeVx = 0, relativeVy = 0;
        bool hasPreviousVelocity = false;
        bool limit = false, motor = false, collideConnected = false, highAccuracy = false;
    };

    struct FixtureIdentity { Id body, fixture, entity; };
    struct Contact { FixtureIdentity a, b; std::uint64_t sequence; };
    struct EntityPair {
        std::uint32_t beganFrame;
        std::uint64_t sequence;
        std::size_t contactCount;
    };

    Box2DWorldBridge() : listener_(*this), world_(b2Vec2(0, 0), true) {
        world_.SetContactListener(&listener_);
    }
    Box2DWorldBridge(const Box2DWorldBridge&) = delete;
    Box2DWorldBridge& operator=(const Box2DWorldBridge&) = delete;

    const std::string& lastRejection() const { return lastRejection_; }

    bool sync(const std::vector<Body>& bodies, const std::vector<Joint>& joints) {
        if (syncing_) return false;
        lastRejection_.clear();
        struct SyncGuard {
            bool& syncing;
            explicit SyncGuard(bool& value) : syncing(value) { syncing = true; }
            ~SyncGuard() { syncing = false; }
        } guard(syncing_);
        std::unordered_map<Id, const Body*> wantedBodies;
        std::unordered_map<Id, const Joint*> wantedJoints;
        for (const auto& body : bodies) {
            const float values[] = {body.x, body.y, body.angle, body.vx, body.vy, body.omega,
                                    body.mass, body.centerX, body.centerY, body.inertia};
            if (!body.id || !std::all_of(std::begin(values), std::end(values),
                                         [](float value) { return std::isfinite(value); }) ||
                body.mass < 0 || body.inertia < 0 ||
                (body.inertia > 0 && body.inertia <= body.mass *
                    (body.centerX * body.centerX + body.centerY * body.centerY)) ||
                !wantedBodies.emplace(body.id, &body).second) {
                lastRejection_ = "body " + std::to_string(body.id) + " has invalid mass/state or a duplicate id";
                return false;
            }
            std::unordered_set<Id> fixtures;
            for (const auto& fixture : body.fixtures)
                if (!fixture.id || !fixtures.insert(fixture.id).second || !valid(fixture)) {
                    lastRejection_ = "body " + std::to_string(body.id) + " fixture " +
                        std::to_string(fixture.id) + " is invalid (" + std::to_string(fixture.vertices.size()) +
                        " vertices, radius " + std::to_string(fixture.radius) + ")";
                    return false;
                }
        }
        for (const auto& joint : joints) {
            const float values[] = {joint.ax, joint.ay, joint.bx, joint.by, joint.reference,
                                    joint.lower, joint.upper, joint.length, joint.motorSpeed,
                                    joint.maxMotorTorque, joint.previousVx, joint.previousVy,
                                    joint.relativeVx, joint.relativeVy};
            if (!joint.id || !wantedJoints.emplace(joint.id, &joint).second ||
                joint.a == joint.b || !wantedBodies.contains(joint.a) ||
                (joint.type == Joint::Type::Pin ? joint.b != 0 : !wantedBodies.contains(joint.b)) ||
                !std::all_of(std::begin(values), std::end(values),
                             [](float value) { return std::isfinite(value); }) ||
                (joint.type != Joint::Type::Revolute && joint.type != Joint::Type::Distance &&
                 joint.type != Joint::Type::Pin && joint.type != Joint::Type::Relative) ||
                (joint.type == Joint::Type::Revolute && joint.lower > joint.upper) ||
                (joint.type == Joint::Type::Distance && joint.length < 0) ||
                joint.maxMotorTorque < 0) {
                lastRejection_ = "joint " + std::to_string(joint.id) + " is invalid";
                return false;
            }
        }
        std::unordered_set<Id> replaced;
        for (const auto& [id, record] : bodies_) {
            auto found = wantedBodies.find(id);
            if (found == wantedBodies.end() || record.fixedRotation != found->second->fixedRotation ||
                record.entity != found->second->entity)
                replaced.insert(id);
        }
        for (auto it = joints_.begin(); it != joints_.end();) {
            auto found = wantedJoints.find(it->first);
            if (found == wantedJoints.end() || replaced.contains(it->second.spec.a) ||
                replaced.contains(it->second.spec.b) || !sameJoint(it->second.spec, *found->second)) {
                world_.DestroyJoint(it->second.joint);
                it = joints_.erase(it);
            } else ++it;
        }
        for (Id id : replaced) {
            BodyRecord& record = bodies_.at(id);
            world_.DestroyBody(record.body);
            for (const auto& [fixtureId, fixture] : record.fixtures)
                fixtureIdentities_.erase(fixture.fixture);
            bodies_.erase(id);
        }

        for (const auto& spec : bodies) {
            auto found = bodies_.find(spec.id);
            if (found == bodies_.end()) {
                b2BodyDef def;
                def.position.Set(spec.x, spec.y);
                def.angle = spec.angle;
                def.fixedRotation = spec.fixedRotation;
                def.allowSleep = spec.allowSleep;
                def.isBullet = spec.bullet;
                auto it = bodies_.try_emplace(spec.id).first;
                it->second.body = world_.CreateBody(&def);
                it->second.fixedRotation = spec.fixedRotation;
                it->second.entity = spec.entity;
                found = it;
            }
            BodyRecord& record = found->second;
            b2Body* body = record.body;
            if (body->IsBullet() != spec.bullet) body->SetBullet(spec.bullet);
            bool sensorChanged = false;
            if (body->GetPosition().x != spec.x || body->GetPosition().y != spec.y ||
                body->GetAngle() != spec.angle)
                body->SetTransform(b2Vec2(spec.x, spec.y), spec.angle);
            std::unordered_set<Id> wantedFixtures;
            for (const auto& fixture : spec.fixtures) wantedFixtures.insert(fixture.id);
            for (auto it = record.fixtures.begin(); it != record.fixtures.end();) {
                if (!wantedFixtures.contains(it->first)) {
                    body->DestroyFixture(it->second.fixture);
                    fixtureIdentities_.erase(it->second.fixture);
                    it = record.fixtures.erase(it);
                } else ++it;
            }
            for (const auto& fixture : spec.fixtures) {
                auto it = record.fixtures.find(fixture.id);
                if (it != record.fixtures.end() && !sameGeometry(it->second.spec, fixture)) {
                    body->DestroyFixture(it->second.fixture);
                    fixtureIdentities_.erase(it->second.fixture);
                    record.fixtures.erase(it);
                    it = record.fixtures.end();
                }
                if (it == record.fixtures.end()) {
                    b2Fixture* created = createFixture(body, fixture);
                    fixtureIdentities_.emplace(created, FixtureIdentity{spec.id, fixture.id, spec.entity});
                    it = record.fixtures.emplace(fixture.id, FixtureRecord{created, fixture}).first;
                } else {
                    b2Fixture* existing = it->second.fixture;
                    if (existing->IsSensor() != fixture.sensor) {
                        existing->SetSensor(fixture.sensor);
                        sensorChanged = true;
                    }
                    const b2Filter filter = existing->GetFilterData();
                    if (filter.categoryBits != fixture.category || filter.maskBits != fixture.mask ||
                        filter.groupIndex != fixture.group) {
                        b2Filter changed;
                        changed.categoryBits = fixture.category;
                        changed.maskBits = fixture.mask;
                        changed.groupIndex = fixture.group;
                        existing->SetFilterData(changed);
                    }
                    existing->SetFriction(fixture.friction);
                    existing->SetFrictionForPlayer(fixture.frictionForPlayer);
                    existing->SetPlayer(fixture.player);
                    existing->SetRestitutionDisabled(fixture.disableRestitution);
                    existing->SetRestitution(fixture.restitution);
                    it->second.spec = fixture;
                }
            }
            if (!record.hasMass || record.mass != spec.mass || record.centerX != spec.centerX ||
                record.centerY != spec.centerY || record.inertia != spec.inertia) {
                b2MassData data;
                data.mass = spec.mass;
                data.center.Set(spec.centerX, spec.centerY);
                data.I = spec.inertia;
                body->SetMassData(&data);
                record.hasMass = true;
                record.mass = spec.mass;
                record.centerX = spec.centerX;
                record.centerY = spec.centerY;
                record.inertia = spec.inertia;
            }
            if (body->IsAllowSleeping() != spec.allowSleep) body->AllowSleeping(spec.allowSleep);
            if (!sensorChanged && body->IsSleeping() != spec.sleeping) {
                if (spec.sleeping) body->PutToSleep();
                else body->WakeUp();
            }
            if (body->GetLinearVelocity().x != spec.vx || body->GetLinearVelocity().y != spec.vy)
                body->SetLinearVelocity(b2Vec2(spec.vx, spec.vy));
            if (body->GetAngularVelocity() != spec.omega) body->SetAngularVelocity(spec.omega);
        }
        for (const auto& spec : joints) {
            auto existing = joints_.find(spec.id);
            if (existing != joints_.end()) {
                existing->second.joint->SetCollideConnected(spec.collideConnected);
                const auto updateAngular = [&](auto* joint) {
                    const Joint& previous = existing->second.spec;
                    if (previous.limit != spec.limit) joint->EnableLimit(spec.limit);
                    if (spec.limit &&
                        (previous.lower != spec.lower || previous.upper != spec.upper))
                        joint->SetLimits(spec.lower, spec.upper);
                    if (previous.motor != spec.motor) joint->EnableMotor(spec.motor);
                    if (previous.motorSpeed != spec.motorSpeed)
                        joint->SetMotorSpeed(spec.motorSpeed);
                    if (previous.maxMotorTorque != spec.maxMotorTorque)
                        joint->SetMaxMotorTorque(spec.maxMotorTorque);
                };
                if (spec.type == Joint::Type::Revolute) {
                    updateAngular(static_cast<b2RevoluteJoint*>(existing->second.joint));
                } else if (spec.type == Joint::Type::Pin) {
                    updateAngular(static_cast<b2PinJoint*>(existing->second.joint));
                } else if (spec.type == Joint::Type::Relative) {
                    static_cast<b2RelativeJoint*>(existing->second.joint)->SetRelativeVelocity(
                        b2Vec2(spec.relativeVx, spec.relativeVy));
                }
                existing->second.spec = spec;
                continue;
            }
            b2Joint* created;
            if (spec.type == Joint::Type::Distance) {
                b2DistanceJointDef def;
                def.body1 = bodies_.at(spec.a).body;
                def.body2 = bodies_.at(spec.b).body;
                def.localAnchor1.Set(spec.ax, spec.ay);
                def.localAnchor2.Set(spec.bx, spec.by);
                def.length = spec.length;
                def.collideConnected = spec.collideConnected;
                def.needsHighAccuracy = spec.highAccuracy;
                created = world_.CreateJoint(&def);
            } else if (spec.type == Joint::Type::Relative) {
                b2RelativeJointDef def;
                def.body1 = bodies_.at(spec.a).body;
                def.body2 = bodies_.at(spec.b).body;
                def.collideConnected = spec.collideConnected;
                def.needsHighAccuracy = spec.highAccuracy;
                def.hasPreviousVelocity = spec.hasPreviousVelocity;
                def.previousVelocity.Set(spec.previousVx, spec.previousVy);
                auto* relative = static_cast<b2RelativeJoint*>(world_.CreateJoint(&def));
                relative->SetRelativeVelocity(b2Vec2(spec.relativeVx, spec.relativeVy));
                created = relative;
            } else if (spec.type == Joint::Type::Pin) {
                // PS3 ELF 0x15e450 type 9: a custom single-body joint pinned to the
                // pose captured at creation, not a revolute joint to a ground body.
                b2Body* body = bodies_.at(spec.a).body;
                b2PinJointDef def;
                def.body1 = body;
                def.body2 = body;
                def.localAnchor.Set(spec.ax, spec.ay);
                // The retail def's reference is 0 at setup; offset it so a joint
                // recreated after rotation still measures from the setup angle.
                def.referenceAngle = body->GetAngle() + spec.reference;
                def.enableLimit = spec.limit;
                def.lowerAngle = spec.lower;
                def.upperAngle = spec.upper;
                def.enableMotor = spec.motor;
                def.motorSpeed = spec.motorSpeed;
                def.maxMotorTorque = spec.maxMotorTorque;
                def.collideConnected = spec.collideConnected;
                def.needsHighAccuracy = spec.highAccuracy;
                created = world_.CreateJoint(&def);
            } else {
                b2RevoluteJointDef def;
                def.body1 = bodies_.at(spec.a).body;
                def.body2 = bodies_.at(spec.b).body;
                def.localAnchor1.Set(spec.ax, spec.ay);
                def.localAnchor2.Set(spec.bx, spec.by);
                def.referenceAngle = spec.reference;
                def.enableLimit = spec.limit;
                def.lowerAngle = spec.lower;
                def.upperAngle = spec.upper;
                def.enableMotor = spec.motor;
                def.motorSpeed = spec.motorSpeed;
                def.maxMotorTorque = spec.maxMotorTorque;
                def.collideConnected = spec.collideConnected;
                def.needsHighAccuracy = spec.highAccuracy;
                created = world_.CreateJoint(&def);
            }
            joints_.emplace(spec.id, JointRecord{created, spec});
        }
        return true;
    }

    b2World& world() { return world_; }
    b2Body* body(Id id) const {
        const auto it = bodies_.find(id);
        return it == bodies_.end() ? nullptr : it->second.body;
    }
    b2Fixture* fixture(Id bodyId, Id fixtureId) const {
        const auto bodyIt = bodies_.find(bodyId);
        if (bodyIt == bodies_.end()) return nullptr;
        const auto fixtureIt = bodyIt->second.fixtures.find(fixtureId);
        return fixtureIt == bodyIt->second.fixtures.end() ? nullptr : fixtureIt->second.fixture;
    }
    b2Joint* joint(Id id) const {
        const auto it = joints_.find(id);
        return it == joints_.end() ? nullptr : it->second.joint;
    }
    bool retireJoint(Id id) {
        const auto it = joints_.find(id);
        if (it == joints_.end() || syncing_ || world_.IsLocked()) return false;
        world_.DestroyJoint(it->second.joint);
        joints_.erase(it);
        return true;
    }
    bool retireBody(Id id) {
        const auto it = bodies_.find(id);
        if (it == bodies_.end() || syncing_ || world_.IsLocked()) return false;
        struct MutationGuard {
            bool& active;
            explicit MutationGuard(bool& value) : active(value) { active = true; }
            ~MutationGuard() { active = false; }
        } guard(syncing_);
        // Destroy attached joints first: b2World::DestroyBody would free a
        // single-body pin joint while still walking its second edge.
        for (auto joint = joints_.begin(); joint != joints_.end();) {
            if (joint->second.spec.a == id || joint->second.spec.b == id) {
                world_.DestroyJoint(joint->second.joint);
                joint = joints_.erase(joint);
            } else ++joint;
        }
        world_.DestroyBody(it->second.body);
        for (const auto& [fixtureId, fixture] : it->second.fixtures)
            fixtureIdentities_.erase(fixture.fixture);
        bodies_.erase(it);
        return true;
    }
    const FixtureIdentity* fixtureIdentity(b2Fixture* fixture) const {
        const auto it = fixtureIdentities_.find(fixture);
        return it == fixtureIdentities_.end() ? nullptr : &it->second;
    }
    const std::unordered_map<b2Contact*, Contact>& contacts() const { return contacts_; }
    const Contact* endingContact() const { return endingContact_; }
    const std::map<std::pair<Id, Id>, EntityPair>& entityPairs() const { return entityPairs_; }
    void setFrame(std::uint32_t frame) { frame_ = frame; }
    std::uint32_t frame() const { return frame_; }
    void setContactListener(b2ContactListener* listener) { listener_.forward = listener; }
    void clearUserData() {
        setContactListener(nullptr);
        for (auto& [id, body] : bodies_) {
            body.body->SetUserData(nullptr);
            for (auto& [fixtureId, fixture] : body.fixtures) fixture.fixture->SetUserData(nullptr);
        }
        for (auto& [id, joint] : joints_) joint.joint->SetUserData(nullptr);
    }

private:
    bool syncing_ = false;
    std::string lastRejection_;
    struct FixtureRecord { b2Fixture* fixture; Fixture spec; };
    struct BodyRecord {
        b2Body* body = nullptr;
        Id entity = 0;
        bool fixedRotation = false, hasMass = false;
        float mass = 0, centerX = 0, centerY = 0, inertia = 0;
        std::unordered_map<Id, FixtureRecord> fixtures;
    };
    struct JointRecord { b2Joint* joint; Joint spec; };

    struct ContactListener final : b2ContactListener {
        explicit ContactListener(Box2DWorldBridge& owner) : owner(owner) {}
        void BeginContact(b2Contact* contact) override {
            const auto a = owner.fixtureIdentities_.find(contact->GetFixtureA());
            const auto b = owner.fixtureIdentities_.find(contact->GetFixtureB());
            if (a != owner.fixtureIdentities_.end() && b != owner.fixtureIdentities_.end()) {
                const auto [it, inserted] = owner.contacts_.emplace(
                    contact, Contact{a->second, b->second, owner.nextContactSequence_++});
                if (inserted && a->second.entity && b->second.entity && a->second.entity != b->second.entity) {
                    const auto key = std::minmax(a->second.entity, b->second.entity);
                    auto pair = owner.entityPairs_.try_emplace(
                        key, EntityPair{owner.frame_, it->second.sequence, 0}).first;
                    ++pair->second.contactCount;
                }
            }
            if (forward) forward->BeginContact(contact);
        }
        void EndContact(b2Contact* contact) override {
            const auto found = owner.contacts_.find(contact);
            Contact ended{};
            const bool wasTracked = found != owner.contacts_.end();
            if (found != owner.contacts_.end()) {
                ended = found->second;
                const auto a = found->second.a.entity, b = found->second.b.entity;
                if (a && b && a != b) {
                    auto pair = owner.entityPairs_.find(std::minmax(a, b));
                    if (pair != owner.entityPairs_.end() && --pair->second.contactCount == 0)
                        owner.entityPairs_.erase(pair);
                }
                owner.contacts_.erase(found);
            }
            const Contact* previous = owner.endingContact_;
            owner.endingContact_ = wasTracked ? &ended : nullptr;
            if (forward) forward->EndContact(contact);
            owner.endingContact_ = previous;
        }
        void PreSolve(b2Contact* contact, const b2Manifold* oldManifold) override {
            if (forward) forward->PreSolve(contact, oldManifold);
        }
        void PostSolve(b2Contact* contact, const b2ContactImpulse* impulse) override {
            if (forward) forward->PostSolve(contact, impulse);
        }
        Box2DWorldBridge& owner;
        b2ContactListener* forward = nullptr;
    };

    static bool valid(const Fixture& fixture) {
        if (!std::isfinite(fixture.friction) || fixture.friction < 0 ||
            !std::isfinite(fixture.frictionForPlayer) || fixture.frictionForPlayer < 0 ||
            !std::isfinite(fixture.restitution) || fixture.restitution < 0) return false;
        if (fixture.kind == Fixture::Kind::Box)
            return std::isfinite(fixture.halfWidth) && std::isfinite(fixture.halfHeight) &&
                std::isfinite(fixture.angle) && std::isfinite(fixture.x) && std::isfinite(fixture.y);
        if (fixture.vertices.empty()) return std::isfinite(fixture.radius) && fixture.radius > 0 &&
            std::isfinite(fixture.x) && std::isfinite(fixture.y);
        const auto& points = fixture.vertices;
        if (fixture.kind != Fixture::Kind::Legacy)
            return (fixture.kind == Fixture::Kind::Edge ? points.size() == 2 : !points.empty()) &&
                std::all_of(points.begin(), points.end(), [](const Point& point) {
                    return std::isfinite(point.first) && std::isfinite(point.second);
                });
        if (points.size() < 2) return false;
        float winding = 0;
        for (size_t i = 0; i < points.size(); ++i) {
            const auto& a = points[i];
            const auto& b = points[(i + 1) % points.size()];
            const auto& c = points[(i + 2) % points.size()];
            if (!std::isfinite(a.first) || !std::isfinite(a.second) ||
                std::hypot(b.first - a.first, b.second - a.second) <= B2_FLT_EPSILON) return false;
            if (points.size() == 2) continue;
            const float cross = (b.first - a.first) * (c.second - b.second) -
                                (b.second - a.second) * (c.first - b.first);
            if (std::fabs(cross) < 1e-6f) continue;
            if (winding == 0) winding = cross;
            else if (cross * winding < 0) return false;
        }
        return points.size() == 2 || winding > 0;
    }
    static bool sameGeometry(const Fixture& a, const Fixture& b) {
        return a.kind == b.kind && a.vertices == b.vertices && a.x == b.x && a.y == b.y &&
            a.radius == b.radius && a.halfWidth == b.halfWidth && a.halfHeight == b.halfHeight &&
            a.angle == b.angle;
    }
    static bool sameJoint(const Joint& a, const Joint& b) {
        return a.type == b.type && a.a == b.a && a.b == b.b && a.ax == b.ax && a.ay == b.ay &&
            a.bx == b.bx && a.by == b.by &&
            (a.type == Joint::Type::Distance ? a.length == b.length : a.reference == b.reference);
    }
    static b2Fixture* createFixture(b2Body* body, const Fixture& fixture) {
        b2FixtureDef def;
        def.friction = fixture.friction;
        def.frictionForPlayer = fixture.frictionForPlayer;
        def.restitution = fixture.restitution;
        def.isSensor = fixture.sensor;
        def.isPlayer = fixture.player;
        def.filter.categoryBits = fixture.category;
        def.filter.maskBits = fixture.mask;
        def.filter.groupIndex = fixture.group;
        if (fixture.kind == Fixture::Kind::Box) {
            b2PolygonShape box;
            box.SetAsBox(fixture.halfWidth, fixture.halfHeight, b2Vec2(fixture.x, fixture.y), fixture.angle);
            def.shape = &box;
            b2Fixture* created = body->CreateFixture(&def);
            created->SetRestitutionDisabled(fixture.disableRestitution);
            return created;
        }
        if (fixture.vertices.empty()) {
            b2CircleShape circle;
            circle.m_p.Set(fixture.x, fixture.y);
            circle.m_radius = fixture.radius;
            def.shape = &circle;
            b2Fixture* created = body->CreateFixture(&def);
            created->SetRestitutionDisabled(fixture.disableRestitution);
            return created;
        }
        std::vector<b2Vec2> vertices;
        for (const auto& [x, y] : fixture.vertices) vertices.emplace_back(x, y);
        b2PolygonShape polygon;
        if (fixture.kind == Fixture::Kind::Edge ||
            (fixture.kind == Fixture::Kind::Legacy && vertices.size() == 2))
            polygon.SetAsEdge(vertices[0], vertices[1]);
        else polygon.Set(vertices.data(), (int32)vertices.size());
        def.shape = &polygon;
        b2Fixture* created = body->CreateFixture(&def);
        created->SetRestitutionDisabled(fixture.disableRestitution);
        return created;
    }

    ContactListener listener_;
    b2World world_;
    std::unordered_map<Id, BodyRecord> bodies_;
    std::unordered_map<Id, JointRecord> joints_;
    std::unordered_map<b2Fixture*, FixtureIdentity> fixtureIdentities_;
    std::unordered_map<b2Contact*, Contact> contacts_;
    const Contact* endingContact_ = nullptr;
    std::map<std::pair<Id, Id>, EntityPair> entityPairs_;
    std::uint32_t frame_ = 0;
    std::uint64_t nextContactSequence_ = 0;
};
