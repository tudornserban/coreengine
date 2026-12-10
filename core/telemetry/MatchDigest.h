#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace CoreEngine
{
namespace Telemetry
{

struct TurningPoint
{
    uint32_t tick = 0;
    std::string label;
};

// Compact end-of-episode summary. Serialized on its own. It is not part of
// CaptureCanonicalState / RestoreCanonicalState.
struct MatchDigest
{
    bool complete = false;
    int32_t winnerPlayerId = -1;
    uint64_t matchHash = 0;
    uint32_t tickCount = 0;
    uint32_t leadChangeCount = 0;
    float snowballIndex = 0.0f;
    uint32_t ticksAtDecidedState = 0;
    std::vector<TurningPoint> turningPoints;
    std::vector<std::pair<std::string, double>> metrics;

    std::string ToJson() const;
};

}
}
