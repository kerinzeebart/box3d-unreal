// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DSampleActor.h"
#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DInstancedBodiesComponent.h"
#include "Box3DSphereShapeComponent.h"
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

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (CubeFinder.Succeeded())
	{
		CubeMesh = CubeFinder.Object;
		Bodies->SetStaticMesh(CubeMesh);
		GroundMesh->SetStaticMesh(CubeMesh);
	}
	if (SphereFinder.Succeeded())
	{
		SphereMesh = SphereFinder.Object;
	}
}

void ABox3DSampleActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// Editor preview (authoring parity): show the whole scene as visual-only
	// instances before Simulate is pressed. Game worlds build real bodies in
	// BeginPlay; there is no Box3D subsystem in editor worlds.
	if (GetWorld() && !GetWorld()->IsGameWorld())
	{
		GroundMesh->SetRelativeLocation(FVector(0, 0, -GroundHalfExtent.Z));
		GroundMesh->SetRelativeScale3D(GroundHalfExtent * 2.0 / 100.0);
		Bodies->ClearInstances();
		bPreviewBuild = true;
		BuildScene();
		bPreviewBuild = false;
	}
}

void ABox3DSampleActor::BeginPlay()
{
	Super::BeginPlay();

	// Ground top surface at the actor Z (engine cube is 100 cm).
	GroundMesh->SetRelativeLocation(FVector(0, 0, -GroundHalfExtent.Z));
	GroundMesh->SetRelativeScale3D(GroundHalfExtent * 2.0 / 100.0);

	// Drop any editor-preview instances carried into the game world duplicate.
	Bodies->ClearInstances();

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

	const b3Vec3 GroundExtent = Box3DMath::ToB3Extent(GroundHalfExtent);
	const b3BoxHull GroundHull = b3MakeBoxHull(GroundExtent.x, GroundExtent.y, GroundExtent.z);
	b3ShapeDef GroundShapeDef = b3DefaultShapeDef();
	b3CreateHullShape(GroundBodyId, &GroundShapeDef, &GroundHull.base);

	BuildScene();

	// The instances/body actors are each world-space Box3D bodies. The demo
	// actor itself is their editor-facing group handle, so root-transform
	// changes must be pushed to every member as one rigid transform. A gizmo
	// callback only submits to the world command endpoint; it never touches
	// Box3D directly.
	LastActorTransform = GetActorTransform();
	SceneRootTransformUpdatedHandle = SceneRoot->TransformUpdated.AddUObject(this,
		&ABox3DSampleActor::HandleSceneRootTransformUpdated);

	// Report the count from whichever path built the bodies: actor mode fills
	// BodyActors, instanced mode fills the ISM component. Logging only the ISM
	// count printed a misleading "0 bodies" for actor-mode demos.
	const int32 BuiltBodyCount = bUseActorBodies ? BodyActors.Num() : Bodies->GetBox3DBodyCount();
	UE_LOG(LogBox3D, Log, TEXT("%s: built demo scene with %d bodies (%s mode)"), *GetName(), BuiltBodyCount,
		bUseActorBodies ? TEXT("actor") : TEXT("instanced"));
}

void ABox3DSampleActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (SceneRoot && SceneRootTransformUpdatedHandle.IsValid())
	{
		SceneRoot->TransformUpdated.Remove(SceneRootTransformUpdatedHandle);
		SceneRootTransformUpdatedHandle.Reset();
	}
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
	if (bPreviewBuild)
	{
		return Bodies->AddInstance(FTransform(Rotation, GetActorLocation() + RelCenter, HalfExtentCm * 2.0 / 100.0), /*bWorldSpace*/ true);
	}
	if (bUseActorBodies)
	{
		return AddBodyActor(RelCenter, Rotation, /*bSphere*/ false, HalfExtentCm, Density, Friction, Restitution);
	}
	const FTransform Transform(Rotation, GetActorLocation() + RelCenter, HalfExtentCm * 2.0 / 100.0);
	return Bodies->AddBox3DInstance(Transform, EBox3DShapeKind::Box, HalfExtentCm, Density, Friction, Restitution);
}

int32 ABox3DSampleActor::AddSphere(const FVector& RelCenter, float RadiusCm, float Density)
{
	if (bPreviewBuild)
	{
		return Bodies->AddInstance(FTransform(FQuat::Identity, GetActorLocation() + RelCenter, FVector(RadiusCm * 2.0 / 100.0)), /*bWorldSpace*/ true);
	}
	if (bUseActorBodies)
	{
		return AddBodyActor(RelCenter, FQuat::Identity, /*bSphere*/ true, FVector(RadiusCm), Density, 0.6f, 0.0f);
	}
	const FTransform Transform(FQuat::Identity, GetActorLocation() + RelCenter, FVector(RadiusCm * 2.0 / 100.0));
	return Bodies->AddBox3DInstance(Transform, EBox3DShapeKind::Sphere, FVector(RadiusCm), Density);
}

