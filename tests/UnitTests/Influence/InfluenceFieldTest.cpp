#include <gtest/gtest.h>
#include <cmath>
#include "core/influence/InfluenceFieldItem.h"
#include "core/influence/InfluenceFieldCalculator.h"
#include "core/influence/InfluenceFieldParameters.h"
#include "core/influence/TerritoryCalculator.h"
#include "tests/TestHelpers/MockGameUnit.h"

// ============================================================
// InfluenceFieldItem — factory methods and accessors
// ============================================================

TEST(InfluenceFieldItemTest, CreateAttractorType) {
    auto item = InfluenceFieldItem::CreateAttractor(Vector2(100.0f, 0.0f), 2.0f);
    EXPECT_EQ(item.GetInfluenceType(), InfluenceType::ATTRACTOR);
    EXPECT_FLOAT_EQ(item.GetImportance(), 2.0f);
    EXPECT_FLOAT_EQ(item.GetPosition().x, 100.0f);
}

TEST(InfluenceFieldItemTest, CreateRepulsorType) {
    auto item = InfluenceFieldItem::CreateRepulsor(Vector2(0.0f, 50.0f), 1.5f);
    EXPECT_EQ(item.GetInfluenceType(), InfluenceType::REPULSOR);
    EXPECT_FLOAT_EQ(item.GetImportance(), 1.5f);
}

TEST(InfluenceFieldItemTest, CreateEdgeType) {
    auto item = InfluenceFieldItem::CreateEdge(Vector2(0.0f, 0.0f));
    EXPECT_EQ(item.GetInfluenceType(), InfluenceType::EDGE);
}

TEST(InfluenceFieldItemTest, SetPosition) {
    InfluenceFieldItem item;
    item.SetPosition(Vector2(7.0f, 3.0f));
    EXPECT_FLOAT_EQ(item.GetPosition().x, 7.0f);
    EXPECT_FLOAT_EQ(item.GetPosition().y, 3.0f);
}

TEST(InfluenceFieldItemTest, SetVelocity) {
    InfluenceFieldItem item;
    item.SetVelocity(Vector2(1.0f, -1.0f));
    EXPECT_FLOAT_EQ(item.GetVelocity().x,  1.0f);
    EXPECT_FLOAT_EQ(item.GetVelocity().y, -1.0f);
}

TEST(InfluenceFieldItemTest, SetImportance) {
    InfluenceFieldItem item;
    item.SetImportance(5.0f);
    EXPECT_FLOAT_EQ(item.GetImportance(), 5.0f);
}

// ============================================================
// InfluenceFieldCalculator — directional sanity checks
// ============================================================

TEST(InfluenceFieldCalculatorTest, AttractorPullsAgentToward) {
    // Agent at origin, attractor to the right — force should be in +x direction
    Vector2 agentPos(0.0f, 0.0f);
    Vector2 agentVel(0.0f, 0.0f);
    auto attractor = InfluenceFieldItem::CreateAttractor(Vector2(300.0f, 0.0f), 1.0f);

    Vector2 force = InfluenceField::CalculateAttractorForce(agentPos, agentVel, attractor);
    EXPECT_GT(force.x, 0.0f);
}

TEST(InfluenceFieldCalculatorTest, RepulsorPushesAgentAway) {
    // Agent at (0,0), repulsor at (30,0) within default detection range — force in -x
    Vector2 agentPos(0.0f, 0.0f);
    Vector2 agentVel(0.0f, 0.0f);
    auto repulsor = InfluenceFieldItem::CreateRepulsor(Vector2(30.0f, 0.0f), 1.0f);

    Vector2 force = InfluenceField::CalculateRepulsorForce(agentPos, agentVel, repulsor);
    EXPECT_LT(force.x, 0.0f);
}

TEST(InfluenceFieldCalculatorTest, AttractorAtAgentPositionProducesZeroOrSmallForce) {
    Vector2 agentPos(100.0f, 100.0f);
    auto attractor = InfluenceFieldItem::CreateAttractor(Vector2(100.0f, 100.0f), 1.0f);
    Vector2 force = InfluenceField::CalculateAttractorForce(agentPos, Vector2::Zero(), attractor);
    // Distance == 0 should produce zero or near-zero force
    EXPECT_NEAR(force.Length(), 0.0f, 1.0f);
}

