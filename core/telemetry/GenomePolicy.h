#pragma once

#include "core/session/SessionTypes.h"

#include <array>
#include <cstdint>

namespace CoreEngine
{
namespace Telemetry
{

// Same width as CoreEngine::Genome so a caller can copy weights across.
// Offline batches speak DecisionPlan. BotPlayer::TrySpawn stays the live
// placement agent on RTSGameState; it is not called from this module.
struct GenomeWeights
{
    static constexpr int kSize = 6;
    std::array<float, kSize> weights{};
};

struct BotPolicy
{
    uint32_t playerId = 0;
    GenomeWeights genome;
};

// Every random draw comes from DeterministicRNG(matchSeed, playerId).
// maxTicks is the plan horizon (normally IDeterministicMatch::MaxTicks()).
Session::DecisionPlan BuildOfflinePlan(const BotPolicy& policy, uint64_t matchSeed, uint32_t maxTicks);

}
}
