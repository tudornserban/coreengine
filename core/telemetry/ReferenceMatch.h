#pragma once

#include "DeterminismVerifier.h"
#include "TelemetrySink.h"

#include "core/math/DeterministicRNG.h"
#include "core/session/IDeterministicMatch.h"

#include <cstdint>
#include <vector>

namespace CoreEngine
{
namespace Telemetry
{

// Headless two-sided match used when a game does not supply IDeterministicMatch.
// Positions, charges, and combat rolls stay inside this object. The optional
// sink is not read back by Snapshot or StateHash.
class ReferenceMatch final : public Session::IDeterministicMatch, public ITelemetryHost, public IInvariantSource
{
public:
    static constexpr uint32_t kDefaultMaxTicks = 16;

    void SetTelemetrySink(TelemetrySink* sink) override;

    void Reset(uint64_t seed, const std::vector<uint32_t>& playerIds) override;
    void Apply(const Session::PlayerCommand& command) override;
    void Step() override;
    uint64_t StateHash() const override;
    bool IsComplete() const override;
    Session::MatchOutcome Outcome() const override;
    uint32_t MaxTicks() const override;
    std::vector<uint8_t> Snapshot() const override;
    bool Restore(const std::vector<uint8_t>& bytes) override;

    InvariantView SampleInvariants(uint32_t tick) const override;

private:
    struct Player
    {
        uint32_t id = 0;
        uint32_t charges = 0;
        bool armed = false;
        float hp = 100.0f;
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float territory = 0.0f;
    };

    void RecomputeTerritory();
    int LeaderId(float* margin) const;
    Player* FindPlayer(uint32_t id);

    uint64_t seed_ = 0;
    DeterministicRNG rng_{0};
    uint32_t tick_ = 0;
    uint32_t maxTicks_ = kDefaultMaxTicks;
    int previousLeader_ = -2;
    bool productive_ = false;
    std::vector<Player> players_;
    TelemetrySink* sink_ = nullptr;
};

}
}
