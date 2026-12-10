/**
 * CoreEngine C API — Implementation.
 *
 * This file bridges the flat C API to the C++ CoreEngine internals.
 * Each function validates its handle, dispatches to the engine, and
 * returns plain C types. No C++ exceptions cross the C boundary.
 */

#include "c_api.h"
#include "../core/gamestate/RTSGameState.h"
#include "../core/gamestate/RTSUnit.h"
#include "../core/gameloop/GameLogicEngine.h"
#include "../core/gameloop/DeploymentTimer.h"
#include "../core/gameloop/MatchState.h"
#include "../core/ai/BehaviorFactory.h"
#include "../core/ai/BehaviorContext.h"
#include "../core/interfaces/IBehavior.h"
#include "../core/influence/TerritoryCalculator.h"
#include "../core/serialization/GameStateSerializer.h"
#include "../core/math/Vector2.h"
#include "../core/telemetry/BatchMatchRunner.h"
#include "../core/telemetry/DeterminismVerifier.h"
#include "../core/telemetry/ReferenceMatch.h"
#include "../core/telemetry/TelemetrySink.h"
#include <map>
#include <memory>
#include <cstring>
#include <cmath>
#include <sstream>
#include <string>
#include <exception>
#include <vector>

static constexpr float kSpawnChargeSeconds = 10.0f;

// --- Internal engine context ---

struct EngineContext {
    std::unique_ptr<RTSGameState>    gameState;
    std::unique_ptr<GameLogicEngine> logicEngine;
    DeploymentTimer                  p1Timer{kSpawnChargeSeconds};
    DeploymentTimer                  p2Timer{kSpawnChargeSeconds};
    float                            mapWidth  = 1600.0f;
    float                            mapHeight = 900.0f;
    uint64_t                         rngSeed   = 0;
    bool                             running   = true;
    int                              lastResult = CE_OK;
    MatchState                       match;
    CoreEngine::Telemetry::TelemetrySink telemetry;
    uint32_t                         simTicks = 0;
    bool                             haveTerritory = false;
    float                            prevTeam1 = 0.0f;
    float                            prevTeam2 = 0.0f;
    bool                             haveWinner = false;
    int                              prevWinner = -1;
    bool                             tickProductive = false;
};

static EngineContext* ctx(CE_Engine e)
{
    return reinterpret_cast<EngineContext*>(e);
}

static bool IsPlayableTeam(int teamId)
{
    return teamId == 1 || teamId == 2;
}

static DeploymentTimer* TimerForTeam(EngineContext* c, int teamId)
{
    return teamId == 1 ? &c->p1Timer : &c->p2Timer;
}

namespace {

class CAccelBehavior : public IBehavior {
public:
    CAccelBehavior(std::string name, CE_AccelFn fn, void* userdata)
        : name_(std::move(name)), fn_(fn), userdata_(userdata)
    {
    }

    std::vector<InfluenceFieldItem> GenerateFieldItems(const BehaviorContext& /*ctx*/) override
    {
        return {};
    }

    Vector2 CalculateAcceleration(const BehaviorContext& ctx) override
    {
        float ax = 0.0f;
        float ay = 0.0f;
        if (fn_ && ctx.self) {
            try {
                fn_(ctx.self->GetPosition().x,
                    ctx.self->GetPosition().y,
                    ctx.self->GetVelocity().x,
                    ctx.self->GetVelocity().y,
                    ctx.self->GetTeam(),
                    ctx.deltaTime,
                    &ax,
                    &ay,
                    userdata_);
            } catch (...) {
                return Vector2::Zero();
            }
        }
        return Vector2(ax, ay);
    }

    const char* GetName() const override { return name_.c_str(); }

    std::map<std::string, float>& GetParameters() override { return params_; }
    const std::map<std::string, float>& GetParameters() const override { return params_; }

private:
    std::string name_;
    CE_AccelFn fn_ = nullptr;
    void* userdata_ = nullptr;
    std::map<std::string, float> params_;
};

}  // namespace

