#pragma once

#include <charconv>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

namespace CoreEngine
{
namespace Telemetry
{

inline void AppendJsonString(std::string& out, std::string_view text)
{
    out.push_back('"');
    for (unsigned char ch : text)
    {
        switch (ch)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (ch < 0x20)
            {
                constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out.push_back(kHex[ch >> 4]);
                out.push_back(kHex[ch & 0x0f]);
            }
            else
            {
                out.push_back(static_cast<char>(ch));
            }
            break;
        }
    }
    out.push_back('"');
}

inline void AppendJsonUint(std::string& out, std::uint64_t value)
{
    char buf[32];
    const auto result = std::to_chars(buf, buf + sizeof(buf), value);
    out.append(buf, static_cast<std::size_t>(result.ptr - buf));
}

inline void AppendJsonInt(std::string& out, std::int64_t value)
{
    char buf[32];
    const auto result = std::to_chars(buf, buf + sizeof(buf), value);
    out.append(buf, static_cast<std::size_t>(result.ptr - buf));
}

inline void AppendJsonNumber(std::string& out, double value)
{
    if (!std::isfinite(value))
    {
        out += "0";
        return;
    }
    char buf[64];
    const auto result = std::to_chars(buf, buf + sizeof(buf), value, std::chars_format::general, 8);
    if (result.ec != std::errc())
    {
        out += "0";
        return;
    }
    out.append(buf, static_cast<std::size_t>(result.ptr - buf));
}

}
}
