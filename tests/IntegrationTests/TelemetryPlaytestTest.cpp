#include <gtest/gtest.h>

#include "core/ai_advanced/Genome.h"
#include "core/gamestate/RTSGameState.h"
#include "core/math/Vector2.h"
#include "core/telemetry/BatchMatchRunner.h"
#include "core/telemetry/GenomePolicy.h"
#include "core/telemetry/ReferenceMatch.h"
#include "core/telemetry/TelemetrySink.h"
#include "ffi/c_api.h"
#include "platform/null/NullInputReader.h"
#include "platform/null/NullRenderer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace
{

CoreEngine::Telemetry::ReferenceMatch* AsMatch(void* userdata)
{
    return static_cast<CoreEngine::Telemetry::ReferenceMatch*>(userdata);
}

extern "C" void PlaytestReset(void* userdata, uint64_t seed, const uint32_t* playerIds, int playerCount)
{
    std::vector<uint32_t> ids;
    if (playerIds != nullptr && playerCount > 0)
    {
        ids.assign(playerIds, playerIds + playerCount);
    }
    AsMatch(userdata)->Reset(seed, ids);
}

extern "C" void PlaytestApply(void* userdata, uint32_t playerId, uint32_t tick, uint32_t action, int32_t x, int32_t y)
{
    Session::PlayerCommand command;
    command.playerId = playerId;
    command.tick = tick;
    command.action = action;
    command.x = x;
    command.y = y;
    AsMatch(userdata)->Apply(command);
}

extern "C" void PlaytestStep(void* userdata)
{
    AsMatch(userdata)->Step();
}

extern "C" uint64_t PlaytestHash(void* userdata)
{
    return AsMatch(userdata)->StateHash();
}

extern "C" int PlaytestComplete(void* userdata)
{
    return AsMatch(userdata)->IsComplete() ? 1 : 0;
}

extern "C" void PlaytestOutcome(void* userdata, CE_MatchOutcomeView* out)
{
    const Session::MatchOutcome outcome = AsMatch(userdata)->Outcome();
    out->complete = outcome.complete ? 1 : 0;
    out->winnerPlayerId = outcome.winnerPlayerId;
    out->stateHash = outcome.stateHash;
    out->ticksSimulated = outcome.ticksSimulated;
    out->score0 = outcome.scores.empty() ? 0 : outcome.scores[0];
    out->score1 = outcome.scores.size() < 2 ? 0 : outcome.scores[1];
}

extern "C" uint32_t PlaytestMaxTicks(void* userdata)
{
    return AsMatch(userdata)->MaxTicks();
}

extern "C" int PlaytestSnapshot(void* userdata, uint8_t* buf, int bufSize)
{
    const std::vector<uint8_t> bytes = AsMatch(userdata)->Snapshot();
    if (buf == nullptr || bufSize <= 0)
    {
        return static_cast<int>(bytes.size());
    }
    if (static_cast<int>(bytes.size()) > bufSize)
    {
        return -1;
    }
    if (!bytes.empty())
    {
        std::memcpy(buf, bytes.data(), bytes.size());
    }
    return static_cast<int>(bytes.size());
}

extern "C" int PlaytestRestore(void* userdata, const uint8_t* buf, int length)
{
    if (buf == nullptr || length < 0)
    {
        return 0;
    }
    std::vector<uint8_t> bytes(buf, buf + length);
    return AsMatch(userdata)->Restore(bytes) ? 1 : 0;
}

extern "C" int PlaytestSample(
    void* userdata,
    uint32_t tick,
    CE_BodySample* bodies,
    int bodyCap,
    int* bodyCount,
    float* territory,
    int territoryCap,
    int* territoryCount)
{
    const CoreEngine::Telemetry::InvariantView view = AsMatch(userdata)->SampleInvariants(tick);
    if (bodyCount != nullptr)
    {
        *bodyCount = 0;
    }
    if (territoryCount != nullptr)
    {
        *territoryCount = 0;
    }
    if (bodies != nullptr && bodyCount != nullptr)
    {
        const int count = std::min(bodyCap, static_cast<int>(view.kinematics.size()));
        for (int i = 0; i < count; ++i)
        {
            bodies[i].x = view.kinematics[static_cast<std::size_t>(i)].x;
            bodies[i].y = view.kinematics[static_cast<std::size_t>(i)].y;
            bodies[i].vx = view.kinematics[static_cast<std::size_t>(i)].vx;
            bodies[i].vy = view.kinematics[static_cast<std::size_t>(i)].vy;
        }
        *bodyCount = count;
    }
    if (territory != nullptr && territoryCount != nullptr)
    {
        const int count = std::min(territoryCap, static_cast<int>(view.territoryShares.size()));
        for (int i = 0; i < count; ++i)
        {
            territory[i] = view.territoryShares[static_cast<std::size_t>(i)];
        }
        *territoryCount = count;
    }
    return 1;
}

}