// --- Lifecycle ---

CE_Engine ce_engine_create(float mapWidth, float mapHeight, uint64_t rngSeed)
{
    BehaviorFactory::RegisterBuiltins();

    auto* c = new EngineContext();
    c->mapWidth    = mapWidth;
    c->mapHeight   = mapHeight;
    c->rngSeed     = rngSeed;
    c->lastResult  = CE_OK;
    c->gameState   = std::make_unique<RTSGameState>(Vector2(mapWidth, mapHeight), rngSeed);
    c->logicEngine = std::make_unique<GameLogicEngine>(1.0f / 30.0f);
    c->logicEngine->SetUpdateCallback([c](float dt) {
        c->p1Timer.Update(dt);
        c->p2Timer.Update(dt);
        c->gameState->Update(dt);

        TerritoryCalculator tc;
        TerritoryCalculator::Arena arena{c->mapWidth, c->mapHeight};
        auto territory = tc.Calculate(c->gameState->GetAllUnits(), arena);
        c->match.team1TerritoryPct = territory.team1Pct / 100.0f;
        c->match.team2TerritoryPct = territory.team2Pct / 100.0f;
        c->match.Advance(dt);
        if (c->match.IsOver()) {
            c->running = false;
        }
        if (c->telemetry.IsEnabled()) {
            const float t1 = c->match.team1TerritoryPct;
            const float t2 = c->match.team2TerritoryPct;
            if (c->haveTerritory && (std::fabs(t1 - c->prevTeam1) > 1.0e-4f || std::fabs(t2 - c->prevTeam2) > 1.0e-4f)) {
                CoreEngine::Telemetry::TraceEvent delta;
                delta.tick = c->simTicks;
                delta.kind = CoreEngine::Telemetry::TraceEventKind::TerritoryDelta;
                delta.magnitude = t1 - c->prevTeam1;
                delta.name = "territory";
                c->telemetry.Record(std::move(delta));
            }
            c->prevTeam1 = t1;
            c->prevTeam2 = t2;
            c->haveTerritory = true;

            int leader = -1;
            const float margin = std::fabs(t1 - t2);
            if (margin > 0.02f) {
                leader = t1 >= t2 ? 1 : 2;
            }
            c->telemetry.ObserveLeader(c->simTicks, leader, margin);

            int winner = -1;
            switch (c->match.result) {
            case MatchResult::Team1Wins: winner = 1; break;
            case MatchResult::Team2Wins: winner = 2; break;
            default: break;
            }
            if (c->haveWinner && winner != c->prevWinner) {
                CoreEngine::Telemetry::TraceEvent transition;
                transition.tick = c->simTicks;
                transition.kind = CoreEngine::Telemetry::TraceEventKind::StateTransition;
                transition.actorId = winner;
                transition.name = "match_result";
                c->telemetry.Record(std::move(transition));
            }
            c->prevWinner = winner;
            c->haveWinner = true;

            const uint64_t hash = c->gameState->CanonicalStateHash();
            c->telemetry.ObserveTick(c->simTicks, hash, c->tickProductive);
            c->tickProductive = false;
        }
        ++c->simTicks;
    });
    c->logicEngine->SetShouldEndCallback([c]() { return !c->running; });
    return reinterpret_cast<CE_Engine>(c);
}

void ce_engine_destroy(CE_Engine engine)
{
    delete ctx(engine);
}

int ce_engine_update(CE_Engine engine, float deltaTime)
{
    auto* c = ctx(engine);
    if (!c || !c->running) return 0;
    c->logicEngine->Update(deltaTime);
    return c->running ? 1 : 0;
}

