#pragma once

#include "ICollisionDetector.h"
#include "CollisionDetector.h"
#include "CollisionResolver.h"
#include "PositionCorrector.h"
#include "MapCollisionHandler.h"
#include "CollisionEventManager.h"
#include "ImmunityManager.h"
#include "CollisionSettings.h"
#include "CollisionEvent.h"
#include "ICollisionDetector.h"  // Includes MapBounds
#include "core/math/Vector2.h"
#include <vector>
#include <memory>

class IGameUnit;

class CollisionSystem {
private:
    std::unique_ptr<CollisionDetector> detector;
    CollisionEventManager eventManager;
    CollisionSettings settings;
    ImmunityManager immunityManager;
    MapBounds currentBounds;  // Current map bounds for collision resolution

public:
    CollisionSystem();
    CollisionSystem(const CollisionSettings& customSettings);

    // Main collision processing
    void ProcessCollisions(
        const std::vector<IGameUnit*>& units,
        const MapBounds& bounds
    );

    // Event system
    void Subscribe(ICollisionObserver* observer);
    void Unsubscribe(ICollisionObserver* observer);

    // Immunity system
    void UpdateImmunity();  // Call each game update frame
    void ForgetUnit(IGameUnit* unit);
    void SetContactImmunity(IGameUnit* unit, IGameUnit* againstUnit, int frames);
    std::vector<ImmunityManager::ExportRecord> ExportImmunity() const;
    void ImportImmunity(const std::vector<ImmunityManager::ExportRecord>& records);

    // Settings
    CollisionSettings& GetSettings() { return settings; }
    const CollisionSettings& GetSettings() const { return settings; }

private:
    void ResolveCollision(const CollisionContact& contact);
    void ResolvePositionOnly(const CollisionContact& contact);
    CollisionEvent CreateCollisionEvent(
        const CollisionContact& contact,
        float impulseMagnitude,
        float impulseDifferential
    );
    float CalculateImpulseMagnitude(
        IGameUnit* unitA,
        IGameUnit* unitB,
        const CollisionContact& contact
    );
};

