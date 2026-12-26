#include "EventTraceBuffer.h"

#include <utility>

namespace CoreEngine
{
namespace Telemetry
{

EventTraceBuffer::EventTraceBuffer(std::size_t capacity)
    : capacity_(capacity)
{
    if (capacity_ > 0)
    {
        slots_.resize(capacity_);
    }
}

void EventTraceBuffer::Clear()
{
    next_ = 0;
    size_ = 0;
    for (TraceEvent& slot : slots_)
    {
        slot = TraceEvent{};
    }
}

void EventTraceBuffer::Push(TraceEvent event)
{
    if (capacity_ == 0)
    {
        return;
    }
    slots_[next_] = std::move(event);
    next_ = (next_ + 1) % capacity_;
    if (size_ < capacity_)
    {
        ++size_;
    }
}

std::vector<TraceEvent> EventTraceBuffer::Chronological() const
{
    std::vector<TraceEvent> out;
    out.reserve(size_);
    if (size_ == 0)
    {
        return out;
    }
    const std::size_t start = (size_ < capacity_) ? 0 : next_;
    for (std::size_t i = 0; i < size_; ++i)
    {
        out.push_back(slots_[(start + i) % capacity_]);
    }
    return out;
}

}
}
