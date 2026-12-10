#include <gtest/gtest.h>

#include "core/telemetry/BatchMatchRunner.h"
#include "core/telemetry/DeterminismVerifier.h"
#include "core/telemetry/EventTraceBuffer.h"
#include "core/telemetry/GenomePolicy.h"
#include "core/telemetry/ReferenceMatch.h"
#include "core/telemetry/TelemetrySink.h"

#include "core/session/OfflineResolver.h"

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

using namespace CoreEngine::Telemetry;

namespace
{

class HiddenCounterMatch final : public Session::IDeterministicMatch
{
public:
    void Reset(uint64_t seed, const std::vector<uint32_t>&) override
    {
        seed_ = seed;
        tick_ = 0;
        hidden_ = 0;
    }

    void Apply(const Session::PlayerCommand&) override {}

    void Step() override
    {
        ++tick_;
        ++hidden_;
    }

    uint64_t StateHash() const override
    {
        return seed_ ^ (static_cast<uint64_t>(tick_) << 1) ^ (static_cast<uint64_t>(hidden_) << 17);
    }

    bool IsComplete() const override { return tick_ >= 4; }

    Session::MatchOutcome Outcome() const override
    {
        Session::MatchOutcome outcome;
        outcome.complete = IsComplete();
        outcome.winnerPlayerId = 1;
        outcome.stateHash = StateHash();
        outcome.ticksSimulated = tick_;
        return outcome;
    }

    uint32_t MaxTicks() const override { return 4; }

    std::vector<uint8_t> Snapshot() const override
    {
        return {static_cast<uint8_t>(tick_), 0, 0, 0};
    }

    bool Restore(const std::vector<uint8_t>& bytes) override
    {
        if (bytes.size() != 4)
        {
            return false;
        }
        tick_ = bytes[0];
        hidden_ = 0;
        return true;
    }

private:
    uint64_t seed_ = 0;
    uint32_t tick_ = 0;
    uint32_t hidden_ = 0;
};

class RejectRestoreMatch final : public Session::IDeterministicMatch
{
public:
    void Reset(uint64_t, const std::vector<uint32_t>&) override { tick_ = 0; }
    void Apply(const Session::PlayerCommand&) override {}
    void Step() override { ++tick_; }
    uint64_t StateHash() const override { return tick_; }
    bool IsComplete() const override { return tick_ >= 3; }
    Session::MatchOutcome Outcome() const override
    {
        Session::MatchOutcome outcome;
        outcome.complete = IsComplete();
        outcome.stateHash = StateHash();
        outcome.ticksSimulated = tick_;
        return outcome;
    }
    uint32_t MaxTicks() const override { return 3; }
    std::vector<uint8_t> Snapshot() const override { return {9, 9, 9, 9}; }
    bool Restore(const std::vector<uint8_t>&) override { return false; }

private:
    uint32_t tick_ = 0;
};

std::vector<Session::DecisionPlan> PlansFor(uint64_t seed, uint32_t ticks)
{
    BotPolicy aggressive;
    aggressive.playerId = 1;
    aggressive.genome.weights[5] = 1.0f;
    BotPolicy territorial;
    territorial.playerId = 2;
    territorial.genome.weights[0] = 1.0f;
    return {BuildOfflinePlan(aggressive, seed, ticks), BuildOfflinePlan(territorial, seed, ticks)};
}

}

TEST(TelemetrySink, DisabledDropsEventsAndDigestStillReportsOutcome)
{
    TelemetrySink sink(8);
    TraceEvent event;
    event.name = "ignored";
    event.kind = TraceEventKind::CombatOutcome;
    for (int i = 0; i < 20; ++i)
    {
        sink.Record(event);
        sink.ObserveLeader(static_cast<uint32_t>(i), 1, 1.0f);
        sink.ObserveTick(static_cast<uint32_t>(i), 1, false);
    }
    EXPECT_FALSE(sink.SetMetric("alpha", 1.0));
    EXPECT_EQ(sink.Trace().Size(), 0u);

    Session::MatchOutcome outcome;
    outcome.complete = true;
    outcome.winnerPlayerId = 2;
    outcome.stateHash = 99;
    outcome.ticksSimulated = 4;
    const MatchDigest digest = sink.BuildDigest(outcome);
    EXPECT_EQ(digest.matchHash, 99u);
    EXPECT_EQ(digest.leadChangeCount, 0u);
    EXPECT_EQ(digest.tickCount, 4u);
    EXPECT_NE(digest.ToJson().find("\"matchHash\":\"99\""), std::string::npos);
}

