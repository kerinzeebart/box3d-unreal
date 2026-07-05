#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DSampleActor.generated.h"

class UBox3DInstancedBodiesComponent;
class UBox3DWorldSubsystem;
class UStaticMeshComponent;

/**
 * Base for ported Box3D demo scenes (mirrors samples/sample.h minus host/UI).
 * Provides a visual+physical ground slab and an instanced-bodies component for
 * the dynamic bodies; subclasses implement BuildScene() with positions in cm
 * relative to the actor location (actor rotation is ignored — demos are
 * placed, not oriented).
 *
 * Coordinate note: the upstream samples are Y-up; ports map sample (x, y, z)
 * to UE (X, Z-up swap) per file. The resulting scene is the mirror image of
 * the original, which is irrelevant for these demos.
 */
UCLASS(Abstract)
class BOX3DDEMOS_API ABox3DSampleActor : public AActor
{
	GENERATED_BODY()

public:
	ABox3DSampleActor();

	/** Ground slab half extents in cm (top surface sits at the actor Z). */
	UPROPERTY(EditAnywhere, Category = "Box3D")
	FVector GroundHalfExtent = FVector(10000.0, 10000.0, 100.0);

	UBox3DInstancedBodiesComponent* GetBodies() const { return Bodies; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Add the demo's bodies via AddBox/AddSphere. Positions in cm, actor-relative. */
	virtual void BuildScene() PURE_VIRTUAL(ABox3DSampleActor::BuildScene, );

	int32 AddBox(const FVector& RelCenter, const FQuat& Rotation, const FVector& HalfExtentCm,
		float Density = 1000.0f, float Friction = 0.6f, float Restitution = 0.0f);
	int32 AddSphere(const FVector& RelCenter, float RadiusCm, float Density = 1000.0f);

	UPROPERTY(VisibleAnywhere, Category = "Box3D")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Box3D")
	TObjectPtr<UBox3DInstancedBodiesComponent> Bodies;

	UPROPERTY(VisibleAnywhere, Category = "Box3D")
	TObjectPtr<UStaticMeshComponent> GroundMesh;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem;

private:
	b3BodyId GroundBodyId = b3_nullBodyId;
};
