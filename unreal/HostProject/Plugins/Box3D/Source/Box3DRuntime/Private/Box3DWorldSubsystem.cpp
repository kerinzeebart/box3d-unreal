// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DWorldSubsystem.h"
#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBodyTypes.h"
#include "Box3DDebugDraw.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "Box3DSettings.h"
#include "Box3DSphereShapeComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"

#include <atomic>

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static TAutoConsoleVariable<bool> CVarBox3DSmokeTest(
	TEXT("box3d.SmokeTest"),
	false,
	TEXT("Spawn a falling sphere over a static ground when a Box3D world is created and log its settling height."));

static TAutoConsoleVariable<float> CVarBox3DHz(
	TEXT("box3d.Hz"),
	60.0f,
	TEXT("Fixed simulation frequency (steps per second). Read at world creation."));

static TAutoConsoleVariable<int32> CVarBox3DSubSteps(
	TEXT("box3d.SubSteps"),
	4,
	TEXT("Box3D sub-step count per fixed step. Read at world creation."));

static TAutoConsoleVariable<int32> CVarBox3DWorkers(
	TEXT("box3d.Workers"),
	0,
	TEXT("Box3D worker thread count; 0 = logical cores incl. hyperthreads / 2 (clamped to [1,8]). Read at world creation."));

static TAutoConsoleVariable<bool> CVarBox3DDebugDraw(
	TEXT("box3d.DebugDraw"),
	false,
	TEXT("Draw Box3D debug data (joints, per-shape bounds, contacts) as one-frame debug lines."));

static TAutoConsoleVariable<float> CVarBox3DHitEventThreshold(
	TEXT("box3d.HitEventThreshold"),
	1.0f,
	TEXT("Collision speed (m/s) above which a shape with hit events enabled generates a b3ContactHitEvent. Read at world creation."));

struct FBox3DCommandEndpoint::FState
{
	struct FQueuedCommand
	{
		uint64 Sequence = 0;
		FBox3DWorldCommand Execute;
		FBox3DCommandCompletionCallback Completion;
	};

	FCriticalSection Mutex;
	TArray<FQueuedCommand> Pending;
	uint64 Generation = 0;
	uint64 NextSequence = 1;
	bool bIntakeOpen = true;
};

FBox3DCommandEndpoint::FBox3DCommandEndpoint(uint64 Generation)
	: State(MakeShared<FState, ESPMode::ThreadSafe>())
{
	check(Generation != 0);
	State->Generation = Generation;
}

uint64 FBox3DCommandEndpoint::GetGeneration() const
{
	return State->Generation;
}

FBox3DCommandSubmission FBox3DCommandEndpoint::Submit(
	FBox3DWorldCommand Command,
	FBox3DCommandCompletionCallback Completion)
{
	FScopeLock Lock(&State->Mutex);
	if (!State->bIntakeOpen || !Command || State->NextSequence == MAX_uint64)
	{
		// Rejection is synchronous. In particular, Completion is deliberately
		// not called because the command was never accepted by this endpoint.
		return {};
	}

	FState::FQueuedCommand& Queued = State->Pending.Emplace_GetRef();
	Queued.Sequence = State->NextSequence++;
	Queued.Execute = MoveTemp(Command);
	Queued.Completion = MoveTemp(Completion);
	return { Queued.Sequence, true };
}

bool FBox3DCommandEndpoint::Drain(UBox3DWorldSubsystem& Subsystem)
{
	check(IsInGameThread());

	TArray<FState::FQueuedCommand> Snapshot;
	{
		FScopeLock Lock(&State->Mutex);
		Swap(Snapshot, State->Pending);
	}

	for (int32 Index = 0; Index < Snapshot.Num(); ++Index)
	{
		FState::FQueuedCommand& Queued = Snapshot[Index];
		Queued.Execute(Subsystem);

		if (Queued.Completion)
		{
			Queued.Completion(EBox3DCommandCompletion::Executed);
		}

		bool bStillOpen = false;
		{
			FScopeLock Lock(&State->Mutex);
			bStillOpen = State->bIntakeOpen;
		}
		if (!bStillOpen)
		{
			for (++Index; Index < Snapshot.Num(); ++Index)
			{
				if (Snapshot[Index].Completion)
				{
					Snapshot[Index].Completion(EBox3DCommandCompletion::Cancelled);
				}
			}
			return false;
		}
	}
	return true;
}

