// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "Components/SceneComponent.h"
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DSampleActor.generated.h"

class ABox3DBodyActor;
class UBox3DInstancedBodiesComponent;
class UBox3DWorldSubsystem;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Base for ported Box3D demo scenes (mirrors samples/sample.h minus host/UI).
 * Provides a visual+physical ground slab and an instanced-bodies component for
 * the dynamic bodies; subclasses implement BuildScene() with positions in cm
 * relative to the actor location. Initial actor rotation is ignored to preserve
 * the upstream ports; live group moves support translation and rotation.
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

	/**
	 * Spawn one ABox3DBodyActor per body instead of ISM instances. Slower for
	 * large scenes, but required for Take Recorder tier-1 recording: actor
	 * sources cannot see ISM instances. Keep scene parameters small (a few
	 * hundred bodies) in this mode.
	 */
	UPROPERTY(EditAnywhere, Category = "Box3D|Recording")
	bool bUseActorBodies = false;

	/**
	 * When set (with bUseActorBodies), the Box3DEditor module automatically
	 * adds every body actor as a Take Recorder source and starts recording as
	 * PIE begins; recording stops when PIE ends.
	 */
	UPROPERTY(EditAnywhere, Category = "Box3D|Recording")
	bool bAutoRecordTake = false;

	UBox3DInstancedBodiesComponent* GetBodies() const { return Bodies; }
	const TArray<TObjectPtr<ABox3DBodyActor>>& GetBodyActors() const { return BodyActors; }

	/** Body handle for the Nth AddBox/AddSphere call, valid in both modes. */
	b3BodyId GetBodyIdAt(int32 Index) const;

	virtual void OnConstruction(const FTransform& Transform) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** True while BuildScene runs for the editor preview: AddBox/AddSphere only
	 *  create visual instances, no Box3D bodies. Demos must skip physics calls
	 *  (impulses, joints) when this is set. */
	bool IsPreviewBuild() const { return bPreviewBuild; }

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
	int32 AddBodyActor(const FVector& RelCenter, const FQuat& Rotation, bool bSphere, const FVector& HalfExtentCm,
		float Density, float Friction, float Restitution);

	/**
	 * The demo actor is the authoring handle for its many Box3D bodies. Editor
	 * gizmo moves arrive on SceneRoot while a game/SIE world is running; queue
	 * their rigid delta and apply it immediately before the next fixed step.
	 */
	void HandleSceneRootTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags,
		ETeleportType Teleport);
	void ApplyGroupTransformToBody(b3BodyId BodyId, const FTransform& GroupDelta) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ABox3DBodyActor>> BodyActors;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> SphereMesh;

	b3BodyId GroundBodyId = b3_nullBodyId;
	bool bPreviewBuild = false;

	FDelegateHandle SceneRootTransformUpdatedHandle;
	FTransform LastActorTransform = FTransform::Identity;
	bool bRestoringUnsupportedScale = false;
	bool bWarnedAboutUnsupportedScale = false;
};
