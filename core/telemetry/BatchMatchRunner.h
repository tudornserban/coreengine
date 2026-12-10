#pragma once

#include "DeterminismVerifier.h"
#include "GenomePolicy.h"
#include "MatchDigest.h"
#include "TraceEvent.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace CoreEngine
{
namespace Telemetry
{

struct BatchConfig
{
    uint32_t matchCount = 1;
    uint64_t baseSeed = 1;
    uint32_t topK = 1;
    uint32_t snapshotInterval = 4;
    bool verifyDeterminism = true;
    bool captureTelemetry = true;
    std::vector<uint32_t> playerIds{1, 2};
    std::vector<BotPolicy> policies;
    InvariantSampler sampler;
};

struct OutlierTrace
{
    std::string kind;
    uint64_t seed = 0;
    std::string failure;
    MatchDigest digest;
    std::vector<TraceEvent> trace;
};

struct BatchReport
{
    uint32_t matches = 0;
    uint32_t passed = 0;
    uint32_t failed = 0;
    std::vector<uint64_t> seeds;
    std::vector<MatchDigest> digests;
    std::vector<OutlierTrace> outliers;

    std::string ToJson() const;
};

using MatchFactory = std::function<std::unique_ptr<Session::IDeterministicMatch>()>;

// N seeded episodes. Plans come from BotPolicy genomes. Resolution is
// PlayMode::OfflineResolution (ResolveOffline). A null factory uses ReferenceMatch.
BatchReport RunBatch(const BatchConfig& config, MatchFactory factory = {});

}
}