void ce_engine_reset(CE_Engine engine)
{
    auto* c = ctx(engine);
    if (!c) return;
    c->gameState   = std::make_unique<RTSGameState>(
        Vector2(c->mapWidth, c->mapHeight), c->rngSeed);
    c->logicEngine->Reset();
    c->p1Timer     = DeploymentTimer(kSpawnChargeSeconds);
    c->p2Timer     = DeploymentTimer(kSpawnChargeSeconds);
    c->match       = MatchState{};
    c->running     = true;
    c->lastResult  = CE_OK;
    const bool telemetryEnabled = c->telemetry.IsEnabled();
    c->telemetry.Reset();
    c->telemetry.SetEnabled(telemetryEnabled);
    c->simTicks = 0;
    c->haveTerritory = false;
    c->haveWinner = false;
    c->tickProductive = false;
}

uint64_t ce_engine_get_seed(CE_Engine engine)
{
    auto* c = ctx(engine);
    if (!c) return 0;
    return c->gameState->GetRNG().GetSeed();
}

// --- Unit management ---

int ce_unit_spawn(CE_Engine engine, int teamId, float x, float y)
{
    auto* c = ctx(engine);
    if (!c) return 0;

    if (!IsPlayableTeam(teamId)) {
        c->lastResult = CE_ERR_INVALID_TEAM;
        return 0;
    }

    DeploymentTimer& timer = *TimerForTeam(c, teamId);
    if (!timer.HasCharge()) {
        c->lastResult = CE_ERR_NO_CHARGE;
        return 0;
    }

    timer.SpendCharge();
    auto unit = std::make_unique<RTSUnit>(Vector2(x, y), teamId);
    c->gameState->AddUnit(std::move(unit));
    c->lastResult = CE_OK;
    if (c->telemetry.IsEnabled()) {
        c->tickProductive = true;
        CoreEngine::Telemetry::TraceEvent charge;
        charge.tick = c->simTicks;
        charge.kind = CoreEngine::Telemetry::TraceEventKind::ResourceCharge;
        charge.actorId = teamId;
        charge.magnitude = 1.0f;
        charge.name = "deployment_charge";
        c->telemetry.Record(std::move(charge));
    }
    return 1;
}

int ce_unit_count(CE_Engine engine)
{
    auto* c = ctx(engine);
    if (!c) return 0;
    return static_cast<int>(c->gameState->GetAllUnits().size());
}

int ce_unit_get_state(CE_Engine engine, int index, CE_UnitState* out)
{
    auto* c = ctx(engine);
    if (!c || !out) return 0;

    auto units = c->gameState->GetAllUnits();
    if (index < 0 || index >= static_cast<int>(units.size())) return 0;

    const IGameUnit* u = units[index];
    out->team   = u->GetTeam();
    out->x      = u->GetPosition().x;
    out->y      = u->GetPosition().y;
    out->vx     = u->GetVelocity().x;
    out->vy     = u->GetVelocity().y;
    out->hp     = u->GetCurrentHP();
    out->maxHp  = u->GetMaxHP();
    out->radius = u->GetRadius();
    return 1;
}

int ce_unit_set_behavior(CE_Engine engine, int index, const char* behaviorName)
{
    auto* c = ctx(engine);
    if (!c || !behaviorName) return 0;

    auto units = c->gameState->GetAllUnits();
    if (index < 0 || index >= static_cast<int>(units.size())) return 0;

    auto* rtsUnit = dynamic_cast<RTSUnit*>(units[index]);
    if (!rtsUnit) return 0;

    if (!BehaviorFactory::IsRegistered(behaviorName)) return 0;

    auto newBehavior = BehaviorFactory::Create(behaviorName);
    rtsUnit->GetStateMachine().AddState(behaviorName, std::move(newBehavior));
    rtsUnit->GetStateMachine().SetState(behaviorName);
    return 1;
}

// --- Field queries ---

float ce_field_query(CE_Engine engine, float x, float y)
{
    auto* c = ctx(engine);
    if (!c) return 0.0f;

    auto units = c->gameState->GetAllUnits();
    float team1 = 0.0f, team2 = 0.0f;
    for (const auto* u : units) {
        float dx = x - u->GetPosition().x;
        float dy = y - u->GetPosition().y;
        float distSq = dx * dx + dy * dy;
        float influence = 1.0f / (1.0f + distSq * 0.001f);
        if (u->GetTeam() == 1) team1 += influence;
        else                   team2 += influence;
    }
    return team1 - team2;
}

