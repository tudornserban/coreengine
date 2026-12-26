#pragma once

#include <cstdint>
#include <string>

namespace CoreEngine
{
namespace Telemetry
{

// Tick-stamped facts a headless sweep can keep without writing them into a
// restorable snapshot. Canonical state stays free of this trace.
enum class TraceEventKind : uint8_t
{
    StateTransition = 1,
    TerritoryDelta = 2,
    EncirclementCollapse = 3,
    ResourceCharge = 4,
    CombatOutcome = 5,
    SoftLockWindow = 6,
    DeadTimeWindow = 7,
    Custom = 8
};

struct TraceEvent
{
    uint32_t tick = 0;
    TraceEventKind kind = TraceEventKind::Custom;
    int32_t actorId = 0;
    int32_t subjectId = 0;
    float magnitude = 0.0f;
    std::string name;
};

inline const char* ToString(TraceEventKind kind)
{
    switch (kind)
    {
    case TraceEventKind::StateTransition:
        return "state_transition";
    case TraceEventKind::TerritoryDelta:
        return "territory_delta";
    case TraceEventKind::EncirclementCollapse:
        return "encirclement_collapse";
    case TraceEventKind::ResourceCharge:
        return "resource_charge";
    case TraceEventKind::CombatOutcome:
        return "combat_outcome";
    case TraceEventKind::SoftLockWindow:
        return "soft_lock";
    case TraceEventKind::DeadTimeWindow:
        return "dead_time";
    case TraceEventKind::Custom:
        return "custom";
    }
    return "custom";
}

}
}