TEST(TelemetrySink, LeadChangeSnowballAndSortedMetrics)
{
    TelemetrySink sink;
    sink.SetEnabled(true);
    EXPECT_TRUE(sink.SetMetric("zeta", 2.0));
    EXPECT_TRUE(sink.SetMetric("alpha", 1.5));
    EXPECT_FALSE(sink.SetMetric("", 1.0));
    sink.ObserveLeader(0, 1, 0.2f);
    sink.ObserveLeader(2, 2, 0.4f);

    Session::MatchOutcome outcome;
    outcome.complete = true;
    outcome.winnerPlayerId = 2;
    outcome.stateHash = 99;
    outcome.ticksSimulated = 4;
    const MatchDigest digest = sink.BuildDigest(outcome);
    EXPECT_EQ(digest.leadChangeCount, 1u);
    EXPECT_EQ(digest.ticksAtDecidedState, 2u);
    EXPECT_FLOAT_EQ(digest.snowballIndex, 0.5f);

    const std::string json = digest.ToJson();
    const auto alpha = json.find("\"alpha\"");
    const auto zeta = json.find("\"zeta\"");
    EXPECT_NE(alpha, std::string::npos);
    EXPECT_LT(alpha, zeta);
    EXPECT_NE(json.find("\"label\":\"lead_change\""), std::string::npos);
}

TEST(EventTraceBuffer, OverwritesOldest)
{
    EventTraceBuffer buffer(2);
    for (const char* name : {"a", "b", "c"})
    {
        TraceEvent event;
        event.name = name;
        buffer.Push(event);
    }
    const auto items = buffer.Chronological();
    ASSERT_EQ(items.size(), 2u);
    EXPECT_EQ(items[0].name, "b");
    EXPECT_EQ(items[1].name, "c");
}

TEST(TelemetrySink, SoftLockAndDeadTimeWindows)
{
    TelemetrySink soft;
    soft.SetEnabled(true);
    for (uint32_t tick = 0; tick < 4; ++tick)
    {
        soft.ObserveTick(tick, 5, true);
    }
    bool sawLock = false;
    for (const TraceEvent& event : soft.Trace().Chronological())
    {
        sawLock = sawLock || event.kind == TraceEventKind::SoftLockWindow;
    }
    EXPECT_TRUE(sawLock);

    TelemetrySink idle;
    idle.SetEnabled(true);
    for (uint32_t tick = 0; tick < 4; ++tick)
    {
        idle.ObserveTick(tick, tick + 1, false);
    }
    bool sawDead = false;
    for (const TraceEvent& event : idle.Trace().Chronological())
    {
        sawDead = sawDead || event.kind == TraceEventKind::DeadTimeWindow;
    }
    EXPECT_TRUE(sawDead);
}

TEST(GenomePolicy, PlansUseDeterministicRngNotSrand)
{
    BotPolicy policy;
    policy.playerId = 1;
    policy.genome.weights[5] = 1.0f;
    std::srand(1);
    const Session::DecisionPlan first = BuildOfflinePlan(policy, 7, 8);
    std::srand(99);
    const Session::DecisionPlan second = BuildOfflinePlan(policy, 7, 8);
    ASSERT_EQ(first.commands.size(), second.commands.size());
    for (std::size_t i = 0; i < first.commands.size(); ++i)
    {
        EXPECT_EQ(first.commands[i].action, second.commands[i].action);
        EXPECT_EQ(first.commands[i].x, second.commands[i].x);
        EXPECT_EQ(first.commands[i].y, second.commands[i].y);
    }

    BotPolicy passive = policy;
    passive.genome.weights[5] = -1.0f;
    const Session::DecisionPlan other = BuildOfflinePlan(passive, 7, 8);
    bool differs = false;
    for (std::size_t i = 0; i < first.commands.size() && i < other.commands.size(); ++i)
    {
        differs = differs || first.commands[i].action != other.commands[i].action;
    }
    EXPECT_TRUE(differs);
}

TEST(ReferenceMatch, RestoreRejectsJunkAndRoundTrips)
{
    ReferenceMatch match;
    match.Reset(1, {1, 2});
    const uint64_t hash = match.StateHash();
    EXPECT_FALSE(match.Restore({1, 2, 3}));
    EXPECT_EQ(match.StateHash(), hash);

    const std::vector<uint8_t> blob = match.Snapshot();
    match.Step();
    EXPECT_NE(match.StateHash(), hash);
    EXPECT_TRUE(match.Restore(blob));
    EXPECT_EQ(match.StateHash(), hash);
}