// --- Snapshot ---

int ce_snapshot_get(CE_Engine engine, CE_GameSnapshot* out)
{
    auto* c = ctx(engine);
    if (!c || !out) return 0;

    out->mapWidth         = c->mapWidth;
    out->mapHeight        = c->mapHeight;
    out->unitCount        = ce_unit_count(engine);
    out->matchTimeElapsed = c->logicEngine->GetGameTime();
    out->matchOver        = c->match.IsOver() ? 1 : 0;
    switch (c->match.result) {
    case MatchResult::Team1Wins:
        out->winner = 1;
        break;
    case MatchResult::Team2Wins:
        out->winner = 2;
        break;
    case MatchResult::Draw:
        out->winner = 3;
        break;
    default:
        out->winner = 0;
        break;
    }
    return 1;
}

int ce_snapshot_get_json(CE_Engine engine, char* buffer, int bufferSize)
{
    auto* c = ctx(engine);
    if (!c || !buffer || bufferSize <= 0) return -1;

    GameStateSerializer ser(c->gameState.get());
    std::string json = ser.GetStateJSON();

    int len = static_cast<int>(json.size());
    if (len >= bufferSize) return -1;

    std::memcpy(buffer, json.c_str(), len + 1);
    return len;
}

// --- Deployment timer ---

int ce_timer_has_charge(CE_Engine engine, int teamId)
{
    auto* c = ctx(engine);
    if (!c) return 0;
    if (!IsPlayableTeam(teamId)) {
        c->lastResult = CE_ERR_INVALID_TEAM;
        return 0;
    }
    c->lastResult = CE_OK;
    return TimerForTeam(c, teamId)->HasCharge() ? 1 : 0;
}

float ce_timer_get_progress(CE_Engine engine, int teamId)
{
    auto* c = ctx(engine);
    if (!c) return 0.0f;
    if (!IsPlayableTeam(teamId)) {
        c->lastResult = CE_ERR_INVALID_TEAM;
        return 0.0f;
    }
    c->lastResult = CE_OK;
    return TimerForTeam(c, teamId)->GetChargeProgress();
}

int ce_timer_grant_charge(CE_Engine engine, int teamId)
{
    auto* c = ctx(engine);
    if (!c) return 0;
    if (!IsPlayableTeam(teamId)) {
        c->lastResult = CE_ERR_INVALID_TEAM;
        return 0;
    }
    TimerForTeam(c, teamId)->Update(kSpawnChargeSeconds);
    c->lastResult = CE_OK;
    return 1;
}

int ce_last_result(CE_Engine engine)
{
    auto* c = ctx(engine);
    if (!c) return CE_ERR_NULL;
    return c->lastResult;
}

// --- Territory ---

float ce_territory_get_pct(CE_Engine engine, int teamId)
{
    auto* c = ctx(engine);
    if (!c) return 0.0f;
    if (!IsPlayableTeam(teamId)) {
        c->lastResult = CE_ERR_INVALID_TEAM;
        return 0.0f;
    }

    TerritoryCalculator tc;
    TerritoryCalculator::Arena arena{c->mapWidth, c->mapHeight};
    auto result = tc.Calculate(c->gameState->GetAllUnits(), arena);

    c->lastResult = CE_OK;
    const float pct = (teamId == 1) ? result.team1Pct : result.team2Pct;
    return pct / 100.0f;
}

// --- Behavior factory ---

void ce_behavior_register(const char* name)
{
    (void)name;
}

int ce_behavior_register_accel(const char* name, CE_AccelFn fn, void* userdata)
{
    if (!name || name[0] == '\0' || !fn) {
        return 0;
    }
    try {
        const std::string key(name);
        BehaviorFactory::Register(key, [key, fn, userdata]() {
            return std::make_unique<CAccelBehavior>(key, fn, userdata);
        });
        return 1;
    } catch (...) {
        return 0;
    }
}

