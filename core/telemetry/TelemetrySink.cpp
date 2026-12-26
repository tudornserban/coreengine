#include "TelemetrySink.h"

#include <cmath>
#include <utility>

namespace CoreEngine
{
namespace Telemetry
{

TelemetrySink::TelemetrySink(std::size_t capacity)
    : trace_(capacity)
{
}

void TelemetrySink::SetEnabled(bool enabled)
{
    enabled_ = enabled;
}

void TelemetrySink::Reset()
{
    trace_.Clear();
    metrics_.clear();
    turningPoints_.clear();
    hasLeader_ = false;
    currentLeader_ = -1;
    leadChangeCount_ = 0;
    lastLeadChangeTick_ = 0;
    haveHash_ = false;
    lastHash_ = 0;
    hashStreak_ = 0;
    softLockLatched_ = false;
    idleStreak_ = 0;
    deadTimeLatched_ = false;
}

void TelemetrySink::AddTurningPoint(uint32_t tick, const char* label)
{
    if (turningPoints_.size() >= kMaxTurningPoints || label == nullptr)
    {
        return;
    }
    TurningPoint point;
    point.tick = tick;
    point.label = label;
    turningPoints_.push_back(std::move(point));
}

void TelemetrySink::Record(TraceEvent event)
{
    if (!enabled_)
    {
        return;
    }
    const uint32_t tick = event.tick;
    const TraceEventKind kind = event.kind;
    trace_.Push(std::move(event));
    const char* label = nullptr;
    switch (kind)
    {
    case TraceEventKind::EncirclementCollapse:
        label = "encirclement_collapse";
        break;
    case TraceEventKind::CombatOutcome:
        label = "combat_outcome";
        break;
    case TraceEventKind::SoftLockWindow:
        label = "soft_lock";
        break;
    case TraceEventKind::DeadTimeWindow:
        label = "dead_time";
        break;
    default:
        break;
    }
    if (label != nullptr)
    {
        AddTurningPoint(tick, label);
    }
}

bool TelemetrySink::SetMetric(const std::string& name, double value)
{
    if (!enabled_ || name.empty() || !std::isfinite(value))
    {
        return false;
    }
    const auto existing = metrics_.find(name);
    if (existing == metrics_.end() && metrics_.size() >= kMaxMetrics)
    {
        return false;
    }
    metrics_[name] = value;
    return true;
}

void TelemetrySink::ObserveLeader(uint32_t tick, int32_t leaderId, float /*margin*/)
{
    if (!enabled_ || leaderId < 0)
    {
        return;
    }
    if (!hasLeader_)
    {
        hasLeader_ = true;
        currentLeader_ = leaderId;
        lastLeadChangeTick_ = tick;
        return;
    }
    if (leaderId == currentLeader_)
    {
        return;
    }
    currentLeader_ = leaderId;
    lastLeadChangeTick_ = tick;
    ++leadChangeCount_;
    AddTurningPoint(tick, "lead_change");
}

void TelemetrySink::ObserveTick(uint32_t tick, uint64_t stateHash, bool productive)
{
    if (!enabled_)
    {
        return;
    }

    if (!haveHash_)
    {
        haveHash_ = true;
        lastHash_ = stateHash;
        hashStreak_ = 1;
    }
    else if (stateHash == lastHash_)
    {
        ++hashStreak_;
        if (hashStreak_ == kSoftLockTicks && !softLockLatched_)
        {
            softLockLatched_ = true;
            TraceEvent event;
            event.tick = tick;
            event.kind = TraceEventKind::SoftLockWindow;
            event.magnitude = static_cast<float>(hashStreak_);
            event.name = "soft_lock";
            Record(event);
        }
    }
    else
    {
        lastHash_ = stateHash;
        hashStreak_ = 1;
        softLockLatched_ = false;
    }

    if (productive)
    {
        idleStreak_ = 0;
        deadTimeLatched_ = false;
        return;
    }

    ++idleStreak_;
    if (idleStreak_ == kDeadTimeTicks && !deadTimeLatched_)
    {
        deadTimeLatched_ = true;
        TraceEvent event;
        event.tick = tick;
        event.kind = TraceEventKind::DeadTimeWindow;
        event.magnitude = static_cast<float>(idleStreak_);
        event.name = "dead_time";
        Record(event);
    }
}

MatchDigest TelemetrySink::BuildDigest(const Session::MatchOutcome& outcome) const
{
    MatchDigest digest;
    digest.complete = outcome.complete;
    digest.winnerPlayerId = outcome.winnerPlayerId;
    digest.matchHash = outcome.stateHash;
    digest.tickCount = outcome.ticksSimulated;
    digest.leadChangeCount = leadChangeCount_;
    if (hasLeader_ && outcome.ticksSimulated >= lastLeadChangeTick_)
    {
        digest.ticksAtDecidedState = outcome.ticksSimulated - lastLeadChangeTick_;
    }
    if (outcome.ticksSimulated > 0)
    {
        digest.snowballIndex =
            static_cast<float>(digest.ticksAtDecidedState) / static_cast<float>(outcome.ticksSimulated);
    }
    digest.turningPoints = turningPoints_;
    digest.metrics.assign(metrics_.begin(), metrics_.end());
    return digest;
}

}
}
