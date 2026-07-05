#include "Box3DWorldSubsystem.h"
#include "Box3DBodyTypes.h"
#include "Box3DDebugDraw.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "HAL/PlatformMisc.h"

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
	TEXT("Box3D worker thread count; 0 = physical cores / 2 (clamped to [1,8]). Read at world creation."));

static TAutoConsoleVariable<bool> CVarBox3DDebugDraw(
	TEXT("box3d.DebugDraw"),
	false,
	TEXT("Draw Box3D debug data (joints, per-shape bounds, contacts) as one-frame debug lines."));

void UBox3DWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FixedTimeStep = 1.0f / FMath::Clamp(CVarBox3DHz.GetValueOnGameThread(), 15.0f, 240.0f);
	SubStepCount = FMath::Clamp(CVarBox3DSubSteps.GetValueOnGameThread(), 1, 16);

	const int32 RequestedWorkers = CVarBox3DWorkers.GetValueOnGameThread();
	const int32 AutoWorkers = FMath::Clamp(FPlatformMisc::NumberOfCoresIncludingHyperthreads() / 2, 1, 8);

	b3WorldDef WorldDef = b3DefaultWorldDef();
	WorldDef.gravity = Box3DMath::ToB3Vector(FVector(0.0, 0.0, GetWorld()->GetGravityZ()));
	WorldDef.workerCount = RequestedWorkers > 0 ? RequestedWorkers : AutoWorkers;

	WorldId = b3CreateWorld(&WorldDef);
	checkf(b3World_IsValid(WorldId), TEXT("b3CreateWorld failed (128-world limit reached?)"));

	UE_LOG(LogBox3D, Log, TEXT("Box3D world created for %s (%.0f Hz, %d substeps, workers=%u, worlds alive=%d)"),
		*GetWorld()->GetName(), 1.0f / FixedTimeStep, SubStepCount, WorldDef.workerCount, b3GetWorldCount());

	if (CVarBox3DSmokeTest.GetValueOnGameThread())
	{
		CreateSmokeTestScene();
	}
}

void UBox3DWorldSubsystem::Deinitialize()
{
	if (b3World_IsValid(WorldId))
	{
		b3DestroyWorld(WorldId);
		UE_LOG(LogBox3D, Log, TEXT("Box3D world destroyed for %s after %lld steps (%lld move events, worlds alive=%d)"),
			*GetWorld()->GetName(), StepCount, TotalMoveEvents, b3GetWorldCount());
	}
	WorldId = b3_nullWorldId;
	SmokeSphereBodyId = b3_nullBodyId;

	Super::Deinitialize();
}

bool UBox3DWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UBox3DWorldSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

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
	bIsStepping = true;
	b3World_Step(WorldId, FixedTimeStep, SubStepCount);
	bIsStepping = false;

	++StepCount;

	DispatchBodyEvents();

	if (OnContactEvents.IsBound())
	{
		const b3ContactEvents Events = b3World_GetContactEvents(WorldId);
		if (Events.beginCount > 0 || Events.endCount > 0 || Events.hitCount > 0)
		{
			OnContactEvents.Broadcast(*this, Events);
		}
	}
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
		if (const FBox3DBodyUserData* UserData = static_cast<const FBox3DBodyUserData*>(Move.userData))
		{
			if (UserData->Sink)
			{
				UserData->Sink->OnBox3DBodyMoved(UserData->InstanceIndex, Move.transform, Move.fellAsleep);
			}
		}
	}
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

TStatId UBox3DWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UBox3DWorldSubsystem, STATGROUP_Tickables);
}
