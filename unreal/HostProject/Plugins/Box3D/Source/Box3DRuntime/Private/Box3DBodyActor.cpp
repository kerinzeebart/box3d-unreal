// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"

ABox3DBodyActor::ABox3DBodyActor()
{
	PrimaryActorTick.bCanEverTick = false;

	BodyComponent = CreateDefaultSubobject<UBox3DBodyComponent>(TEXT("Box3DBody"));
	RootComponent = BodyComponent;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	MeshComponent->SetupAttachment(BodyComponent);
	// Box3D owns the motion; UE physics/collision must stay out of the way.
	MeshComponent->SetSimulatePhysics(false);
	MeshComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	MeshComponent->SetGenerateOverlapEvents(false);
}
