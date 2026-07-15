// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/WorldSubsystem.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
#include "box3d/types.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DWorldSubsystem.generated.h"

class ABox3DBodyActor;
class UBox3DBodyComponent;
class UBox3DWorldSubsystem;

/**
 * Dedicated, game-thread-only solver tick. UTickableWorldSubsystem does not
 * provide a tick group or prerequisite graph, so the subsystem owns this
 * registered function instead of relying on its generic tickable slot.
 */
USTRUCT()
struct BOX3DRUNTIME_API FBox3DWorldTickFunction : public FTickFunction
{
	GENERATED_BODY()

	FBox3DWorldTickFunction();

	virtual void ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent) override;
	virtual FString DiagnosticMessage() override;
	virtual FName DiagnosticContext(bool bDetailed) override;

	UBox3DWorldSubsystem* Target = nullptr;
};

template<>
struct TStructOpsTypeTraits<FBox3DWorldTickFunction> : public TStructOpsTypeTraitsBase2<FBox3DWorldTickFunction>
{
	enum
	{
		WithCopy = false
	};
};

/** Result of UBox3DWorldSubsystem::LineTraceSingle. All values in UE units. */
USTRUCT(BlueprintType)
struct FBox3DHitResult
{
	GENERATED_BODY()

	/** True if the ray hit a shape; the other fields are only valid then. */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D")
	bool bBlockingHit = false;

	/** World-space hit point (cm). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D")
	FVector ImpactPoint = FVector::ZeroVector;

	/** World-space surface normal at the hit. */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D")
	FVector ImpactNormal = FVector::ZeroVector;

	/** Distance from ray start to the hit point (cm). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D")
	float Distance = 0.0f;

	/** Actor owning the hit body, if the body was created by a plugin component
	 *  (null for bodies created directly via the C API, e.g. demo grounds). */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D")
	TObjectPtr<AActor> HitActor = nullptr;

	/** Component owning the hit body, if any. */
	UPROPERTY(BlueprintReadOnly, Category = "Box3D")
	TObjectPtr<USceneComponent> HitComponent = nullptr;
};

/** Broadcast immediately before every fixed simulation step (bIsStepping is
 *  still false, so listeners may call world/body APIs — e.g. apply forces).
 *  StepIndex is the count of steps already completed; GetSimTimeSeconds()
 *  returns the deterministic sim clock at the start of the step to come. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FBox3DPreStepDelegate, UBox3DWorldSubsystem&, int64 /*StepIndex*/);
/** Broadcast after every fixed simulation step (events already dispatched). */
DECLARE_MULTICAST_DELEGATE_TwoParams(FBox3DPostStepDelegate, UBox3DWorldSubsystem&, int64 /*StepIndex*/);
/** Broadcast once per engine frame after stepping; Alpha in [0,1) interpolates prev->curr fixed-step poses. */
DECLARE_MULTICAST_DELEGATE_OneParam(FBox3DSyncRenderDelegate, float /*Alpha*/);
/** Contact/sensor event arrays for the step just completed. Pointers valid only during the broadcast. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FBox3DContactEventsDelegate, UBox3DWorldSubsystem&, const b3ContactEvents&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FBox3DSensorEventsDelegate, UBox3DWorldSubsystem&, const b3SensorEvents&);

enum class EBox3DCommandCompletion : uint8
{
	Executed,
	Cancelled
};

struct FBox3DCommandSubmission
{
	uint64 Sequence = 0;
	bool bAccepted = false;
};

using FBox3DWorldCommand = TFunction<void(UBox3DWorldSubsystem&)>;
using FBox3DCommandCompletionCallback = TFunction<void(EBox3DCommandCompletion)>;

/**
 * Lifetime-independent producer handle for the world command queue. Retain this
 * on worker threads instead of retaining the UWorld subsystem. Submit touches
 * shared queue state only; after teardown it rejects synchronously with no
 * sequence and does not invoke the completion callback.
 */
class BOX3DRUNTIME_API FBox3DCommandEndpoint
{
public:
	FBox3DCommandSubmission Submit(
		FBox3DWorldCommand Command,
		FBox3DCommandCompletionCallback Completion = {});
	uint64 GetGeneration() const;

private:
	struct FState;
	explicit FBox3DCommandEndpoint(uint64 Generation);
	bool Drain(UBox3DWorldSubsystem& Subsystem);
	void CloseAndCancel();

	TSharedRef<FState, ESPMode::ThreadSafe> State;

