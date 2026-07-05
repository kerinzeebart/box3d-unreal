#include "Box3DSampleActor.h"
#include "Box3DInstancedBodiesComponent.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "Box3DWorldSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

ABox3DSampleActor::ABox3DSampleActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	Bodies = CreateDefaultSubobject<UBox3DInstancedBodiesComponent>(TEXT("Bodies"));
	Bodies->SetupAttachment(SceneRoot);

	GroundMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GroundMesh"));
	GroundMesh->SetupAttachment(SceneRoot);
	GroundMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	GroundMesh->SetGenerateOverlapEvents(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Bodies->SetStaticMesh(CubeMesh.Object);
		GroundMesh->SetStaticMesh(CubeMesh.Object);
	}
}

void ABox3DSampleActor::BeginPlay()
{
	Super::BeginPlay();

	// Ground top surface at the actor Z (engine cube is 100 cm).
	GroundMesh->SetRelativeLocation(FVector(0, 0, -GroundHalfExtent.Z));
	GroundMesh->SetRelativeScale3D(GroundHalfExtent * 2.0 / 100.0);

	Subsystem = GetWorld()->GetSubsystem<UBox3DWorldSubsystem>();
	if (!Subsystem)
	{
		UE_LOG(LogBox3D, Warning, TEXT("%s: no Box3D subsystem; demo scene not built"), *GetName());
		return;
	}

	b3BodyDef GroundDef = b3DefaultBodyDef();
	GroundDef.type = b3_staticBody;
	GroundDef.position = Box3DMath::ToB3Pos(GetActorLocation() - FVector(0, 0, GroundHalfExtent.Z));
	GroundBodyId = b3CreateBody(Subsystem->GetBox3DWorldId(), &GroundDef);

	const b3BoxHull GroundHull = b3MakeBoxHull(
		float(GroundHalfExtent.X * Box3DMath::UEToMeters),
		float(GroundHalfExtent.Y * Box3DMath::UEToMeters),
		float(GroundHalfExtent.Z * Box3DMath::UEToMeters));
	b3ShapeDef GroundShapeDef = b3DefaultShapeDef();
	b3CreateHullShape(GroundBodyId, &GroundShapeDef, &GroundHull.base);

	BuildScene();

	UE_LOG(LogBox3D, Log, TEXT("%s: built demo scene with %d bodies"), *GetName(), Bodies->GetBox3DBodyCount());
}

void ABox3DSampleActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (b3Body_IsValid(GroundBodyId))
	{
		checkf(!Subsystem || !Subsystem->IsStepping(), TEXT("Cannot destroy Box3D bodies during a simulation step"));
		b3DestroyBody(GroundBodyId);
	}
	GroundBodyId = b3_nullBodyId;
	Super::EndPlay(EndPlayReason);
}

int32 ABox3DSampleActor::AddBox(const FVector& RelCenter, const FQuat& Rotation, const FVector& HalfExtentCm,
	float Density, float Friction, float Restitution)
{
	const FTransform Transform(Rotation, GetActorLocation() + RelCenter, HalfExtentCm * 2.0 / 100.0);
	return Bodies->AddBox3DInstance(Transform, EBox3DShapeKind::Box, HalfExtentCm, Density, Friction, Restitution);
}

int32 ABox3DSampleActor::AddSphere(const FVector& RelCenter, float RadiusCm, float Density)
{
	const FTransform Transform(FQuat::Identity, GetActorLocation() + RelCenter, FVector(RadiusCm * 2.0 / 100.0));
	return Bodies->AddBox3DInstance(Transform, EBox3DShapeKind::Sphere, FVector(RadiusCm), Density);
}
