#include "MatchDigest.h"

#include "JsonWriter.h"

namespace CoreEngine
{
namespace Telemetry
{

std::string MatchDigest::ToJson() const
{
    std::string out;
    out.reserve(256);
    out += "{\"complete\":";
    out += complete ? "true" : "false";
    out += ",\"winnerPlayerId\":";
    AppendJsonInt(out, winnerPlayerId);
    out += ",\"matchHash\":";
    AppendJsonString(out, std::to_string(matchHash));
    out += ",\"tickCount\":";
    AppendJsonUint(out, tickCount);
    out += ",\"leadChangeCount\":";
    AppendJsonUint(out, leadChangeCount);
    out += ",\"snowballIndex\":";
    AppendJsonNumber(out, snowballIndex);
    out += ",\"ticksAtDecidedState\":";
    AppendJsonUint(out, ticksAtDecidedState);
    out += ",\"turningPoints\":[";
    for (std::size_t i = 0; i < turningPoints.size(); ++i)
    {
        if (i > 0)
        {
            out += ',';
        }
        out += "{\"tick\":";
        AppendJsonUint(out, turningPoints[i].tick);
        out += ",\"label\":";
        AppendJsonString(out, turningPoints[i].label);
        out += '}';
    }
    out += "],\"metrics\":{";
    for (std::size_t i = 0; i < metrics.size(); ++i)
    {
        if (i > 0)
        {
            out += ',';
        }
        AppendJsonString(out, metrics[i].first);
        out += ':';
        AppendJsonNumber(out, metrics[i].second);
    }
    out += "}}";
    return out;
}

}
}