TEST(DeterminismVerifier, ReferenceMatchMatchesOfflineResolution)
{
    ReferenceMatch match;
    const std::vector<uint32_t> ids{1, 2};
    const auto plans = PlansFor(3, match.MaxTicks());
    const DeterminismReport report = VerifyDeterminism(match, 3, ids, plans, 4);
    EXPECT_TRUE(report.passed) << report.failure;
    EXPECT_FALSE(report.nonFiniteKinematics);
    EXPECT_FALSE(report.invalidTerritory);

    ReferenceMatch other;
    const Session::MatchOutcome outcome = Session::ResolveOffline(other, 3, ids, plans);
    EXPECT_EQ(report.finalHash, outcome.stateHash);
    EXPECT_EQ(report.ticks, outcome.ticksSimulated);
}

TEST(DeterminismVerifier, RollbackHashAndRejectedRestoreFail)
{
    HiddenCounterMatch diverges;
    const DeterminismReport diverged = VerifyDeterminism(diverges, 1, {1}, {}, 2);
    EXPECT_FALSE(diverged.passed);
    EXPECT_NE(diverged.failure.find("rollback"), std::string::npos);

    RejectRestoreMatch rejected;
    const DeterminismReport restoreFailed = VerifyDeterminism(rejected, 1, {1}, {}, 1);
    EXPECT_FALSE(restoreFailed.passed);
    EXPECT_NE(restoreFailed.failure.find("restore rejected"), std::string::npos);
}

TEST(DeterminismVerifier, NonFiniteKinematicsAndTerritoryTotalsFail)
{
    ReferenceMatch match;
    const std::vector<uint32_t> ids{1, 2};
    const auto plans = PlansFor(5, match.MaxTicks());
    const DeterminismReport nan = VerifyDeterminism(match, 5, ids, plans, 4,
        [](const Session::IDeterministicMatch&, uint32_t) {
            InvariantView view;
            InvariantView::Body body;
            body.x = NAN;
            view.kinematics.push_back(body);
            return view;
        });
    EXPECT_FALSE(nan.passed);
    EXPECT_TRUE(nan.nonFiniteKinematics);

    ReferenceMatch territory;
    const DeterminismReport badTotal = VerifyDeterminism(territory, 5, ids, plans, 4,
        [](const Session::IDeterministicMatch&, uint32_t) {
            InvariantView view;
            view.territoryShares = {0.8f, 0.8f};
            view.expectedTerritoryTotal = 1.0f;
            view.territoryEpsilon = 1.0e-3f;
            return view;
        });
    EXPECT_FALSE(badTotal.passed);
    EXPECT_TRUE(badTotal.invalidTerritory);
}

TEST(BatchMatchRunner, OfflineResolutionReportAndOutliers)
{
    BatchConfig config;
    config.matchCount = 3;
    config.baseSeed = 11;
    config.topK = 1;
    config.snapshotInterval = 4;
    config.captureTelemetry = true;
    config.verifyDeterminism = true;
    BotPolicy aggressive;
    aggressive.playerId = 1;
    aggressive.genome.weights[5] = 1.0f;
    BotPolicy territorial;
    territorial.playerId = 2;
    territorial.genome.weights[0] = 1.0f;
    config.policies = {aggressive, territorial};

    const BatchReport report = RunBatch(config);
    EXPECT_EQ(report.matches, 3u);
    EXPECT_EQ(report.failed, 0u);
    EXPECT_EQ(report.passed, 3u);
    EXPECT_NE(report.digests[0].matchHash, report.digests[1].matchHash);

    const std::string json = report.ToJson();
    EXPECT_NE(json.find("OfflineResolution"), std::string::npos);
    bool sawComeback = false;
    bool sawStalemate = false;
    for (const OutlierTrace& outlier : report.outliers)
    {
        sawComeback = sawComeback || outlier.kind == "closest_comeback";
        sawStalemate = sawStalemate || outlier.kind == "longest_stalemate";
        EXPECT_FALSE(outlier.digest.ToJson().empty());
    }
    EXPECT_TRUE(sawComeback);
    EXPECT_TRUE(sawStalemate);
}

TEST(BatchMatchRunner, InvariantFailureIsAnOutlier)
{
    BatchConfig config;
    config.matchCount = 1;
    config.baseSeed = 2;
    config.topK = 1;
    config.sampler = [](const Session::IDeterministicMatch&, uint32_t) {
        InvariantView view;
        view.territoryShares = {2.0f};
        view.expectedTerritoryTotal = 1.0f;
        view.territoryEpsilon = 1.0e-3f;
        return view;
    };
    const BatchReport report = RunBatch(config);
    EXPECT_EQ(report.failed, 1u);
    ASSERT_FALSE(report.outliers.empty());
    EXPECT_EQ(report.outliers.front().kind, "invariant_failure");
    EXPECT_NE(report.outliers.front().failure.find("territory"), std::string::npos);
}