TEST(InfluenceFieldCalculatorTest, TotalForceClampedToMax) {
    Vector2 agentPos(0.0f, 0.0f);
    Vector2 agentVel(0.0f, 0.0f);
    float maxAccel = 50.0f;

    std::vector<InfluenceFieldItem> items;
    // Many strong attractors in the same direction
    for (int i = 0; i < 10; ++i)
        items.push_back(InfluenceFieldItem::CreateAttractor(Vector2(500.0f, 0.0f), 10.0f));

    Vector2 total = InfluenceField::CalculateTotalForce(agentPos, agentVel, items, maxAccel);
    EXPECT_LE(total.Length(), maxAccel + 1e-3f);
}

TEST(InfluenceFieldCalculatorTest, EmptyItemsProducesZeroForce) {
    Vector2 force = InfluenceField::CalculateTotalForce(
        Vector2(0.0f, 0.0f), Vector2(0.0f, 0.0f), {}, 300.0f);
    EXPECT_FLOAT_EQ(force.Length(), 0.0f);
}

TEST(InfluenceFieldCalculatorTest, RepulsorDefaultAttenuationMatchesKhatibFormula) {
    RepulsorParams params;
    params.RepulsorStrength = 100.0f;
    params.DetectionRange = 50.0f;
    params.DistanceAttenuation = 2.0f;
    auto repulsor = InfluenceFieldItem::CreateRepulsor(Vector2(20.0f, 0.0f), Vector2::Zero(), 1.0f, params);

    Vector2 force = InfluenceField::CalculateRepulsorForce(Vector2(0.0f, 0.0f), Vector2::Zero(), repulsor);
    const float expected = 100.0f * (1.0f / 20.0f - 1.0f / 50.0f) * (1.0f / 400.0f);
    EXPECT_LT(force.x, 0.0f);
    EXPECT_FLOAT_EQ(force.Length(), expected);
}

TEST(InfluenceFieldCalculatorTest, HigherDistanceAttenuationDropsOffMuchSharper) {
    RepulsorParams params;
    params.RepulsorStrength = 1.5e7f;
    params.DetectionRange = 36.0f;
    params.DistanceAttenuation = 5.0f;

    auto at = [&](float d) {
        auto item = InfluenceFieldItem::CreateRepulsor(Vector2(d, 0.0f), Vector2::Zero(), 0.5f, params);
        return InfluenceField::CalculateRepulsorForce(Vector2::Zero(), Vector2::Zero(), item);
    };

    const float f20 = at(20.0f).Length();
    const float f28 = at(28.0f).Length();
    const float f36 = at(36.0f).Length();
    EXPECT_GT(f20, 150.0f);
    EXPECT_LT(f28 / f20, 0.02f);
    EXPECT_FLOAT_EQ(f36, 0.0f);
}

TEST(InfluenceFieldCalculatorTest, DistanceAttenuationAppliesWithDynamicThreatAssessment) {
    auto evalRatio = [](float attenuation) {
        RepulsorParams params;
        params.RepulsorStrength = 1000.0f;
        params.DetectionRange = 50.0f;
        params.DistanceAttenuation = attenuation;
        params.DynamicThreatAssessment = true;
        params.MaxBrakingAcceleration = 200.0f;

        auto nearItem = InfluenceFieldItem::CreateRepulsor(Vector2(20.0f, 0.0f), Vector2::Zero(), 1.0f, params);
        auto farItem = InfluenceFieldItem::CreateRepulsor(Vector2(35.0f, 0.0f), Vector2::Zero(), 1.0f, params);
        Vector2 nearForce = InfluenceField::CalculateRepulsorForce(Vector2::Zero(), Vector2(20.0f, 0.0f), nearItem);
        Vector2 farForce = InfluenceField::CalculateRepulsorForce(Vector2::Zero(), Vector2(20.0f, 0.0f), farItem);
        EXPECT_LT(nearForce.x, 0.0f);
        EXPECT_LT(farForce.x, 0.0f);
        return farForce.Length() / nearForce.Length();
    };

    EXPECT_LT(evalRatio(5.0f), evalRatio(2.0f));
}

TEST(InfluenceFieldCalculatorTest, InvalidLowDistanceAttenuationClampsSafely) {
    for (float badAlpha : {0.0f, -3.0f}) {
        RepulsorParams params;
        params.RepulsorStrength = 100.0f;
        params.DetectionRange = 36.0f;
        params.DistanceAttenuation = badAlpha;
        auto item = InfluenceFieldItem::CreateRepulsor(Vector2(20.0f, 0.0f), Vector2::Zero(), 1.0f, params);

        Vector2 force = InfluenceField::CalculateRepulsorForce(Vector2::Zero(), Vector2::Zero(), item);
        EXPECT_TRUE(std::isfinite(force.x) && std::isfinite(force.y));
        EXPECT_LT(force.x, 0.0f);
    }
}