	friend class UBox3DWorldSubsystem;
};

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
	/** The generic tickable slot is deliberately disabled: PrePhysicsTick owns
	 * the sole engine-driven solver invocation and supports prerequisites. */
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Never; }
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** The registered solver tick. Producers may add themselves as prerequisites
	 * here; consumers may add this tick as a prerequisite of their own tick.
	 * Access and prerequisite changes must be made on the game thread. */
	FTickFunction& GetPrePhysicsTickFunction() { return PrePhysicsTick; }
	const FTickFunction& GetPrePhysicsTickFunction() const { return PrePhysicsTick; }

	/** Raw world handle. Do not step it yourself; do not use while IsStepping(). */
	b3WorldId GetBox3DWorldId() const { return WorldId; }

	bool IsStepping() const { return bIsStepping; }
	int64 GetStepCount() const { return StepCount; }
	float GetFixedTimeStep() const { return FixedTimeStep; }
	/** Obtain on the game thread, then retain this endpoint for any-thread submissions. */
	TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> GetCommandEndpoint() const;

#if WITH_DEV_AUTOMATION_TESTS
	/** One-shot probe used only to prove submission after bIsStepping becomes true. */
	void ArmDuringStepSubmissionForTesting(FBox3DWorldCommand Command);
	FBox3DCommandSubmission GetDuringStepSubmissionForTesting() const { return DuringStepTestSubmission; }
#endif

	/**
	 * Accumulated simulation time in seconds, advanced by exactly one fixed
	 * timestep per completed step (NOT engine/world time). This is the
	 * deterministic sim clock: two worlds stepped the same number of times
	 * report the same value regardless of frame pacing. Use it — not
	 * GetWorld()->GetTimeSeconds() — for anything that must replay identically
	 * (e.g. buoyancy wave phase).
	 */
	double GetSimTimeSeconds() const { return SimTimeSeconds; }

	FBox3DPreStepDelegate OnPreStep;
	FBox3DPostStepDelegate OnPostStep;
	FBox3DSyncRenderDelegate OnSyncRender;
	FBox3DContactEventsDelegate OnContactEvents;
	FBox3DSensorEventsDelegate OnSensorEvents;

	// --- Simulate-mode interaction (ports of the samples host's mouse scheme) ---

	/** Spawn a bullet-enabled projectile sphere with a visible mesh, fired along Direction. UE units (cm). */
	ABox3DBodyActor* ShootProjectile(const FVector& Origin, const FVector& Direction, float SpeedCmPerS = 2000.0f, float RadiusCm = 25.0f, float DensityScale = 4.0f);

	/** Grab the dynamic body under the ray with a kinematic mouse body + motor joint. RayDirection length = max distance. */
	bool TryGrabBody(const FVector& RayOrigin, const FVector& RayDirection);

	/** Move the drag target; same ray convention: target = origin + GrabFraction * direction. */
	void UpdateGrab(const FVector& RayOrigin, const FVector& RayDirection);

	void ReleaseGrab();

	bool IsGrabbing() const;

	/**
	 * Cast a ray from Start to End (UE world space, cm) and return the closest
	 * hit. Returns false with an empty OutHit on a miss. Must not be called
	 * during a simulation step (asserted).
	 */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Physics")
	bool LineTraceSingle(FVector Start, FVector End, FBox3DHitResult& OutHit) const;

private:
	void StepOnce();
	bool DrainCommandQueue();
	void CloseAndCancelCommandQueue();
	void DispatchBodyEvents();
	void DispatchContactEvents();
	/** Map a shape to the UBox3DBodyComponent that owns its body, or null (C-API
	 *  bodies, instanced bodies, or a destroyed shape). */
	UBox3DBodyComponent* ResolveBodyComponent(b3ShapeId ShapeId) const;
	void CreateSmokeTestScene();

	b3WorldId WorldId = b3_nullWorldId;
	b3BodyId SmokeSphereBodyId = b3_nullBodyId;
	FBox3DWorldTickFunction PrePhysicsTick;

	// Grab state: kinematic "mouse" body dragged to the target point each fixed
	// step; a motor joint springs the grabbed body toward it (samples scheme).
	b3BodyId MouseBodyId = b3_nullBodyId;
	b3JointId MouseJointId = b3_nullJointId;
	b3Pos MouseTargetB3 = { 0.0, 0.0, 0.0 };
	float GrabFraction = 0.0f;

	float FixedTimeStep = 1.0f / 60.0f;
	int32 SubStepCount = 4;

	bool bIsStepping = false;
	bool bSubsystemDeinitialized = false;
	float Accumulator = 0.0f;
	int64 StepCount = 0;
	double SimTimeSeconds = 0.0;
	int64 TotalMoveEvents = 0;

	TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> CommandEndpoint;

#if WITH_DEV_AUTOMATION_TESTS
	FBox3DWorldCommand DuringStepTestCommand;
	FBox3DCommandSubmission DuringStepTestSubmission;
#endif
};
