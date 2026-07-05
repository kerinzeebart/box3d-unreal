#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
#include "box3d/types.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DWorldSubsystem.generated.h"

class UBox3DWorldSubsystem;

/** Broadcast after every fixed simulation step (events already dispatched). */
DECLARE_MULTICAST_DELEGATE_TwoParams(FBox3DPostStepDelegate, UBox3DWorldSubsystem&, int64 /*StepIndex*/);
/** Broadcast once per engine frame after stepping; Alpha in [0,1) interpolates prev->curr fixed-step poses. */
DECLARE_MULTICAST_DELEGATE_OneParam(FBox3DSyncRenderDelegate, float /*Alpha*/);
/** Contact/sensor event arrays for the step just completed. Pointers valid only during the broadcast. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FBox3DContactEventsDelegate, UBox3DWorldSubsystem&, const b3ContactEvents&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FBox3DSensorEventsDelegate, UBox3DWorldSubsystem&, const b3SensorEvents&);

/**
 * Owns one Box3D simulation world per UWorld (game/PIE only) and steps it on a
 * fixed timestep with an accumulator. After each step it polls Box3D's event
 * arrays and dispatches move events to the owning components (via
 * FBox3DBodyUserData); contact/sensor arrays are broadcast to native delegates.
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
	int64 GetStepCount() const { return StepCount; }
	float GetFixedTimeStep() const { return FixedTimeStep; }

	FBox3DPostStepDelegate OnPostStep;
	FBox3DSyncRenderDelegate OnSyncRender;
	FBox3DContactEventsDelegate OnContactEvents;
	FBox3DSensorEventsDelegate OnSensorEvents;

private:
	void StepOnce();
	void DispatchBodyEvents();
	void CreateSmokeTestScene();

	b3WorldId WorldId = b3_nullWorldId;
	b3BodyId SmokeSphereBodyId = b3_nullBodyId;

	float FixedTimeStep = 1.0f / 60.0f;
	int32 SubStepCount = 4;

	bool bIsStepping = false;
	float Accumulator = 0.0f;
	int64 StepCount = 0;
	int64 TotalMoveEvents = 0;
};
