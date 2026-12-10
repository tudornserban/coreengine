#include "DeterminismVerifier.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace CoreEngine
{
namespace Telemetry
{
namespace
{

struct Schedule
{
    std::vector<uint32_t> ids;
    std::map<uint32_t, std::map<uint32_t, Session::PlayerCommand>> byTick;
};

struct Checkpoint
{
    uint32_t steps = 0;
    uint64_t hash = 0;
    std::vector<uint8_t> snapshot;
};

Schedule MakeSchedule(const std::vector<uint32_t>& playerIds, const std::vector<Session::DecisionPlan>& plans)
{
    Schedule schedule;
    schedule.ids = playerIds;
    std::sort(schedule.ids.begin(), schedule.ids.end());
    schedule.ids.erase(std::unique(schedule.ids.begin(), schedule.ids.end()), schedule.ids.end());
    for (const Session::DecisionPlan& plan : plans)
    {
        if (std::find(schedule.ids.begin(), schedule.ids.end(), plan.playerId) == schedule.ids.end())
        {
            continue;
        }
        for (const Session::PlayerCommand& command : plan.commands)
        {
            Session::PlayerCommand copy = command;
            copy.playerId = plan.playerId;
            schedule.byTick[plan.playerId][command.tick] = copy;
        }
    }
    return schedule;
}

void ApplyTick(Session::IDeterministicMatch& match, const Schedule& schedule, uint32_t tick)
{
    for (uint32_t playerId : schedule.ids)
    {
        const auto player = schedule.byTick.find(playerId);
        if (player == schedule.byTick.end())
        {
            continue;
        }
        const auto atTick = player->second.find(tick);
        if (atTick == player->second.end())
        {
            continue;
        }
        match.Apply(atTick->second);
    }
}

bool KinematicsFinite(const InvariantView& view)
{
    for (const InvariantView::Body& body : view.kinematics)
    {
        if (!std::isfinite(body.x) || !std::isfinite(body.y) || !std::isfinite(body.vx) || !std::isfinite(body.vy))
        {
            return false;
        }
    }
    return true;
}

bool TerritoryValid(const InvariantView& view)
{
    if (view.territoryShares.empty())
    {
        return true;
    }
    double sum = 0.0;
    for (float share : view.territoryShares)
    {
        if (!std::isfinite(share))
        {
            return false;
        }
        if (share < -view.territoryEpsilon)
        {
            return false;
        }
        if (share > view.expectedTerritoryTotal + view.territoryEpsilon)
        {
            return false;
        }
        sum += static_cast<double>(share);
    }
    return std::abs(sum - static_cast<double>(view.expectedTerritoryTotal))
        <= static_cast<double>(view.territoryEpsilon);
}

struct RunRecord
{
    std::vector<uint64_t> hashes;
    std::vector<Checkpoint> checkpoints;
    DeterminismReport report;
};

RunRecord RunOnce(
    Session::IDeterministicMatch& match,
    uint64_t seed,
    const Schedule& schedule,
    uint32_t snapshotInterval,
    const InvariantSampler& sample,
    bool checkInvariants)
{
    RunRecord run;
    match.Reset(seed, schedule.ids);
    uint32_t steps = 0;
    auto note = [&](bool finalStep)
    {
        const uint64_t hash = match.StateHash();
        run.hashes.push_back(hash);
        run.report.finalHash = hash;
        run.report.ticks = steps;
        const bool checkpoint = steps == 0 || finalStep || (snapshotInterval > 0 && (steps % snapshotInterval) == 0);
        if (checkpoint)
        {
            Checkpoint saved;
            saved.steps = steps;
            saved.hash = hash;
            saved.snapshot = match.Snapshot();
            run.checkpoints.push_back(std::move(saved));
        }
        if (!checkInvariants)
        {
            return true;
        }
        const InvariantView view = sample(match, steps);
        if (!KinematicsFinite(view))
        {
            run.report.nonFiniteKinematics = true;
            run.report.failure = "invariant: non-finite kinematics at tick " + std::to_string(steps);
            return false;
        }
        if (!TerritoryValid(view))
        {
            run.report.invalidTerritory = true;
            run.report.failure = "invariant: territory total at tick " + std::to_string(steps);
            return false;
        }
        return true;
    };

    if (!note(false))
    {
        return run;
    }

    const uint32_t maxTicks = match.MaxTicks();
    for (uint32_t tick = 0; tick < maxTicks && !match.IsComplete(); ++tick)
    {
        ApplyTick(match, schedule, tick);
        match.Step();
        ++steps;
        const bool finished = match.IsComplete() || (maxTicks > 0 && steps >= maxTicks);
        if (!note(finished))
        {
            return run;
        }
        if (finished)
        {
            break;
        }
    }
    run.report.passed = true;
    return run;
}

bool HashesMatch(const std::vector<uint64_t>& left, const std::vector<uint64_t>& right, std::string& failure)
{
    if (left.size() != right.size())
    {
        failure = "replay: tick count diverged";
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        if (left[i] != right[i])
        {
            failure = "replay: hash diverged at tick " + std::to_string(i);
            return false;
        }
    }
    return true;
}

}

DeterminismReport VerifyDeterminism(
    Session::IDeterministicMatch& match,
    uint64_t seed,
    const std::vector<uint32_t>& playerIds,
    const std::vector<Session::DecisionPlan>& plans,
    uint32_t snapshotInterval,
    const InvariantSampler& sampler)
{
    const Schedule schedule = MakeSchedule(playerIds, plans);
    InvariantSampler sample = sampler;
    if (!sample)
    {
        if (const auto* probed = dynamic_cast<const IInvariantSource*>(&match))
        {
            sample = [probed](const Session::IDeterministicMatch&, uint32_t tick) {
                return probed->SampleInvariants(tick);
            };
        }
        else
        {
            sample = [](const Session::IDeterministicMatch&, uint32_t) { return InvariantView{}; };
        }
    }

    RunRecord first = RunOnce(match, seed, schedule, snapshotInterval, sample, true);
    if (!first.report.passed)
    {
        return first.report;
    }

    RunRecord second = RunOnce(match, seed, schedule, snapshotInterval, sample, false);
    if (!HashesMatch(first.hashes, second.hashes, second.report.failure))
    {
        second.report.passed = false;
        second.report.finalHash = first.report.finalHash;
        second.report.ticks = first.report.ticks;
        return second.report;
    }

    for (const Checkpoint& saved : first.checkpoints)
    {
        if (!match.Restore(saved.snapshot))
        {
            DeterminismReport failed = first.report;
            failed.passed = false;
            failed.failure = "rollback: restore rejected at tick " + std::to_string(saved.steps);
            return failed;
        }
        if (match.StateHash() != saved.hash)
        {
            DeterminismReport failed = first.report;
            failed.passed = false;
            failed.failure = "rollback: hash diverged at tick " + std::to_string(saved.steps);
            return failed;
        }

        uint32_t steps = saved.steps;
        const uint32_t maxTicks = match.MaxTicks();
        for (uint32_t tick = saved.steps; tick < maxTicks && !match.IsComplete(); ++tick)
        {
            ApplyTick(match, schedule, tick);
            match.Step();
            ++steps;
            if (steps >= first.hashes.size() || match.StateHash() != first.hashes[steps])
            {
                DeterminismReport failed = first.report;
                failed.passed = false;
                failed.failure = "rollback: resimulated hash diverged at tick " + std::to_string(steps);
                return failed;
            }
            if (match.IsComplete() || steps >= maxTicks)
            {
                break;
            }
        }
        if (steps + 1 != first.hashes.size())
        {
            DeterminismReport failed = first.report;
            failed.passed = false;
            failed.failure = "rollback: resimulated length diverged after tick " + std::to_string(saved.steps);
            return failed;
        }
    }

    first.report.passed = true;
    first.report.failure.clear();
    return first.report;
}

}
}