void FBox3DCommandEndpoint::CloseAndCancel()
{
	check(IsInGameThread());

	TArray<FState::FQueuedCommand> Cancelled;
	{
		FScopeLock Lock(&State->Mutex);
		State->bIntakeOpen = false;
		Swap(Cancelled, State->Pending);
	}

	for (FState::FQueuedCommand& Queued : Cancelled)
	{
		if (Queued.Completion)
		{
			Queued.Completion(EBox3DCommandCompletion::Cancelled);
		}
	}
}

FBox3DWorldTickFunction::FBox3DWorldTickFunction()
{
	// This synchronous solver owns UObjects and a Box3D world; never let the
	// tick manager move it off the game thread or defer it past PrePhysics.
	TickGroup = TG_PrePhysics;
	EndTickGroup = TG_PrePhysics;
	bCanEverTick = true;
	bStartWithTickEnabled = true;
	bAllowTickOnDedicatedServer = true;
	bAllowTickBatching = false;
	bRunOnAnyThread = false;
}

void FBox3DWorldTickFunction::ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	check(IsInGameThread());
	if (Target)
	{
		Target->Tick(DeltaTime);
	}
}

FString FBox3DWorldTickFunction::DiagnosticMessage()
{
	return Target
		? FString::Printf(TEXT("Box3D PrePhysics solver (%s)"), *GetNameSafe(Target->GetWorld()))
		: TEXT("Box3D PrePhysics solver (unbound)");
}

FName FBox3DWorldTickFunction::DiagnosticContext(bool bDetailed)
{
	return TEXT("Box3D");
}

void UBox3DWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	check(IsInGameThread());
	bSubsystemDeinitialized = false;

	static std::atomic<uint64> NextGeneration { 1 };
	uint64 Generation = NextGeneration.load(std::memory_order_relaxed);
	do
	{
		checkf(Generation != 0 && Generation != MAX_uint64, TEXT("Box3D command generation exhausted"));
	}
	while (!NextGeneration.compare_exchange_weak(
		Generation, Generation + 1, std::memory_order_relaxed, std::memory_order_relaxed));
	CommandEndpoint = TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe>(new FBox3DCommandEndpoint(Generation));

	FixedTimeStep = 1.0f / FMath::Clamp(CVarBox3DHz.GetValueOnGameThread(), 15.0f, 240.0f);
	SubStepCount = FMath::Clamp(CVarBox3DSubSteps.GetValueOnGameThread(), 1, 16);

	const int32 RequestedWorkers = CVarBox3DWorkers.GetValueOnGameThread();
	const int32 AutoWorkers = FMath::Clamp(FPlatformMisc::NumberOfCoresIncludingHyperthreads() / 2, 1, 8);

	b3WorldDef WorldDef = b3DefaultWorldDef();
	const UBox3DSettings* Settings = GetDefault<UBox3DSettings>();
	const FVector GravityCmPerSecondSquared = Settings->bUseWorldGravity
		? FVector(0.0, 0.0, GetWorld()->GetGravityZ())
		: Settings->GravityCmPerSecondSquared;
	WorldDef.gravity = Box3DMath::ToB3Vector(GravityCmPerSecondSquared);
	WorldDef.workerCount = RequestedWorkers > 0 ? RequestedWorkers : AutoWorkers;

	const int32 WorldCountBeforeCreate = b3GetWorldCount();
	WorldId = b3CreateWorld(&WorldDef);
	checkf(b3World_IsValid(WorldId), TEXT("b3CreateWorld failed (128-world limit reached?)"));
	checkf(b3GetWorldCount() == WorldCountBeforeCreate + 1,
		TEXT("Box3D world count did not advance by one when creating %s"), *GetWorld()->GetName());

	b3World_SetHitEventThreshold(WorldId, CVarBox3DHitEventThreshold.GetValueOnGameThread());

	UE_LOG(LogBox3D, Log, TEXT("Box3D world created for %s (%.0f Hz, %d substeps, workers=%u, worlds alive=%d)"),
		*GetWorld()->GetName(), 1.0f / FixedTimeStep, SubStepCount, WorldDef.workerCount, b3GetWorldCount());

	if (CVarBox3DSmokeTest.GetValueOnGameThread())
	{
		CreateSmokeTestScene();
	}

	check(IsInGameThread());
	checkf(!PrePhysicsTick.IsTickFunctionRegistered(), TEXT("Box3D PrePhysics tick was already registered for %s"), *GetWorld()->GetName());
	checkf(GetWorld()->PersistentLevel, TEXT("Box3D PrePhysics tick requires a persistent level for %s"), *GetWorld()->GetName());
	PrePhysicsTick.Target = this;
	PrePhysicsTick.RegisterTickFunction(GetWorld()->PersistentLevel);
	PrePhysicsTick.SetTickFunctionEnable(true);
}

