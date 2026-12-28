#include <gtest/gtest.h>

#include "core/collision/CollisionSystem.h"
#include "core/collision/CollisionEvent.h"
#include "core/collision/ICollisionDetector.h"
#include "core/collision/ICollisionObserver.h"
#include "tests/TestHelpers/KinematicMockGameUnit.h"
#include "core/math/Vector2.h"
#include "tests/TestHelpers/MockGameUnit.h"

namespace {

class RecordingCollisionObserver : public ICollisionObserver {
public:
    void OnCollision(const CollisionEvent& event) override {
        ++eventCount;
        if (event.type == CollisionType::AGENT_AGENT) {
            ++agentAgentEventCount;
        }
        lastDamageModifier = event.damageModifier;
    }

    int eventCount = 0;
    int agentAgentEventCount = 0;
    float lastDamageModifier = 0.0f;
};

}  // namespace

TEST(CollisionSystemKinematicsGateTest, agent_agent_skips_when_either_side_lacks_iunit_kinematics) {
    CollisionSystem system;
    RecordingCollisionObserver observer;
    system.Subscribe(&observer);

    // Overlapping circles, far from map edges (edge detection can emit events even without kinematics).
    MockGameUnit a(Vector2(2000.0f, 2000.0f), 0, 10.0f, 100.0f);
    MockGameUnit b(Vector2(2015.0f, 2000.0f), 0, 10.0f, 100.0f);

    MapBounds bounds(Vector2(1000.0f, 1000.0f), Vector2(3000.0f, 3000.0f));
    std::vector<IGameUnit*> units = {&a, &b};

    system.ProcessCollisions(units, bounds);

    EXPECT_EQ(observer.eventCount, 0);
}

TEST(CollisionSystemKinematicsGateTest, map_edge_emits_for_mock_without_iunit_kinematics) {
    CollisionSystem system;
    RecordingCollisionObserver observer;
    system.Subscribe(&observer);

    // Past the left edge; MockGameUnit does not implement IUnitKinematics.
    MockGameUnit unit(Vector2(-5.0f, 50.0f), 0, 10.0f, 100.0f);

    MapBounds bounds(Vector2(0.0f, 0.0f), Vector2(100.0f, 100.0f));
    std::vector<IGameUnit*> units = {&unit};

    Vector2 posBefore = unit.GetPosition();
    system.ProcessCollisions(units, bounds);

    EXPECT_EQ(observer.eventCount, 1);
    EXPECT_FLOAT_EQ(observer.lastDamageModifier, unit.GetDamageModifier());
    EXPECT_EQ(unit.GetPosition().x, posBefore.x);
    EXPECT_EQ(unit.GetPosition().y, posBefore.y);
}

TEST(CollisionSystemKinematicsGateTest, map_edge_resolves_for_kinematic_unit) {
    CollisionSystem system;
    RecordingCollisionObserver observer;
    system.Subscribe(&observer);

    // Center left of the map so the circle sticks out past x=0 (map-edge contact).
    KinematicMockGameUnit unit(Vector2(-5.0f, 50.0f), 0, 10.0f, 100.0f);

    MapBounds bounds(Vector2(0.0f, 0.0f), Vector2(100.0f, 100.0f));
    std::vector<IGameUnit*> units = {&unit};

    system.ProcessCollisions(units, bounds);

    EXPECT_EQ(observer.eventCount, 1);
    EXPECT_FLOAT_EQ(observer.lastDamageModifier, unit.GetDamageModifier());
}

TEST(CollisionSystemKinematicsGateTest, iterative_correction_separates_three_corner_units_inside_bounds_without_duplicate_events) {
    CollisionSettings singleSettings;
    singleSettings.positionCorrectionIterations = 1;
    singleSettings.immunityFrames = 0;
    CollisionSystem singlePassSystem(singleSettings);

    CollisionSettings iterSettings;
    iterSettings.positionCorrectionIterations = 4;
    iterSettings.immunityFrames = 0;
    CollisionSystem system(iterSettings);
    RecordingCollisionObserver observer;
    system.Subscribe(&observer);

    auto makeTriplet = [](KinematicMockGameUnit& a, KinematicMockGameUnit& b, KinematicMockGameUnit& c) {
        a.SetEntityId(1); b.SetEntityId(2); c.SetEntityId(3);
        a.SetPositionCorrection(1.0f); b.SetPositionCorrection(1.0f); c.SetPositionCorrection(1.0f);
        a.SetRestitution(0.1f); b.SetRestitution(0.1f); c.SetRestitution(0.1f);
        a.SetVelocity(Vector2(20.0f, 0.0f));
        b.SetVelocity(Vector2(-20.0f, 0.0f));
        c.SetVelocity(Vector2(0.0f, -20.0f));
    };

    KinematicMockGameUnit ca(Vector2(12.0f, 12.0f), 0, 10.0f, 100.0f);
    KinematicMockGameUnit cb(Vector2(14.0f, 12.0f), 0, 10.0f, 100.0f);
    KinematicMockGameUnit cc(Vector2(13.0f, 14.0f), 0, 10.0f, 100.0f);
    makeTriplet(ca, cb, cc);

    KinematicMockGameUnit a(Vector2(12.0f, 12.0f), 0, 10.0f, 100.0f);
    KinematicMockGameUnit b(Vector2(14.0f, 12.0f), 0, 10.0f, 100.0f);
    KinematicMockGameUnit c(Vector2(13.0f, 14.0f), 0, 10.0f, 100.0f);
    makeTriplet(a, b, c);

    MapBounds bounds(Vector2(0.0f, 0.0f), Vector2(200.0f, 200.0f));
    std::vector<IGameUnit*> controlUnits = {&ca, &cb, &cc};
    std::vector<IGameUnit*> units = {&a, &b, &c};

    singlePassSystem.ProcessCollisions(controlUnits, bounds);
    system.ProcessCollisions(units, bounds);

    for (IGameUnit* unit : units) {
        EXPECT_GE(unit->GetPosition().x, 10.0f - 1e-3f);
        EXPECT_GE(unit->GetPosition().y, 10.0f - 1e-3f);
        EXPECT_LE(unit->GetPosition().x, 190.0f + 1e-3f);
        EXPECT_LE(unit->GetPosition().y, 190.0f + 1e-3f);
    }
    EXPECT_GE((a.GetPosition() - b.GetPosition()).Length(), 20.0f - 0.05f);
    EXPECT_GE((a.GetPosition() - c.GetPosition()).Length(), 20.0f - 0.05f);
    EXPECT_GE((b.GetPosition() - c.GetPosition()).Length(), 20.0f - 0.05f);
    // Immunity disabled: proves passes 2..4 do not emit duplicate agent-agent events.
    EXPECT_LE(observer.agentAgentEventCount, 3);
    // Velocities must match single-pass control: passes 2..4 apply zero extra impulses.
    EXPECT_FLOAT_EQ(a.GetVelocity().x, ca.GetVelocity().x);
    EXPECT_FLOAT_EQ(a.GetVelocity().y, ca.GetVelocity().y);
    EXPECT_FLOAT_EQ(b.GetVelocity().x, cb.GetVelocity().x);
    EXPECT_FLOAT_EQ(b.GetVelocity().y, cb.GetVelocity().y);
    EXPECT_FLOAT_EQ(c.GetVelocity().x, cc.GetVelocity().x);
    EXPECT_FLOAT_EQ(c.GetVelocity().y, cc.GetVelocity().y);
}