int ce_behavior_list(char* buffer, int bufferSize)
{
    auto keys = BehaviorFactory::GetRegisteredKeys();
    std::string result;
    for (size_t i = 0; i < keys.size(); ++i) {
        result += keys[i];
        if (i + 1 < keys.size()) result += ",";
    }

    int len = static_cast<int>(result.size());
    if (len >= bufferSize) return -1;
    std::memcpy(buffer, result.c_str(), len + 1);
    return len;
}

// --- Headless telemetry and batch playtest ---

namespace
{

int WriteCString(const std::string& text, char* buffer, int bufferSize)
{
    if (!buffer || bufferSize <= 0) {
        return -1;
    }
    if (static_cast<int>(text.size()) >= bufferSize) {
        return -1;
    }
    std::memcpy(buffer, text.c_str(), text.size() + 1);
    return static_cast<int>(text.size());
}

int WinnerCode(const MatchState& match)
{
    switch (match.result) {
    case MatchResult::Team1Wins:
        return 1;
    case MatchResult::Team2Wins:
        return 2;
    default:
        return -1;
    }
}

bool OpsComplete(const CE_MatchOps* ops)
{
    return ops && ops->reset && ops->apply && ops->step && ops->state_hash && ops->is_complete && ops->outcome
        && ops->max_ticks && ops->snapshot && ops->restore;
}

class VtableMatch final : public Session::IDeterministicMatch, public CoreEngine::Telemetry::IInvariantSource
{
public:
    explicit VtableMatch(const CE_MatchOps* ops)
        : ops_(ops)
    {
    }

    void Reset(uint64_t seed, const std::vector<uint32_t>& playerIds) override
    {
        ops_->reset(
            ops_->userdata,
            seed,
            playerIds.empty() ? nullptr : playerIds.data(),
            static_cast<int>(playerIds.size()));
    }

    void Apply(const Session::PlayerCommand& command) override
    {
        ops_->apply(ops_->userdata, command.playerId, command.tick, command.action, command.x, command.y);
    }

    void Step() override { ops_->step(ops_->userdata); }

    uint64_t StateHash() const override { return ops_->state_hash(ops_->userdata); }

    bool IsComplete() const override { return ops_->is_complete(ops_->userdata) != 0; }

    Session::MatchOutcome Outcome() const override
    {
        CE_MatchOutcomeView view{};
        ops_->outcome(ops_->userdata, &view);
        Session::MatchOutcome outcome;
        outcome.complete = view.complete != 0;
        outcome.winnerPlayerId = view.winnerPlayerId;
        outcome.stateHash = view.stateHash;
        outcome.ticksSimulated = view.ticksSimulated;
        outcome.scores.push_back(view.score0);
        outcome.scores.push_back(view.score1);
        return outcome;
    }

    uint32_t MaxTicks() const override { return ops_->max_ticks(ops_->userdata); }

    std::vector<uint8_t> Snapshot() const override
    {
        const int need = ops_->snapshot(ops_->userdata, nullptr, 0);
        if (need < 0 || static_cast<uint32_t>(need) > Session::kMaxSnapshotBytes) {
            return {};
        }
        std::vector<uint8_t> bytes(static_cast<std::size_t>(need));
        const int wrote = ops_->snapshot(ops_->userdata, bytes.empty() ? nullptr : bytes.data(), need);
        if (wrote < 0 || wrote > need) {
            return {};
        }
        bytes.resize(static_cast<std::size_t>(wrote));
        return bytes;
    }

    bool Restore(const std::vector<uint8_t>& bytes) override
    {
        const int ok = ops_->restore(
            ops_->userdata,
            bytes.empty() ? nullptr : bytes.data(),
            static_cast<int>(bytes.size()));
        return ok != 0;
    }

