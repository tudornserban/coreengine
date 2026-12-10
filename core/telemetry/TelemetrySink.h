#pragma once

#include "EventTraceBuffer.h"
#include "MatchDigest.h"

#include "core/session/SessionTypes.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace CoreEngine
{
namespace Telemetry
{

// Opt-in collector. Record, ObserveLeader, ObserveTick, and SetMetric return
// immediately while disabled so a live match pays one predictable branch.
class TelemetrySink
{
public:
    static constexpr std::size_t kDefaultCapacity = 256;
    static constexpr std::size_t kMaxMetrics = 32;
    static constexpr std::size_t kMaxTurningPoints = 8;
    static constexpr uint32_t kSoftLockTicks = 4;
    static constexpr uint32_t kDeadTimeTicks = 4;

    explicit TelemetrySink(std::size_t capacity = kDefaultCapacity);

    void SetEnabled(bool enabled);
    bool IsEnabled() const { return enabled_; }

    void Reset();

    void Record(TraceEvent event);
    bool SetMetric(const std::string& name, double value);
    void ObserveLeader(uint32_t tick, int32_t leaderId, float margin);
    void ObserveTick(uint32_t tick, uint64_t stateHash, bool productive);

    const EventTraceBuffer& Trace() const { return trace_; }
    MatchDigest BuildDigest(const Session::MatchOutcome& outcome) const;

private:
    void AddTurningPoint(uint32_t tick, const char* label);

    bool enabled_ = false;
    EventTraceBuffer trace_;
    std::map<std::string, double> metrics_;
    std::vector<TurningPoint> turningPoints_;

    bool hasLeader_ = false;
    int32_t currentLeader_ = -1;
    uint32_t leadChangeCount_ = 0;
    uint32_t lastLeadChangeTick_ = 0;

    bool haveHash_ = false;
    uint64_t lastHash_ = 0;
    uint32_t hashStreak_ = 0;
    bool softLockLatched_ = false;
    uint32_t idleStreak_ = 0;
    bool deadTimeLatched_ = false;
};

// Matches that want a sink attached without the harness knowing their type.
class ITelemetryHost
{
public:
    virtual ~ITelemetryHost() = default;
    virtual void SetTelemetrySink(TelemetrySink* sink) = 0;
};

}
}