TEST(TelemetryCanonical, DigestDoesNotEnterCaptureCanonicalState)
{
    RTSGameState state(Vector2(1600.0f, 900.0f), 4);
    const std::string before = state.CaptureCanonicalState();

    CoreEngine::Telemetry::TelemetrySink sink;
    sink.SetEnabled(true);
    EXPECT_TRUE(sink.SetMetric("custom_metric", 3.0));
    CoreEngine::Telemetry::TraceEvent event;
    event.kind = CoreEngine::Telemetry::TraceEventKind::CombatOutcome;
    event.name = "strike";
    sink.Record(event);
    Session::MatchOutcome outcome;
    outcome.complete = true;
    outcome.stateHash = 7;
    outcome.ticksSimulated = 2;
    const std::string json = sink.BuildDigest(outcome).ToJson();

    EXPECT_EQ(state.CaptureCanonicalState(), before);
    EXPECT_EQ(state.CanonicalStateHash(), state.CanonicalStateHash());
    EXPECT_EQ(before.find("custom_metric"), std::string::npos);
    EXPECT_NE(json.find("custom_metric"), std::string::npos);
}

TEST(TelemetryGenomeBridge, GenomeWeightsDriveOfflinePlans)
{
    CoreEngine::Genome genome;
    genome.weights = std::array<float, CoreEngine::GENOME_SIZE>{0.1f, -0.2f, 0.3f, -0.4f, 0.5f, 0.8f};
    CoreEngine::Telemetry::BotPolicy policy;
    policy.playerId = 1;
    policy.genome.weights = genome.weights;
    const Session::DecisionPlan plan = CoreEngine::Telemetry::BuildOfflinePlan(policy, 15, 8);
    EXPECT_EQ(plan.commands.size(), 8u);
    EXPECT_EQ(plan.playerId, 1u);
}

TEST(TelemetryHeadlessPlatform, NullAdapterSitsBesideBatchRunner)
{
    NullRenderer renderer;
    NullInputReader input;
    EXPECT_EQ(renderer.GetCurrentGameState(), nullptr);
    EXPECT_FALSE(input.IsMouseButtonDown(0));

    CoreEngine::Telemetry::BatchConfig config;
    config.matchCount = 1;
    config.baseSeed = 8;
    config.topK = 1;
    config.snapshotInterval = 8;
    const CoreEngine::Telemetry::BatchReport report = CoreEngine::Telemetry::RunBatch(config);
    EXPECT_EQ(report.failed, 0u);
    EXPECT_NE(report.ToJson().find("OfflineResolution"), std::string::npos);
}

TEST(TelemetryFfi, LiveEngineDigestDoesNotChangeDiagnosticJson)
{
    CE_Engine engine = ce_engine_create(1600.0f, 900.0f, 42);
    ASSERT_NE(engine, nullptr);
    char before[8192];
    ASSERT_GT(ce_snapshot_get_json(engine, before, static_cast<int>(sizeof(before))), 0);

    ce_telemetry_set_enabled(engine, 1);
    EXPECT_EQ(ce_telemetry_is_enabled(engine), 1);
    EXPECT_EQ(ce_telemetry_set_metric(engine, "pressure", 1.25), 1);

    char after[8192];
    ASSERT_GT(ce_snapshot_get_json(engine, after, static_cast<int>(sizeof(after))), 0);
    EXPECT_STREQ(before, after);

    for (int i = 0; i < 5; ++i)
    {
        EXPECT_EQ(ce_engine_update(engine, 1.0f / 30.0f), 1);
    }
    char digest[8192];
    const int written = ce_match_digest_json(engine, digest, static_cast<int>(sizeof(digest)));
    ASSERT_GT(written, 0);
    EXPECT_NE(std::string(digest).find("\"tickCount\":5"), std::string::npos);
    EXPECT_NE(std::string(digest).find("pressure"), std::string::npos);

    CE_InvariantReport invariants{};
    EXPECT_EQ(ce_determinism_verify(engine, 2, &invariants), 1);
    EXPECT_EQ(invariants.passed, 1);
    EXPECT_EQ(invariants.nonFiniteKinematics, 0);
    EXPECT_EQ(invariants.invalidTerritory, 0);
    EXPECT_EQ(ce_unit_count(engine), 0);

    ce_engine_destroy(engine);
}

TEST(TelemetryFfi, BatchAndVtableReportOfflineResolution)
{
    CE_BatchConfig config{};
    config.matchCount = 2;
    config.baseSeed = 20;
    config.topK = 1;
    config.snapshotInterval = 4;
    config.verifyDeterminism = 1;
    config.captureTelemetry = 1;
    config.genomeA[5] = 1.0f;
    config.genomeB[0] = 0.5f;

    char report[65536];
    const int bytes = ce_batch_run(&config, report, static_cast<int>(sizeof(report)));
    ASSERT_GT(bytes, 0);
    const std::string json(report);
    EXPECT_NE(json.find("OfflineResolution"), std::string::npos);
    EXPECT_NE(json.find("\"failed\":0"), std::string::npos);

    CoreEngine::Telemetry::ReferenceMatch match;
    CE_MatchOps ops{};
    ops.userdata = &match;
    ops.reset = PlaytestReset;
    ops.apply = PlaytestApply;
    ops.step = PlaytestStep;
    ops.state_hash = PlaytestHash;
    ops.is_complete = PlaytestComplete;
    ops.outcome = PlaytestOutcome;
    ops.max_ticks = PlaytestMaxTicks;
    ops.snapshot = PlaytestSnapshot;
    ops.restore = PlaytestRestore;
    ops.sample = PlaytestSample;

    char foreign[65536];
    const int foreignBytes = ce_batch_run_match(&ops, &config, foreign, static_cast<int>(sizeof(foreign)));
    ASSERT_GT(foreignBytes, 0);
    EXPECT_NE(std::string(foreign).find("\"failed\":0"), std::string::npos);
    EXPECT_STREQ(ce_ffi_version(), "1.5.0");
}
