#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DWorldSubsystem.generated.h"

/**
 * Owns one Box3D simulation world per UWorld (game/PIE only) and steps it on a
 * fixed timestep. Phase 0: world lifecycle + smoke-test scene (static ground,
 * falling sphere) proving create/step/event-poll/destroy work in-engine.
 *
 * Box3D world APIs must never be called while a step is in flight; the step is
 * synchronous inside Tick, and IsStepping() is asserted by API entry points.
 */
UCLASS()
class BOX3DRUNTIME_API UBox3DWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// USubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Raw world handle. Do not step it yourself; do not use while IsStepping(). */
	b3WorldId GetBox3DWorldId() const { return WorldId; }

	bool IsStepping() const { return bIsStepping; }

	/** Simulation rate. Fixed 60 Hz for Phase 0; configurable in a later phase. */
	static constexpr float FixedTimeStep = 1.0f / 60.0f;
	static constexpr int32 SubStepCount = 4;

private:
	void StepOnce();
	void CreateSmokeTestScene();

	b3WorldId WorldId = b3_nullWorldId;
	b3BodyId SmokeSphereBodyId = b3_nullBodyId;

	bool bIsStepping = false;
	float Accumulator = 0.0f;
	int64 StepCount = 0;
	int64 TotalMoveEvents = 0;
};