    CoreEngine::Telemetry::InvariantView SampleInvariants(uint32_t tick) const override
    {
        CoreEngine::Telemetry::InvariantView view;
        if (!ops_->sample) {
            return view;
        }
        CE_BodySample bodies[8];
        float territory[8];
        int bodyCount = 0;
        int territoryCount = 0;
        const int rc = ops_->sample(
            ops_->userdata,
            tick,
            bodies,
            8,
            &bodyCount,
            territory,
            8,
            &territoryCount);
        if (rc == 0) {
            return view;
        }
        if (bodyCount < 0) {
            bodyCount = 0;
        }
        if (bodyCount > 8) {
            bodyCount = 8;
        }
        if (territoryCount < 0) {
            territoryCount = 0;
        }
        if (territoryCount > 8) {
            territoryCount = 8;
        }
        for (int i = 0; i < bodyCount; ++i) {
            CoreEngine::Telemetry::InvariantView::Body body;
            body.x = bodies[i].x;
            body.y = bodies[i].y;
            body.vx = bodies[i].vx;
            body.vy = bodies[i].vy;
            view.kinematics.push_back(body);
        }
        for (int i = 0; i < territoryCount; ++i) {
            view.territoryShares.push_back(territory[i]);
        }
        return view;
    }

private:
    const CE_MatchOps* ops_;
};

CoreEngine::Telemetry::BatchConfig ConfigFromC(const CE_BatchConfig* config)
{
    CoreEngine::Telemetry::BatchConfig out;
    out.matchCount = config->matchCount;
    out.baseSeed = config->baseSeed;
    out.topK = config->topK;
    out.snapshotInterval = config->snapshotInterval;
    out.verifyDeterminism = config->verifyDeterminism != 0;
    out.captureTelemetry = config->captureTelemetry != 0;
    out.playerIds = {1, 2};
    CoreEngine::Telemetry::BotPolicy teamA;
    teamA.playerId = 1;
    CoreEngine::Telemetry::BotPolicy teamB;
    teamB.playerId = 2;
    for (int i = 0; i < CoreEngine::Telemetry::GenomeWeights::kSize; ++i) {
        teamA.genome.weights[static_cast<std::size_t>(i)] = config->genomeA[i];
        teamB.genome.weights[static_cast<std::size_t>(i)] = config->genomeB[i];
    }
    out.policies = {teamA, teamB};
    return out;
}

}

void ce_telemetry_set_enabled(CE_Engine engine, int enabled)
{
    auto* c = ctx(engine);
    if (!c) return;
    c->telemetry.SetEnabled(enabled != 0);
}

int ce_telemetry_is_enabled(CE_Engine engine)
{
    auto* c = ctx(engine);
    if (!c) return 0;
    return c->telemetry.IsEnabled() ? 1 : 0;
}

int ce_telemetry_set_metric(CE_Engine engine, const char* name, double value)
{
    auto* c = ctx(engine);
    if (!c || !name) return 0;
    return c->telemetry.SetMetric(name, value) ? 1 : 0;
}

int ce_match_digest_json(CE_Engine engine, char* buffer, int bufferSize)
{
    auto* c = ctx(engine);
    if (!c) return -1;
    Session::MatchOutcome outcome;
    outcome.complete = c->match.IsOver();
    outcome.winnerPlayerId = WinnerCode(c->match);
    outcome.ticksSimulated = c->simTicks;
    outcome.stateHash = c->gameState->CanonicalStateHash();
    const std::string json = c->telemetry.BuildDigest(outcome).ToJson();
    return WriteCString(json, buffer, bufferSize);
}

