// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Box3DBodyActor.generated.h"

class UBox3DBodyComponent;
class UStaticMeshComponent;

/**
 * Convenience actor: a UBox3DBodyComponent root with a visual-only
 * UStaticMeshComponent attached. Add UBox3DShapeComponent children (under the
 * body) for collision; the mesh never simulates UE physics or collides — it is
 * purely driven by the Box3D body. The mesh is NOT auto-sized to the shapes.
 */
UCLASS(ClassGroup = (Box3D))
class BOX3DRUNTIME_API ABox3DBodyActor : public AActor
{
	GENERATED_BODY()

public:
	ABox3DBodyActor();

	UBox3DBodyComponent* GetBodyComponent() const { return BodyComponent; }
	UStaticMeshComponent* GetMeshComponent() const { return MeshComponent; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Box3D")
	TObjectPtr<UBox3DBodyComponent> BodyComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Box3D")
	TObjectPtr<UStaticMeshComponent> MeshComponent;
};
