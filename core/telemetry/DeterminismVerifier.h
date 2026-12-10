#pragma once

#include "core/session/IDeterministicMatch.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace CoreEngine
{
namespace Telemetry
{

struct InvariantView
{
    struct Body
    {
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
    };

    std::vector<Body> kinematics;
    std::vector<float> territoryShares;
    float expectedTerritoryTotal = 1.0f;
    float territoryEpsilon = 1.0e-3f;
};

using InvariantSampler = std::function<InvariantView(const Session::IDeterministicMatch& match, uint32_t tick)>;

class IInvariantSource
{
public:
    virtual ~IInvariantSource() = default;
    virtual InvariantView SampleInvariants(uint32_t tick) const = 0;
};

struct DeterminismReport
{
    bool passed = false;
    uint64_t finalHash = 0;
    uint32_t ticks = 0;
    bool nonFiniteKinematics = false;
    bool invalidTerritory = false;
    std::string failure;
};

// Runs the offline command schedule twice from Reset, then restores every
// checkpoint and resimulates. Final hashes must match. A sampler (or an
// IInvariantSource match) supplies kinematics and territory totals.
DeterminismReport VerifyDeterminism(
    Session::IDeterministicMatch& match,
    uint64_t seed,
    const std::vector<uint32_t>& playerIds,
    const std::vector<Session::DecisionPlan>& plans,
    uint32_t snapshotInterval,
    const InvariantSampler& sampler = {});

}
}