void UBox3DWorldSubsystem::Deinitialize()
{
	check(IsInGameThread());
	if (bSubsystemDeinitialized)
	{
		return;
	}
	bSubsystemDeinitialized = true;

	// Clear Target before unregistering: Unreal permits an already-queued tick
	// to finish this frame, and that tick must become a harmless no-op.
	PrePhysicsTick.Target = nullptr;
	PrePhysicsTick.UnRegisterTickFunction();
	CloseAndCancelCommandQueue();

	if (b3World_IsValid(WorldId))
	{
		ReleaseGrab();
		const b3Counters CountersBeforeDestroy = b3World_GetCounters(WorldId);
		const int32 WorldCountBeforeDestroy = b3GetWorldCount();
		b3DestroyWorld(WorldId);
		const int32 WorldsAlive = b3GetWorldCount();
		ensureMsgf(WorldsAlive == WorldCountBeforeDestroy - 1,
			TEXT("Box3D world teardown did not reduce the native world count for %s: expected %d worlds alive, found %d"),
			*GetWorld()->GetName(), WorldCountBeforeDestroy - 1, WorldsAlive);
		UE_LOG(LogBox3D, Log, TEXT("Box3D world destroyed for %s after %lld steps (%lld move events, %d bodies, %d shapes, %d joints before teardown, worlds alive=%d)"),
			*GetWorld()->GetName(), StepCount, TotalMoveEvents, CountersBeforeDestroy.bodyCount,
			CountersBeforeDestroy.shapeCount, CountersBeforeDestroy.jointCount, WorldsAlive);
	}
	WorldId = b3_nullWorldId;
	SmokeSphereBodyId = b3_nullBodyId;

	Super::Deinitialize();
}

TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> UBox3DWorldSubsystem::GetCommandEndpoint() const
{
	check(IsInGameThread());
	return CommandEndpoint;
}

bool UBox3DWorldSubsystem::DrainCommandQueue()
{
	check(IsInGameThread());
	checkf(!bIsStepping, TEXT("Cannot drain Box3D commands during a simulation step"));
	return CommandEndpoint && CommandEndpoint->Drain(*this);
}

void UBox3DWorldSubsystem::CloseAndCancelCommandQueue()
{
	check(IsInGameThread());

	if (CommandEndpoint)
	{
		CommandEndpoint->CloseAndCancel();
	}
}

#if WITH_DEV_AUTOMATION_TESTS
void UBox3DWorldSubsystem::ArmDuringStepSubmissionForTesting(FBox3DWorldCommand Command)
{
	check(IsInGameThread());
	DuringStepTestCommand = MoveTemp(Command);
	DuringStepTestSubmission = {};
}
#endif

