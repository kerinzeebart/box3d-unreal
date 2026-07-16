// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

ABox3DBodyActor::ABox3DBodyActor()
{
	PrimaryActorTick.bCanEverTick = false;

	BodyComponent = CreateDefaultSubobject<UBox3DBodyComponent>(TEXT("Box3DBody"));
	RootComponent = BodyComponent;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	MeshComponent->SetupAttachment(BodyComponent);
	// The body (root) is promoted to Movable at CreateBody; the visual mesh must
	// be Movable too so it follows the simulated pose instead of staying put.
	MeshComponent->SetMobility(EComponentMobility::Movable);
	// Box3D owns the motion; UE physics/collision must stay out of the way.
	MeshComponent->SetSimulatePhysics(false);
	MeshComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	MeshComponent->SetGenerateOverlapEvents(false);

	// Add-a-block-and-go (Phase 5): a block dropped in with nothing configured
	// must be VISIBLE and simulate immediately. Ship a default engine cube; an
	// author can swap it for any mesh and the child-mesh auto-shape re-derives
	// collision from whatever is assigned (UBox3DBodyComponent::TryCreateAutoShape).
	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultCube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (DefaultCube.Succeeded())
	{
		MeshComponent->SetStaticMesh(DefaultCube.Object);
	}
}