int32 ABox3DSampleActor::AddBodyActor(const FVector& RelCenter, const FQuat& Rotation, bool bSphere,
	const FVector& HalfExtentCm, float Density, float Friction, float Restitution)
{
	const FTransform Transform(Rotation, GetActorLocation() + RelCenter);
	ABox3DBodyActor* BodyActor = GetWorld()->SpawnActorDeferred<ABox3DBodyActor>(ABox3DBodyActor::StaticClass(), Transform);
	if (!BodyActor)
	{
		return INDEX_NONE;
	}

	if (UStaticMesh* Mesh = bSphere ? SphereMesh.Get() : CubeMesh.Get())
	{
		BodyActor->GetMeshComponent()->SetStaticMesh(Mesh);
	}
	BodyActor->GetMeshComponent()->SetRelativeScale3D(HalfExtentCm * 2.0 / 100.0);

	UBox3DShapeComponent* Shape;
	if (bSphere)
	{
		UBox3DSphereShapeComponent* Sphere = NewObject<UBox3DSphereShapeComponent>(BodyActor);
		Sphere->Radius = HalfExtentCm.X;
		Shape = Sphere;
	}
	else
	{
		UBox3DBoxShapeComponent* Box = NewObject<UBox3DBoxShapeComponent>(BodyActor);
		Box->HalfExtent = HalfExtentCm;
		Shape = Box;
	}
	Shape->Density = Density;
	Shape->Friction = Friction;
	Shape->Restitution = Restitution;
	Shape->AttachToComponent(BodyActor->GetBodyComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Shape->RegisterComponent();

	BodyActor->FinishSpawning(Transform);
	return BodyActors.Add(BodyActor);
}

b3BodyId ABox3DSampleActor::GetBodyIdAt(int32 Index) const
{
	if (bUseActorBodies)
	{
		return BodyActors.IsValidIndex(Index) ? BodyActors[Index]->GetBodyComponent()->GetBodyId() : b3_nullBodyId;
	}
	return Bodies->GetBox3DBodyId(Index);
}

void ABox3DSampleActor::HandleSceneRootTransformUpdated(USceneComponent* UpdatedComponent,
	EUpdateTransformFlags /*UpdateTransformFlags*/, ETeleportType /*Teleport*/)
{
	if (bRestoringUnsupportedScale || UpdatedComponent != SceneRoot || !Subsystem)
	{
		return;
	}

	FTransform CurrentTransform = GetActorTransform();
	const FVector PreviousScale = LastActorTransform.GetScale3D();
	if (!CurrentTransform.GetScale3D().Equals(PreviousScale, KINDA_SMALL_NUMBER))
	{
		// Resizing a live compound would require recreating every collision shape.
		// Refuse the visual-only scale change so the actor stays truthful: moving
		// and rotating the group are supported, live scaling is not.
		if (!bWarnedAboutUnsupportedScale)
		{
			UE_LOG(LogBox3D, Warning,
				TEXT("%s: live scaling of a Box3D demo is unsupported; scale was restored. Move or rotate the demo actor instead."),
				*GetName());
			bWarnedAboutUnsupportedScale = true;
		}
		bRestoringUnsupportedScale = true;
		SceneRoot->SetWorldScale3D(PreviousScale);
		bRestoringUnsupportedScale = false;
		CurrentTransform = GetActorTransform();
	}

	FTransform PreviousRigid = LastActorTransform;
	PreviousRigid.SetScale3D(FVector::OneVector);
	FTransform CurrentRigid = CurrentTransform;
	CurrentRigid.SetScale3D(FVector::OneVector);
	if (CurrentRigid.Equals(PreviousRigid, KINDA_SMALL_NUMBER))
	{
		LastActorTransform = CurrentTransform;
		return;
	}

	const FTransform Delta = CurrentRigid * PreviousRigid.Inverse();
	LastActorTransform = CurrentTransform;

	const TSharedPtr<FBox3DCommandEndpoint, ESPMode::ThreadSafe> Endpoint = Subsystem->GetCommandEndpoint();
	if (!Endpoint)
	{
		return;
	}

	const TWeakObjectPtr<ABox3DSampleActor> WeakThis(this);
	Endpoint->Submit([WeakThis, Delta](UBox3DWorldSubsystem& CommandSubsystem)
		{
			ABox3DSampleActor* Demo = WeakThis.Get();
			if (!Demo || Demo->Subsystem != &CommandSubsystem || CommandSubsystem.IsStepping())
			{
				return;
			}

			// Include the static ground so a selected demo remains a self-contained
			// simulation after an editor move. Rotations preserve motion by rotating
			// each dynamic body's linear and angular velocity into the new frame.
			Demo->ApplyGroupTransformToBody(Demo->GroundBodyId, Delta);
			const int32 BodyCount = Demo->bUseActorBodies
				? Demo->BodyActors.Num()
				: (Demo->Bodies ? Demo->Bodies->GetBox3DBodyCount() : 0);
			for (int32 Index = 0; Index < BodyCount; ++Index)
			{
				Demo->ApplyGroupTransformToBody(Demo->GetBodyIdAt(Index), Delta);
			}
		});
}

void ABox3DSampleActor::ApplyGroupTransformToBody(b3BodyId BodyId, const FTransform& GroupDelta) const
{
	if (!b3Body_IsValid(BodyId))
	{
		return;
	}

	const FQuat DeltaRotation = GroupDelta.GetRotation();
	FQuat NewRotation = DeltaRotation * Box3DMath::ToUEQuat(b3Body_GetRotation(BodyId));
	NewRotation.Normalize();
	const FVector NewPosition = GroupDelta.TransformPosition(Box3DMath::ToUEPos(b3Body_GetPosition(BodyId)));
	b3Body_SetTransform(BodyId, Box3DMath::ToB3Pos(NewPosition), Box3DMath::ToB3Quat(NewRotation));

	if (b3Body_GetType(BodyId) == b3_staticBody)
	{
		return;
	}

	const FVector NewLinearVelocity = DeltaRotation.RotateVector(Box3DMath::ToUEVelocity(b3Body_GetLinearVelocity(BodyId)));
	const FVector NewAngularVelocity = DeltaRotation.RotateVector(Box3DMath::ToUEAngularVelocity(b3Body_GetAngularVelocity(BodyId)));
	b3Body_SetLinearVelocity(BodyId, Box3DMath::ToB3Velocity(NewLinearVelocity));
	b3Body_SetAngularVelocity(BodyId, Box3DMath::ToB3AngularVelocity(NewAngularVelocity));
	b3Body_SetAwake(BodyId, true);
}