bool UBox3DWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UBox3DWorldSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	check(IsInGameThread());

	if (!b3World_IsValid(WorldId))
	{
		return;
	}

	// Fixed-timestep accumulator; clamp so a hitch cannot spiral.
	Accumulator = FMath::Min(Accumulator + DeltaTime, 0.25f);
	while (Accumulator >= FixedTimeStep)
	{
		StepOnce();
		Accumulator -= FixedTimeStep;
		if (!b3World_IsValid(WorldId))
		{
			return;
		}
	}

	// Render interpolation: components lerp prev->curr fixed-step poses.
	OnSyncRender.Broadcast(Accumulator / FixedTimeStep);

	if (CVarBox3DDebugDraw.GetValueOnGameThread())
	{
		Box3DDebugDraw::Draw(GetWorld(), WorldId);
	}
}

void UBox3DWorldSubsystem::StepOnce()
{
	if (!DrainCommandQueue() || !b3World_IsValid(WorldId))
	{
		return;
	}

	// Drive the kinematic mouse body toward the drag target (samples do this
	// once per fixed step before b3World_Step; see samples/sample.cpp Step()).
	if (b3Body_IsValid(MouseBodyId))
	{
		b3Body_SetTargetTransform(MouseBodyId, { MouseTargetB3, b3Quat_identity }, FixedTimeStep, true);
	}

	// Pre-step hook: fires while bIsStepping is false so listeners (e.g. the
	// buoyancy component) may read body poses and apply forces for the step
	// about to run. SimTimeSeconds is the deterministic clock at this step's
	// start; it is advanced only after the step completes.
	OnPreStep.Broadcast(*this, StepCount);

	{
		bIsStepping = true;
		ON_SCOPE_EXIT { bIsStepping = false; };
#if WITH_DEV_AUTOMATION_TESTS
		if (DuringStepTestCommand)
		{
			DuringStepTestSubmission = CommandEndpoint->Submit(MoveTemp(DuringStepTestCommand));
		}
#endif
		b3World_Step(WorldId, FixedTimeStep, SubStepCount);
	}

	++StepCount;
	SimTimeSeconds += FixedTimeStep;

	DispatchBodyEvents();

	DispatchContactEvents();

	if (OnSensorEvents.IsBound())
	{
		const b3SensorEvents Events = b3World_GetSensorEvents(WorldId);
		OnSensorEvents.Broadcast(*this, Events);
	}

	OnPostStep.Broadcast(*this, StepCount);

	// Smoke-test logging (box3d.SmokeTest 1): prove stepping and event flow.
	if (StepCount == 60 && b3Body_IsValid(SmokeSphereBodyId))
	{
		const b3Counters Counters = b3World_GetCounters(WorldId);
		const b3Pos Position = b3Body_GetPosition(SmokeSphereBodyId);
		UE_LOG(LogBox3D, Log, TEXT("Box3D smoke: 60 steps, bodies=%d, move events=%lld, sphere at (%.3f, %.3f, %.3f) m"),
			Counters.bodyCount, TotalMoveEvents, Position.x, Position.y, Position.z);
	}
}

void UBox3DWorldSubsystem::DispatchBodyEvents()
{
	const b3BodyEvents Events = b3World_GetBodyEvents(WorldId);
	TotalMoveEvents += Events.moveCount;

	for (int32 i = 0; i < Events.moveCount; ++i)
	{
		const b3BodyMoveEvent& Move = Events.moveEvents[i];
		// A sink invoked earlier in this loop can destroy OTHER actors (gameplay
		// reacting to movement); their bodies die synchronously in EndPlay, but
		// their already-captured move events remain later in this array. The
		// generation check rejects those so a dead body's userData/sink is never
		// touched. (Bodies destroyed between ticks are safe without this: the
		// array is cleared at the start of every b3World_Step.)
		if (!b3Body_IsValid(Move.bodyId))
		{
			continue;
		}
		if (const FBox3DBodyUserData* UserData = static_cast<const FBox3DBodyUserData*>(Move.userData))
		{
			if (UserData->Sink)
			{
				UserData->Sink->OnBox3DBodyMoved(UserData->InstanceIndex, Move.transform, Move.fellAsleep);
			}
		}
	}
}

