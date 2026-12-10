#include "BatchMatchRunner.h"

#include "JsonWriter.h"
#include "ReferenceMatch.h"
#include "TelemetrySink.h"

#include "core/session/OfflineResolver.h"

#include <algorithm>
#include <utility>

namespace CoreEngine
{
namespace Telemetry
{
namespace
{

const BotPolicy* FindPolicy(const std::vector<BotPolicy>& policies, uint32_t playerId)
{
    for (const BotPolicy& policy : policies)
    {
        if (policy.playerId == playerId)
        {
            return &policy;
        }
    }
    return nullptr;
}

std::vector<Session::DecisionPlan> PlansFor(
    const BatchConfig& config,
    const std::vector<uint32_t>& playerIds,
    uint64_t seed,
    uint32_t maxTicks)
{
    std::vector<Session::DecisionPlan> plans;
    plans.reserve(playerIds.size());
    for (uint32_t playerId : playerIds)
    {
        BotPolicy policy;
        policy.playerId = playerId;
        if (const BotPolicy* found = FindPolicy(config.policies, playerId))
        {
            policy = *found;
            policy.playerId = playerId;
        }
        plans.push_back(BuildOfflinePlan(policy, seed, maxTicks));
    }
    return plans;
}

uint32_t DecisionTick(const MatchDigest& digest)
{
    if (digest.tickCount >= digest.ticksAtDecidedState)
    {
        return digest.tickCount - digest.ticksAtDecidedState;
    }
    return digest.tickCount;
}

float StalemateScore(const MatchDigest& digest)
{
    if (digest.winnerPlayerId < 0)
    {
        return 1000.0f + static_cast<float>(digest.tickCount);
    }
    return (1.0f - digest.snowballIndex) * static_cast<float>(digest.tickCount);
}

struct Row
{
    uint64_t seed = 0;
    MatchDigest digest;
    std::vector<TraceEvent> trace;
    bool failed = false;
    std::string failure;
};

void AppendTraceJson(std::string& out, const std::vector<TraceEvent>& trace)
{
    out += '[';
    for (std::size_t i = 0; i < trace.size(); ++i)
    {
        if (i > 0)
        {
            out += ',';
        }
        const TraceEvent& event = trace[i];
        out += "{\"tick\":";
        AppendJsonUint(out, event.tick);
        out += ",\"kind\":";
        AppendJsonString(out, ToString(event.kind));
        out += ",\"actor\":";
        AppendJsonInt(out, event.actorId);
        out += ",\"subject\":";
        AppendJsonInt(out, event.subjectId);
        out += ",\"magnitude\":";
        AppendJsonNumber(out, event.magnitude);
        out += ",\"name\":";
        AppendJsonString(out, event.name);
        out += '}';
    }
    out += ']';
}

template <typename Score>
void TakeTop(std::vector<OutlierTrace>& outliers, std::vector<Row*> rows, uint32_t topK, const char* kind, Score score)
{
    if (topK == 0 || rows.empty())
    {
        return;
    }
    std::stable_sort(rows.begin(), rows.end(), [&](const Row* left, const Row* right) {
        const auto leftScore = score(*left);
        const auto rightScore = score(*right);
        if (leftScore != rightScore)
        {
            return leftScore > rightScore;
        }
        return left->seed < right->seed;
    });
    const std::size_t count = std::min<std::size_t>(topK, rows.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        OutlierTrace outlier;
        outlier.kind = kind;
        outlier.seed = rows[i]->seed;
        outlier.failure = rows[i]->failure;
        outlier.digest = rows[i]->digest;
        outlier.trace = rows[i]->trace;
        outliers.push_back(std::move(outlier));
    }
}

}

std::string BatchReport::ToJson() const
{
    std::string out;
    out += "{\"playMode\":";
    AppendJsonString(out, Session::ToString(Session::PlayMode::OfflineResolution));
    out += ",\"matches\":";
    AppendJsonUint(out, matches);
    out += ",\"passed\":";
    AppendJsonUint(out, passed);
    out += ",\"failed\":";
    AppendJsonUint(out, failed);
    out += ",\"digests\":[";
    for (std::size_t i = 0; i < digests.size(); ++i)
    {
        if (i > 0)
        {
            out += ',';
        }
        out += digests[i].ToJson();
    }
    out += "],\"outliers\":[";
    for (std::size_t i = 0; i < outliers.size(); ++i)
    {
        if (i > 0)
        {
            out += ',';
        }
        const OutlierTrace& outlier = outliers[i];
        out += "{\"kind\":";
        AppendJsonString(out, outlier.kind);
        out += ",\"seed\":";
        AppendJsonUint(out, outlier.seed);
        out += ",\"failure\":";
        AppendJsonString(out, outlier.failure);
        out += ",\"digest\":";
        out += outlier.digest.ToJson();
        out += ",\"trace\":";
        AppendTraceJson(out, outlier.trace);
        out += '}';
    }
    out += "]}";
    return out;
}

BatchReport RunBatch(const BatchConfig& config, MatchFactory factory)
{
    if (!factory)
    {
        factory = []() { return std::make_unique<ReferenceMatch>(); };
    }

    std::vector<uint32_t> playerIds = config.playerIds.empty() ? std::vector<uint32_t>{1, 2} : config.playerIds;
    BatchReport report;
    std::vector<Row> rows;
    rows.reserve(config.matchCount);

    for (uint32_t index = 0; index < config.matchCount; ++index)
    {
        const uint64_t seed = config.baseSeed + static_cast<uint64_t>(index);
        std::unique_ptr<Session::IDeterministicMatch> match = factory();
        Row row;
        row.seed = seed;
        if (!match)
        {
            row.failed = true;
            row.failure = "factory returned null";
            rows.push_back(std::move(row));
            continue;
        }

        const uint32_t maxTicks = match->MaxTicks();
        const std::vector<Session::DecisionPlan> plans = PlansFor(config, playerIds, seed, maxTicks);

        uint64_t verifiedHash = 0;
        bool haveVerifiedHash = false;
        if (config.verifyDeterminism)
        {
            const DeterminismReport checked =
                VerifyDeterminism(*match, seed, playerIds, plans, config.snapshotInterval, config.sampler);
            if (!checked.passed)
            {
                row.failed = true;
                row.failure = checked.failure;
            }
            else
            {
                verifiedHash = checked.finalHash;
                haveVerifiedHash = true;
            }
        }

        TelemetrySink sink;
        sink.SetEnabled(config.captureTelemetry);
        if (config.captureTelemetry)
        {
            if (auto* host = dynamic_cast<ITelemetryHost*>(match.get()))
            {
                host->SetTelemetrySink(&sink);
            }
        }

        const Session::MatchOutcome outcome = Session::ResolveOffline(*match, seed, playerIds, plans);
        if (config.captureTelemetry)
        {
            if (auto* host = dynamic_cast<ITelemetryHost*>(match.get()))
            {
                host->SetTelemetrySink(nullptr);
            }
        }
        row.digest = sink.BuildDigest(outcome);
        row.trace = sink.Trace().Chronological();
        if (haveVerifiedHash && outcome.stateHash != verifiedHash)
        {
            row.failed = true;
            row.failure = "offline hash diverged from verifier";
        }
        rows.push_back(std::move(row));
    }

    report.matches = static_cast<uint32_t>(rows.size());
    for (const Row& row : rows)
    {
        report.seeds.push_back(row.seed);
        report.digests.push_back(row.digest);
        if (row.failed)
        {
            ++report.failed;
        }
        else
        {
            ++report.passed;
        }
    }

    std::vector<Row*> failed;
    std::vector<Row*> decided;
    std::vector<Row*> everyone;
    for (Row& row : rows)
    {
        everyone.push_back(&row);
        if (row.failed)
        {
            failed.push_back(&row);
        }
        if (row.digest.winnerPlayerId >= 0)
        {
            decided.push_back(&row);
        }
    }

    TakeTop(report.outliers, failed, config.topK, "invariant_failure", [](const Row& row) {
        return ~row.seed;
    });
    TakeTop(report.outliers, decided, config.topK, "fastest_stomp", [](const Row& row) {
        const uint32_t decision = DecisionTick(row.digest);
        return (static_cast<uint64_t>(1000000u - std::min<uint32_t>(decision, 1000000u)) << 20)
            + (1000000u - std::min<uint32_t>(row.digest.tickCount, 1000000u));
    });
    TakeTop(report.outliers, everyone, config.topK, "closest_comeback", [](const Row& row) {
        return (static_cast<uint64_t>(row.digest.leadChangeCount) << 32) + DecisionTick(row.digest);
    });
    TakeTop(report.outliers, everyone, config.topK, "longest_stalemate", [](const Row& row) {
        return StalemateScore(row.digest);
    });
    return report;
}

}
}
