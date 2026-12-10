#include "GenomePolicy.h"

#include "core/math/DeterministicRNG.h"

namespace CoreEngine
{
namespace Telemetry
{
namespace
{

float Clamp01(float value)
{
    if (value < 0.0f)
    {
        return 0.0f;
    }
    if (value > 1.0f)
    {
        return 1.0f;
    }
    return value;
}

float UnitWeight(float weight)
{
    return Clamp01(0.5f + 0.5f * weight);
}

}

Session::DecisionPlan BuildOfflinePlan(const BotPolicy& policy, uint64_t matchSeed, uint32_t maxTicks)
{
    const uint64_t mixed = matchSeed ^ (static_cast<uint64_t>(policy.playerId) * 0x9E3779B97F4A7C15ull);
    DeterministicRNG rng(mixed);

    const float* weights = policy.genome.weights.data();
    const float combat = 0.15f + 0.70f * UnitWeight(weights[5]);
    const float move = 0.15f + 0.70f * UnitWeight(weights[0]);
    const float encircle = 0.05f + 0.40f * UnitWeight(weights[2]);
    const float idle = 0.05f + 0.50f * UnitWeight(weights[3]);
    const float sum = combat + move + encircle + idle;
    const int span = 4 + static_cast<int>(6.0f * (1.0f - UnitWeight(weights[1])));
    const int centerBias = static_cast<int>(weights[4] * 2.0f);

    Session::DecisionPlan plan;
    plan.playerId = policy.playerId;
    plan.commands.reserve(maxTicks);
    for (uint32_t tick = 0; tick < maxTicks; ++tick)
    {
        Session::PlayerCommand command;
        command.playerId = policy.playerId;
        command.tick = tick;
        const float roll = rng.NextFloat() * sum;
        if (roll < combat)
        {
            command.action = 2;
            command.x = rng.NextInt32(-span, span) + centerBias;
            command.y = 0;
        }
        else if (roll < combat + move)
        {
            command.action = 1;
            command.x = rng.NextInt32(-span, span) + centerBias;
            command.y = rng.NextInt32(-span, span);
        }
        else if (roll < combat + move + encircle)
        {
            command.action = 3;
            command.x = 0;
            command.y = 0;
        }
        else
        {
            command.action = 0;
        }
        plan.commands.push_back(command);
    }
    return plan;
}

}
}
