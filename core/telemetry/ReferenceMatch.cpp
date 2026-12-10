#include "ReferenceMatch.h"

#include <cmath>
#include <cstring>
#include <utility>

namespace CoreEngine
{
namespace Telemetry
{
namespace
{

constexpr uint32_t kMaxPlayers = 32;

void AppendBytes(std::vector<uint8_t>& out, const void* data, std::size_t size)
{
    const auto* bytes = static_cast<const uint8_t*>(data);
    out.insert(out.end(), bytes, bytes + size);
}

template <typename T>
void AppendPod(std::vector<uint8_t>& out, const T& value)
{
    AppendBytes(out, &value, sizeof(T));
}

class Reader
{
public:
    explicit Reader(const std::vector<uint8_t>& bytes)
        : bytes_(bytes)
    {
    }

    bool Take(void* dest, std::size_t size)
    {
        if (offset_ + size > bytes_.size())
        {
            return false;
        }
        std::memcpy(dest, bytes_.data() + offset_, size);
        offset_ += size;
        return true;
    }

    template <typename T>
    bool TakePod(T& value)
    {
        return Take(&value, sizeof(T));
    }

    bool Finished() const { return offset_ == bytes_.size(); }

private:
    const std::vector<uint8_t>& bytes_;
    std::size_t offset_ = 0;
};

float ClampRange(int32_t value, int32_t min, int32_t max)
{
    if (value < min)
    {
        return static_cast<float>(min);
    }
    if (value > max)
    {
        return static_cast<float>(max);
    }
    return static_cast<float>(value);
}

uint64_t HashBytes(const std::vector<uint8_t>& bytes)
{
    uint64_t hash = 14695981039346656037ull;
    for (uint8_t byte : bytes)
    {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}

}

void ReferenceMatch::SetTelemetrySink(TelemetrySink* sink)
{
    sink_ = sink;
}

void ReferenceMatch::RecomputeTerritory()
{
    double sum = 0.0;
    for (const Player& player : players_)
    {
        sum += static_cast<double>(player.x);
    }
    if (players_.empty())
    {
        return;
    }
    if (sum <= 1.0e-6)
    {
        const float share = 1.0f / static_cast<float>(players_.size());
        for (Player& player : players_)
        {
            player.territory = share;
        }
        return;
    }
    for (Player& player : players_)
    {
        player.territory = static_cast<float>(static_cast<double>(player.x) / sum);
    }
}

int ReferenceMatch::LeaderId(float* margin) const
{
    int leader = -1;
    float best = -1.0f;
    float second = -1.0f;
    for (const Player& player : players_)
    {
        if (player.territory > best)
        {
            second = best;
            best = player.territory;
            leader = static_cast<int>(player.id);
        }
        else if (player.territory > second)
        {
            second = player.territory;
        }
    }
    const float gap = best - (second < 0.0f ? 0.0f : second);
    if (margin != nullptr)
    {
        *margin = gap;
    }
    if (leader < 0 || gap <= 0.02f)
    {
        return -1;
    }
    return leader;
}

ReferenceMatch::Player* ReferenceMatch::FindPlayer(uint32_t id)
{
    for (Player& player : players_)
    {
        if (player.id == id)
        {
            return &player;
        }
    }
    return nullptr;
}

void ReferenceMatch::Reset(uint64_t seed, const std::vector<uint32_t>& playerIds)
{
    seed_ = seed;
    rng_ = DeterministicRNG(seed);
    tick_ = 0;
    previousLeader_ = -2;
    productive_ = false;
    players_.clear();
    players_.reserve(playerIds.size());
    for (uint32_t id : playerIds)
    {
        Player player;
        player.id = id;
        player.charges = 4;
        player.hp = 100.0f;
        player.x = rng_.NextFloat(0.0f, 100.0f);
        player.y = rng_.NextFloat(0.0f, 100.0f);
        players_.push_back(player);
    }
    RecomputeTerritory();
    if (sink_ != nullptr)
    {
        float margin = 0.0f;
        sink_->ObserveLeader(0, LeaderId(&margin), margin);
    }
}

void ReferenceMatch::Apply(const Session::PlayerCommand& command)
{
    if (IsComplete())
    {
        return;
    }
    Player* player = FindPlayer(command.playerId);
    if (player == nullptr)
    {
        return;
    }

    if (command.action == 1)
    {
        player->vx = ClampRange(command.x, -20, 20) * 0.25f;
        player->vy = ClampRange(command.y, -20, 20) * 0.25f;
        productive_ = true;
        return;
    }

    if (command.action == 2)
    {
        if (player->charges == 0)
        {
            return;
        }
        --player->charges;
        int damage = rng_.NextInt32(1, 4);
        if (command.x > 0)
        {
            ++damage;
        }
        Player* subject = nullptr;
        for (Player& other : players_)
        {
            if (other.id != player->id)
            {
                subject = &other;
                break;
            }
        }
        if (subject != nullptr)
        {
            subject->hp -= static_cast<float>(damage);
        }
        productive_ = true;
        if (sink_ != nullptr)
        {
            TraceEvent charge;
            charge.tick = tick_;
            charge.kind = TraceEventKind::ResourceCharge;
            charge.actorId = static_cast<int32_t>(player->id);
            charge.magnitude = 1.0f;
            charge.name = "charge";
            sink_->Record(std::move(charge));

            TraceEvent combat;
            combat.tick = tick_;
            combat.kind = TraceEventKind::CombatOutcome;
            combat.actorId = static_cast<int32_t>(player->id);
            combat.subjectId = subject != nullptr ? static_cast<int32_t>(subject->id) : 0;
            combat.magnitude = static_cast<float>(damage);
            combat.name = "strike";
            sink_->Record(std::move(combat));
        }
        return;
    }

    if (command.action == 3)
    {
        player->armed = true;
        productive_ = true;
    }
}

void ReferenceMatch::Step()
{
    if (IsComplete())
    {
        return;
    }

    const float before = players_.empty() ? 0.0f : players_.front().territory;
    for (Player& player : players_)
    {
        player.x += player.vx;
        player.y += player.vy;
        if (player.x < 0.0f)
        {
            player.x = 0.0f;
        }
        else if (player.x > 100.0f)
        {
            player.x = 100.0f;
        }
        if (player.y < 0.0f)
        {
            player.y = 0.0f;
        }
        else if (player.y > 100.0f)
        {
            player.y = 100.0f;
        }
        player.vx *= 0.5f;
        player.vy *= 0.5f;
    }
    RecomputeTerritory();

    bool collapsed = false;
    if (players_.size() >= 2)
    {
        bool armed = false;
        for (const Player& player : players_)
        {
            armed = armed || player.armed;
        }
        const float dx = players_[0].x - players_[1].x;
        const float dy = players_[0].y - players_[1].y;
        if (armed && (dx * dx + dy * dy) < 144.0f)
        {
            collapsed = true;
            for (Player& player : players_)
            {
                player.armed = false;
                player.hp -= 2.0f;
            }
        }
    }

    const uint32_t eventTick = tick_;
    ++tick_;

    if (sink_ != nullptr)
    {
        if (!players_.empty())
        {
            const float delta = players_.front().territory - before;
            if (std::fabs(delta) > 1.0e-4f)
            {
                TraceEvent territory;
                territory.tick = eventTick;
                territory.kind = TraceEventKind::TerritoryDelta;
                territory.actorId = static_cast<int32_t>(players_.front().id);
                territory.magnitude = delta;
                territory.name = "territory";
                sink_->Record(std::move(territory));
            }
        }
        if (collapsed)
        {
            TraceEvent event;
            event.tick = eventTick;
            event.kind = TraceEventKind::EncirclementCollapse;
            event.magnitude = 2.0f;
            event.name = "encirclement_collapse";
            sink_->Record(std::move(event));
            productive_ = true;
        }
        float margin = 0.0f;
        const int leader = LeaderId(&margin);
        sink_->ObserveLeader(eventTick, leader, margin);
        if (leader != previousLeader_)
        {
            TraceEvent transition;
            transition.tick = eventTick;
            transition.kind = TraceEventKind::StateTransition;
            transition.actorId = leader;
            transition.magnitude = margin;
            transition.name = "leader";
            sink_->Record(std::move(transition));
            previousLeader_ = leader;
        }
        sink_->ObserveTick(eventTick, StateHash(), productive_);
    }
    productive_ = false;
}

uint64_t ReferenceMatch::StateHash() const
{
    return HashBytes(Snapshot());
}

bool ReferenceMatch::IsComplete() const
{
    if (tick_ >= maxTicks_)
    {
        return true;
    }
    for (const Player& player : players_)
    {
        if (player.hp <= 0.0f)
        {
            return true;
        }
    }
    return false;
}

Session::MatchOutcome ReferenceMatch::Outcome() const
{
    Session::MatchOutcome outcome;
    outcome.complete = IsComplete();
    bool any = false;
    bool tie = false;
    float best = 0.0f;
    int32_t winner = -1;
    for (const Player& player : players_)
    {
        outcome.scores.push_back(static_cast<int32_t>(player.hp));
        if (!any || player.hp > best)
        {
            any = true;
            best = player.hp;
            winner = static_cast<int32_t>(player.id);
            tie = false;
        }
        else if (player.hp == best)
        {
            tie = true;
        }
    }
    outcome.winnerPlayerId = tie ? -1 : winner;
    outcome.stateHash = StateHash();
    outcome.ticksSimulated = tick_;
    return outcome;
}

uint32_t ReferenceMatch::MaxTicks() const
{
    return maxTicks_;
}

std::vector<uint8_t> ReferenceMatch::Snapshot() const
{
    std::vector<uint8_t> out;
    out.reserve(64 + players_.size() * 40);
    const char magic[4] = {'C', 'E', 'T', '1'};
    AppendBytes(out, magic, 4);
    AppendPod(out, seed_);
    const uint64_t rngSeed = rng_.GetSeed();
    const uint64_t rngState = rng_.GetState();
    AppendPod(out, rngSeed);
    AppendPod(out, rngState);
    AppendPod(out, tick_);
    AppendPod(out, maxTicks_);
    const uint32_t count = static_cast<uint32_t>(players_.size());
    AppendPod(out, count);
    for (const Player& player : players_)
    {
        AppendPod(out, player.id);
        AppendPod(out, player.charges);
        const uint8_t armed = player.armed ? 1 : 0;
        const uint8_t pad[3] = {0, 0, 0};
        AppendPod(out, armed);
        AppendBytes(out, pad, 3);
        AppendPod(out, player.hp);
        AppendPod(out, player.x);
        AppendPod(out, player.y);
        AppendPod(out, player.vx);
        AppendPod(out, player.vy);
        AppendPod(out, player.territory);
    }
    return out;
}

bool ReferenceMatch::Restore(const std::vector<uint8_t>& bytes)
{
    Reader reader(bytes);
    char magic[4] = {};
    if (!reader.Take(magic, 4) || magic[0] != 'C' || magic[1] != 'E' || magic[2] != 'T' || magic[3] != '1')
    {
        return false;
    }
    uint64_t seed = 0;
    uint64_t rngSeed = 0;
    uint64_t rngState = 0;
    uint32_t tick = 0;
    uint32_t maxTicks = 0;
    uint32_t count = 0;
    if (!reader.TakePod(seed) || !reader.TakePod(rngSeed) || !reader.TakePod(rngState) || !reader.TakePod(tick)
        || !reader.TakePod(maxTicks) || !reader.TakePod(count) || count > kMaxPlayers)
    {
        return false;
    }
    std::vector<Player> players;
    players.reserve(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        Player player;
        uint8_t armed = 0;
        uint8_t pad[3] = {};
        uint32_t charges = 0;
        if (!reader.TakePod(player.id) || !reader.TakePod(charges) || !reader.TakePod(armed) || !reader.Take(pad, 3)
            || !reader.TakePod(player.hp) || !reader.TakePod(player.x) || !reader.TakePod(player.y)
            || !reader.TakePod(player.vx) || !reader.TakePod(player.vy) || !reader.TakePod(player.territory))
        {
            return false;
        }
        player.charges = charges;
        player.armed = armed != 0;
        players.push_back(player);
    }
    if (!reader.Finished())
    {
        return false;
    }

    seed_ = seed;
    rng_ = DeterministicRNG(rngSeed);
    rng_.SetState(rngState);
    tick_ = tick;
    maxTicks_ = maxTicks == 0 ? kDefaultMaxTicks : maxTicks;
    previousLeader_ = -2;
    productive_ = false;
    players_ = std::move(players);
    RecomputeTerritory();
    return true;
}

InvariantView ReferenceMatch::SampleInvariants(uint32_t /*tick*/) const
{
    InvariantView view;
    view.kinematics.reserve(players_.size());
    view.territoryShares.reserve(players_.size());
    for (const Player& player : players_)
    {
        InvariantView::Body body;
        body.x = player.x;
        body.y = player.y;
        body.vx = player.vx;
        body.vy = player.vy;
        view.kinematics.push_back(body);
        view.territoryShares.push_back(player.territory);
    }
    view.expectedTerritoryTotal = 1.0f;
    view.territoryEpsilon = 1.0e-3f;
    return view;
}

}
}