void UBox3DWorldSubsystem::DispatchContactEvents()
{
	const b3ContactEvents Events = b3World_GetContactEvents(WorldId);
	if (Events.beginCount == 0 && Events.endCount == 0 && Events.hitCount == 0)
	{
		return;
	}

	if (OnContactEvents.IsBound())
	{
		OnContactEvents.Broadcast(*this, Events);
	}

	// Route begin/end touch events to each involved body component's Blueprint
	// delegate, passing the OTHER body's actor/component. A handler may destroy
	// actors, so re-check IsValid before firing the second component; end-touch
	// shapes may already be destroyed, which ResolveBodyComponent guards.
	for (int32 i = 0; i < Events.beginCount; ++i)
	{
		UBox3DBodyComponent* A = ResolveBodyComponent(Events.beginEvents[i].shapeIdA);
		UBox3DBodyComponent* B = ResolveBodyComponent(Events.beginEvents[i].shapeIdB);
		if (IsValid(A)) { A->NotifyBox3DContact(true, IsValid(B) ? B->GetOwner() : nullptr, B); }
		if (IsValid(B)) { B->NotifyBox3DContact(true, IsValid(A) ? A->GetOwner() : nullptr, A); }
	}
	for (int32 i = 0; i < Events.endCount; ++i)
	{
		UBox3DBodyComponent* A = ResolveBodyComponent(Events.endEvents[i].shapeIdA);
		UBox3DBodyComponent* B = ResolveBodyComponent(Events.endEvents[i].shapeIdB);
		if (IsValid(A)) { A->NotifyBox3DContact(false, IsValid(B) ? B->GetOwner() : nullptr, B); }
		if (IsValid(B)) { B->NotifyBox3DContact(false, IsValid(A) ? A->GetOwner() : nullptr, A); }
	}

	// Hit events: same shape->component resolution and mid-dispatch-destroy
	// guard as begin/end above. b3ContactHitEvent.normal points from shape A
	// to shape B; body B (the shape passed second into the collision, e.g.
	// the sphere in a hull-vs-sphere pair) receives it unchanged, body A
	// receives the negation, so each listener's ImpactNormal points away
	// from the OTHER body and into itself -- e.g. a falling sphere's own hit
	// normal points up, away from the ground it landed on (see
	// FBox3DHitSignature doc comment; verified by the handedness assertion
	// in Box3D.Combat.HitEventFires).
	for (int32 i = 0; i < Events.hitCount; ++i)
	{
		const b3ContactHitEvent& Hit = Events.hitEvents[i];
		UBox3DBodyComponent* A = ResolveBodyComponent(Hit.shapeIdA);
		UBox3DBodyComponent* B = ResolveBodyComponent(Hit.shapeIdB);
		const FVector ImpactPoint = Box3DMath::ToUEPos(Hit.point);
		const FVector NormalAtoB = Box3DMath::ToUEDirection(Hit.normal);
		const float ApproachSpeedCmS = Box3DMath::ToUESpeed(Hit.approachSpeed);
		if (IsValid(A)) { A->NotifyBox3DHit(IsValid(B) ? B->GetOwner() : nullptr, ImpactPoint, -NormalAtoB, ApproachSpeedCmS); }
		if (IsValid(B)) { B->NotifyBox3DHit(IsValid(A) ? A->GetOwner() : nullptr, ImpactPoint, NormalAtoB, ApproachSpeedCmS); }
	}
}

UBox3DBodyComponent* UBox3DWorldSubsystem::ResolveBodyComponent(b3ShapeId ShapeId) const
{
	if (!b3Shape_IsValid(ShapeId))
	{
		return nullptr;
	}
	const b3BodyId Body = b3Shape_GetBody(ShapeId);
	if (const FBox3DBodyUserData* UserData = static_cast<const FBox3DBodyUserData*>(b3Body_GetUserData(Body)))
	{
		if (UserData->Sink)
		{
			return Cast<UBox3DBodyComponent>(UserData->Sink->GetBox3DSinkObject());
		}
	}
	return nullptr;
}

