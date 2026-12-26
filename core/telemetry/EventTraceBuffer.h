#pragma once

#include "TraceEvent.h"

#include <cstddef>
#include <vector>

namespace CoreEngine
{
namespace Telemetry
{

// Fixed-capacity ring. Push overwrites the oldest event once the buffer is full.
class EventTraceBuffer
{
public:
    explicit EventTraceBuffer(std::size_t capacity = 256);

    void Clear();
    void Push(TraceEvent event);

    std::size_t Size() const { return size_; }
    std::size_t Capacity() const { return capacity_; }
    std::vector<TraceEvent> Chronological() const;

private:
    std::size_t capacity_ = 0;
    std::size_t next_ = 0;
    std::size_t size_ = 0;
    std::vector<TraceEvent> slots_;
};

}
}
