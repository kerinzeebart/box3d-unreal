#include "Box3DWorldSubsystem.h"
#include "Box3DRuntimeLog.h"
#include "HAL/PlatformMisc.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static TAutoConsoleVariable<bool> CVarBox3DSmokeTest(
	TEXT("box3d.SmokeTest"),
	true,
	TEXT("Spawn a falling sphere over a static ground when a Box3D world is created and log its settling height."));

void UBox3DWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	b3WorldDef WorldDef = b3DefaultWorldDef();
	// Phase 0 keeps UE's Z-up; full cm/handedness conversion arrives with Box3DMath.h.
	WorldDef.gravity = { 0.0f, 0.0f, -9.81f };
	// Performance cores only; Box3D gains little from hyperthreads/E-cores.
	WorldDef.workerCount = FMath::Clamp(FPlatformMisc::NumberOfCoresIncludingHyperthreads() / 2, 1, 8);

	WorldId = b3CreateWorld(&WorldDef);
	checkf(b3World_IsValid(WorldId), TEXT("b3CreateWorld failed (128-world limit reached?)"));

	UE_LOG(LogBox3D, Log, TEXT("Box3D world created for %s (workers=%u, worlds alive=%d)"),
		*GetWorld()->GetName(), WorldDef.workerCount, b3GetWorldCount());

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
}

void UBox3DWorldSubsystem::StepOnce()
{
	bIsStepping = true;
	b3World_Step(WorldId, FixedTimeStep, SubStepCount);
	bIsStepping = false;

	++StepCount;

	// Poll-after-step is the only supported event model; this also exercises
	// the path the transform-sync components will use.
	const b3BodyEvents BodyEvents = b3World_GetBodyEvents(WorldId);
	TotalMoveEvents += BodyEvents.moveCount;

	// Phase 0 exit criterion: prove 60 steps ran and the simulation moved.
	if (StepCount == 60)
	{
		const b3Counters Counters = b3World_GetCounters(WorldId);
		UE_LOG(LogBox3D, Log, TEXT("Box3D smoke: 60 steps done, bodies=%d, move events so far=%lld"),
			Counters.bodyCount, TotalMoveEvents);

		if (b3Body_IsValid(SmokeSphereBodyId))
		{
			const b3Pos Position = b3Body_GetPosition(SmokeSphereBodyId);
			UE_LOG(LogBox3D, Log, TEXT("Box3D smoke: sphere at (%.3f, %.3f, %.3f) m after 1 sim second (started at z=5)"),
				Position.x, Position.y, Position.z);
		}
	}
}

void UBox3DWorldSubsystem::CreateSmokeTestScene()
{
	// Static ground: 100 x 100 x 1 m box centered at z = -0.5 (top face at z = 0).
	b3BodyDef GroundDef = b3DefaultBodyDef();
	GroundDef.type = b3_staticBody;
	GroundDef.position = { 0.0, 0.0, -0.5 };
	const b3BodyId GroundId = b3CreateBody(WorldId, &GroundDef);

	const b3BoxHull GroundHull = b3MakeBoxHull(50.0f, 50.0f, 0.5f);
	b3ShapeDef GroundShapeDef = b3DefaultShapeDef();
	b3CreateHullShape(GroundId, &GroundShapeDef, &GroundHull.base);

	// Dynamic sphere dropped from 5 m; should settle at z == radius.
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