void UBox3DWorldSubsystem::CreateSmokeTestScene()
{
	b3BodyDef GroundDef = b3DefaultBodyDef();
	GroundDef.type = b3_staticBody;
	GroundDef.position = { 0.0, 0.0, -0.5 };
	const b3BodyId GroundId = b3CreateBody(WorldId, &GroundDef);

	const b3BoxHull GroundHull = b3MakeBoxHull(50.0f, 50.0f, 0.5f);
	b3ShapeDef GroundShapeDef = b3DefaultShapeDef();
	b3CreateHullShape(GroundId, &GroundShapeDef, &GroundHull.base);

	b3BodyDef SphereDef = b3DefaultBodyDef();
	SphereDef.type = b3_dynamicBody;
	SphereDef.position = { 0.0, 0.0, 5.0 };
	SmokeSphereBodyId = b3CreateBody(WorldId, &SphereDef);

	const b3Sphere Sphere = { { 0.0f, 0.0f, 0.0f }, 0.5f };
	b3ShapeDef SphereShapeDef = b3DefaultShapeDef();
	b3CreateSphereShape(SmokeSphereBodyId, &SphereShapeDef, &Sphere);

	UE_LOG(LogBox3D, Log, TEXT("Box3D smoke: scene created (ground + sphere at z=5)"));
}

ABox3DBodyActor* UBox3DWorldSubsystem::ShootProjectile(const FVector& Origin, const FVector& Direction, float SpeedCmPerS, float RadiusCm, float DensityScale)
{
	if (!b3World_IsValid(WorldId))
	{
		return nullptr;
	}
	checkf(!bIsStepping, TEXT("Cannot shoot Box3D projectiles during a simulation step"));

	const FVector Dir = Direction.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		UE_LOG(LogBox3D, Warning, TEXT("ShootProjectile: zero direction; no projectile spawned"));
		return nullptr;
	}

	// Upstream spawns at origin + 2 m along the launch direction (samples MouseDown).
	const FTransform SpawnTransform(FQuat::Identity, Origin + Dir * 200.0);

	ABox3DBodyActor* Actor = GetWorld()->SpawnActorDeferred<ABox3DBodyActor>(ABox3DBodyActor::StaticClass(), SpawnTransform);
	if (!Actor)
	{
		return nullptr;
	}

	UBox3DBodyComponent* Body = Actor->GetBodyComponent();
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->InitialLinearVelocity = Dir * SpeedCmPerS;
	Body->bIsBullet = true;

	if (UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
	{
		Actor->GetMeshComponent()->SetStaticMesh(SphereMesh);
	}
	Actor->GetMeshComponent()->SetRelativeScale3D(FVector(2.0 * RadiusCm / 100.0));

	UBox3DSphereShapeComponent* Shape = NewObject<UBox3DSphereShapeComponent>(Actor);
	Shape->Radius = RadiusCm;
	Shape->Density = 1000.0f * DensityScale;
	Shape->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform);
	Shape->RegisterComponent();

	Actor->FinishSpawning(SpawnTransform);
	return Actor;
}

bool UBox3DWorldSubsystem::TryGrabBody(const FVector& RayOrigin, const FVector& RayDirection)
{
	if (!b3World_IsValid(WorldId))
	{
		return false;
	}
	checkf(!bIsStepping, TEXT("Cannot grab Box3D bodies during a simulation step"));

	ReleaseGrab();

	const b3RayResult Result = b3World_CastRayClosest(
		WorldId, Box3DMath::ToB3Pos(RayOrigin), Box3DMath::ToB3Vector(RayDirection), b3DefaultQueryFilter());
	if (!Result.hit)
	{
		return false;
	}

	const b3BodyId GrabbedBodyId = b3Shape_GetBody(Result.shapeId);
	if (b3Body_GetType(GrabbedBodyId) != b3_dynamicBody)
	{
		return false;
	}

	// Kinematic "mouse" body at the hit point; the motor joint springs the
	// grabbed body's local hit point toward it (samples/sample.cpp MouseDown).
	b3BodyDef MouseDef = b3DefaultBodyDef();
	MouseDef.type = b3_kinematicBody;
	MouseDef.position = Result.point;
	MouseDef.enableSleep = false;
	MouseBodyId = b3CreateBody(WorldId, &MouseDef);

	b3MotorJointDef JointDef = b3DefaultMotorJointDef();
	JointDef.base.bodyIdA = MouseBodyId;
	JointDef.base.bodyIdB = GrabbedBodyId;
	JointDef.base.localFrameB.p = b3Body_GetLocalPoint(GrabbedBodyId, Result.point);
	JointDef.linearHertz = 7.5f;
	JointDef.linearDampingRatio = 1.0f;

	const b3MassData MassData = b3Body_GetMassData(GrabbedBodyId);
	const float WeightN = MassData.mass * b3Length(b3World_GetGravity(WorldId));
	JointDef.maxSpringForce = 100.0f * WeightN;
	if (MassData.mass > 0.0f)
	{
		// Acts like angular friction: torque cap from the inertia lever arm.
		const float Trace = MassData.inertia.cx.x + MassData.inertia.cy.y + MassData.inertia.cz.z;
		const float Lever = FMath::Sqrt(Trace / (3.0f * MassData.mass));
		JointDef.maxVelocityTorque = 0.5f * Lever * WeightN;
	}

	MouseJointId = b3CreateMotorJoint(WorldId, &JointDef);
	b3Body_SetAwake(GrabbedBodyId, true);

	// Fraction of the given ray defines the drag plane distance for UpdateGrab.
	GrabFraction = Result.fraction;
	MouseTargetB3 = Result.point;
	return true;
}