TEST(InfluenceFieldCalculatorTest, RepulsorDynamicThreatNearZeroAdjustedRemainsFinite) {
    RepulsorParams params;
    params.RepulsorStrength = 100.0f;
    params.DetectionRange = 50.0f;
    params.DistanceAttenuation = 5.0f;
    params.DynamicThreatAssessment = true;
    params.MaxBrakingAcceleration = 200.0f;

    // rho_m = 60^2 / (2 * 200) = 9.0, so adjusted = 1e-6 (far below 0.001f floor)
    auto item = InfluenceFieldItem::CreateRepulsor(Vector2(9.000001f, 0.0f), Vector2::Zero(), 1.0f, params);
    Vector2 force = InfluenceField::CalculateRepulsorForce(Vector2::Zero(), Vector2(60.0f, 0.0f), item);
    EXPECT_TRUE(std::isfinite(force.x));
    EXPECT_TRUE(std::isfinite(force.y));
    EXPECT_LT(force.x, 0.0f);
    EXPECT_FLOAT_EQ(force.y, 0.0f);
}

TEST(InfluenceFieldCalculatorTest, RepulsorExtremeDistanceAttenuationClampsOverflowFinitely) {
    RepulsorParams params;
    params.RepulsorStrength = 1.5e7f;
    params.DetectionRange = 36.0f;
    params.DistanceAttenuation = 8.0f;

    auto item = InfluenceFieldItem::CreateRepulsor(Vector2(0.001f, 0.0f), Vector2::Zero(), 0.5f, params);
    Vector2 force = InfluenceField::CalculateRepulsorForce(Vector2::Zero(), Vector2::Zero(), item);
    EXPECT_TRUE(std::isfinite(force.x));
    EXPECT_TRUE(std::isfinite(force.y));
    EXPECT_LT(force.x, 0.0f);
    EXPECT_FLOAT_EQ(force.y, 0.0f);
}

// ============================================================
// TerritoryCalculator
// ============================================================

TEST(TerritoryCalculatorTest, EqualUnitsYieldApproximatelyFiftyFifty) {
    TerritoryCalculator calc;
    TerritoryCalculator::Arena arena{1000.0f, 1000.0f};

    // Team 1 anchored on the left, team 2 on the right
    MockGameUnit t1(Vector2(100.0f, 500.0f), 1);
    MockGameUnit t2(Vector2(900.0f, 500.0f), 2);

    std::vector<IGameUnit*> units = {&t1, &t2};
    auto result = calc.Calculate(units, arena);

    EXPECT_NEAR(result.team1Pct, 50.0f, 10.0f);
    EXPECT_NEAR(result.team2Pct, 50.0f, 10.0f);
}

TEST(TerritoryCalculatorTest, AllUnitsTeam1OwnsAll) {
    TerritoryCalculator calc;
    TerritoryCalculator::Arena arena{1000.0f, 1000.0f};

    MockGameUnit t1a(Vector2(250.0f, 500.0f), 1);
    MockGameUnit t1b(Vector2(750.0f, 500.0f), 1);
    std::vector<IGameUnit*> units = {&t1a, &t1b};

    auto result = calc.Calculate(units, arena);
    EXPECT_FLOAT_EQ(result.team2Pct, 0.0f);
    EXPECT_NEAR(result.team1Pct, 100.0f, 1.0f);
}

TEST(TerritoryCalculatorTest, PercentagesSumToOneHundred) {
    TerritoryCalculator calc;
    TerritoryCalculator::Arena arena{500.0f, 500.0f};

    MockGameUnit t1(Vector2(100.0f, 250.0f), 1);
    MockGameUnit t2(Vector2(400.0f, 250.0f), 2);
    std::vector<IGameUnit*> units = {&t1, &t2};

    auto result = calc.Calculate(units, arena);
    EXPECT_NEAR(result.team1Pct + result.team2Pct, 100.0f, 1.0f);
}

TEST(TerritoryCalculatorTest, EmptyUnitListYieldZeroPercentages) {
    TerritoryCalculator calc;
    TerritoryCalculator::Arena arena{1000.0f, 1000.0f};
    auto result = calc.Calculate({}, arena);
    EXPECT_FLOAT_EQ(result.team1Pct, 0.0f);
    EXPECT_FLOAT_EQ(result.team2Pct, 0.0f);
}