int ce_determinism_verify(CE_Engine engine, uint32_t snapshotInterval, CE_InvariantReport* out)
{
    auto* c = ctx(engine);
    if (!c || !out) return -1;
    std::memset(out, 0, sizeof(*out));
    uint32_t steps = snapshotInterval == 0 ? 4u : snapshotInterval;
    if (steps > 16u) {
        steps = 16u;
    }

    const std::string blob = c->gameState->CaptureCanonicalState();
    const uint64_t original = c->gameState->CanonicalStateHash();
    auto restore = [&]() {
        return c->gameState->RestoreCanonicalState(blob) && c->gameState->CanonicalStateHash() == original;
    };
    auto sample = [&](int& nonFinite, int& territoryInvalid) {
        for (const IGameUnit* unit : c->gameState->GetAllUnits()) {
            if (!unit) continue;
            const Vector2 position = unit->GetPosition();
            const Vector2 velocity = unit->GetVelocity();
            if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(velocity.x)
                || !std::isfinite(velocity.y)) {
                nonFinite = 1;
            }
        }
        TerritoryCalculator calculator;
        TerritoryCalculator::Arena arena{c->mapWidth, c->mapHeight};
        const auto territory = calculator.Calculate(c->gameState->GetAllUnits(), arena);
        if (!std::isfinite(territory.team1Pct) || !std::isfinite(territory.team2Pct) || territory.team1Pct < -0.05f
            || territory.team2Pct < -0.05f || territory.team1Pct > 100.05f || territory.team2Pct > 100.05f
            || (territory.team1Pct + territory.team2Pct) > 100.05f) {
            territoryInvalid = 1;
        }
    };

    try {
        if (!restore()) {
            c->lastResult = CE_ERR_INVARIANT;
            return 0;
        }
        std::vector<uint64_t> first;
        int nonFinite = 0;
        int territoryInvalid = 0;
        first.reserve(steps);
        for (uint32_t i = 0; i < steps; ++i) {
            c->gameState->Update(1.0f / 30.0f);
            sample(nonFinite, territoryInvalid);
            first.push_back(c->gameState->CanonicalStateHash());
        }
        if (!restore()) {
            c->lastResult = CE_ERR_INVARIANT;
            return 0;
        }
        std::vector<uint64_t> second;
        second.reserve(steps);
        for (uint32_t i = 0; i < steps; ++i) {
            c->gameState->Update(1.0f / 30.0f);
            sample(nonFinite, territoryInvalid);
            second.push_back(c->gameState->CanonicalStateHash());
        }
        const bool hashesMatch = first == second;
        restore();
        out->finalHash = first.empty() ? original : first.back();
        out->ticks = steps;
        out->nonFiniteKinematics = nonFinite;
        out->invalidTerritory = territoryInvalid;
        out->passed = (hashesMatch && nonFinite == 0 && territoryInvalid == 0) ? 1 : 0;
        c->lastResult = out->passed ? CE_OK : CE_ERR_INVARIANT;
        return out->passed ? 1 : 0;
    } catch (...) {
        restore();
        c->lastResult = CE_ERR_INVARIANT;
        return 0;
    }
}

int ce_batch_run_match(const CE_MatchOps* ops, const CE_BatchConfig* config, char* buffer, int bufferSize)
{
    if (!config || (ops && !OpsComplete(ops))) {
        return -1;
    }
    if (config->matchCount > 1024u || config->topK > 32u) {
        return -1;
    }
    try {
        CoreEngine::Telemetry::BatchConfig batch = ConfigFromC(config);
        CoreEngine::Telemetry::MatchFactory factory;
        if (ops) {
            factory = [ops]() { return std::make_unique<VtableMatch>(ops); };
        }
        const std::string json = CoreEngine::Telemetry::RunBatch(batch, std::move(factory)).ToJson();
        return WriteCString(json, buffer, bufferSize);
    } catch (...) {
        return -1;
    }
}

int ce_batch_run(const CE_BatchConfig* config, char* buffer, int bufferSize)
{
    return ce_batch_run_match(nullptr, config, buffer, bufferSize);
}

// --- Version ---

const char* ce_version()
{
    return "CoreEngine 1.0.0";
}

const char* ce_ffi_version(void)
{
    return CE_FFI_VERSION;
}