void UBox3DWorldSubsystem::UpdateGrab(const FVector& RayOrigin, const FVector& RayDirection)
{
	if (!IsGrabbing())
	{
		return;
	}
	// Fraction is scale-free: compute the target in UE space, then convert once.
	MouseTargetB3 = Box3DMath::ToB3Pos(RayOrigin + GrabFraction * RayDirection);
}

void UBox3DWorldSubsystem::ReleaseGrab()
{
	checkf(!bIsStepping, TEXT("Cannot release a Box3D grab during a simulation step"));

	if (b3Joint_IsValid(MouseJointId))
	{
		b3DestroyJoint(MouseJointId, true);
	}
	if (b3Body_IsValid(MouseBodyId))
	{
		b3DestroyBody(MouseBodyId);
	}
	MouseJointId = b3_nullJointId;
	MouseBodyId = b3_nullBodyId;
	GrabFraction = 0.0f;
}

bool UBox3DWorldSubsystem::IsGrabbing() const
{
	return b3Joint_IsValid(MouseJointId);
}

TStatId UBox3DWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UBox3DWorldSubsystem, STATGROUP_Tickables);
}

bool UBox3DWorldSubsystem::LineTraceSingle(FVector Start, FVector End, FBox3DHitResult& OutHit) const
{
	OutHit = FBox3DHitResult();
	if (!b3World_IsValid(WorldId))
	{
		return false;
	}
	checkf(!bIsStepping, TEXT("LineTraceSingle called during a simulation step"));

	const b3RayResult Result = b3World_CastRayClosest(
		WorldId, Box3DMath::ToB3Pos(Start), Box3DMath::ToB3Vector(End - Start), b3DefaultQueryFilter());
	if (!Result.hit)
	{
		return false;
	}

	OutHit.bBlockingHit = true;
	OutHit.ImpactPoint = Box3DMath::ToUEPos(Result.point);
	OutHit.ImpactNormal = Box3DMath::ToUEDirection(Result.normal);
	OutHit.Distance = Result.fraction * static_cast<float>((End - Start).Size());

	// Resolve the owning component/actor when the body was created by a plugin
	// component (its user data carries the sink). Bodies made directly via the
	// C API (e.g. demo ground slabs) have no user data — leave actor/component null.
	const b3BodyId HitBody = b3Shape_GetBody(Result.shapeId);
	if (const FBox3DBodyUserData* UserData = static_cast<const FBox3DBodyUserData*>(b3Body_GetUserData(HitBody)))
	{
		if (UserData->Sink)
		{
			if (USceneComponent* Comp = Cast<USceneComponent>(UserData->Sink->GetBox3DSinkObject()))
			{
				OutHit.HitComponent = Comp;
				OutHit.HitActor = Comp->GetOwner();
			}
		}
	}
	return true;
}
