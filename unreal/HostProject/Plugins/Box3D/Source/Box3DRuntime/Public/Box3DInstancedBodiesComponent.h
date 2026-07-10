// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Containers/ChunkedArray.h"
#include "Box3DBodyTypes.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/id.h"
THIRD_PARTY_INCLUDES_END

#include "Box3DInstancedBodiesComponent.generated.h"

class UBox3DWorldSubsystem;

/** Primitive shape kinds supported by the instanced-bodies fast path. */
UENUM(BlueprintType)
enum class EBox3DShapeKind : uint8
{
	Sphere,
	Box
};

/**
 * High-body-count path: one ISM instance per Box3D dynamic body, batched
 * transform sync from move events. Use this instead of per-body actors for
 * benchmark/stacking-scale scenes (PLAN.md section 2).
 *
 * Instances are only ever appended, so the ISM instance index doubles as the
 * body index for the component's lifetime. Move events accumulate into a dirty
 * list and are flushed once per engine frame after stepping. Instances snap to
 * the latest fixed-step pose — no render interpolation in v1.
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DInstancedBodiesComponent : public UInstancedStaticMeshComponent, public IBox3DBodyEventSink
{
	GENERATED_BODY()

public:
	UBox3DInstancedBodiesComponent();

	/**
	 * Adds one render instance (world space) plus one dynamic Box3D body with a
	 * matching shape. Size is in cm: Sphere reads Size.X as the radius, Box
	 * reads Size as half extents. Returns the instance index, or INDEX_NONE
	 * when no Box3D subsystem is available (not in a game world).
	 */
	UFUNCTION(BlueprintCallable, Category = "Box3D")
	int32 AddBox3DInstance(const FTransform& WorldTransform, EBox3DShapeKind ShapeKind, FVector Size,
		float Density = 1000.0f, float Friction = 0.6f, float Restitution = 0.0f);

	int32 GetBox3DBodyCount() const { return BodyIds.Num(); }
	b3BodyId GetBox3DBodyId(int32 InstanceIndex) const
	{
		return BodyIds.IsValidIndex(InstanceIndex) ? BodyIds[InstanceIndex] : b3_nullBodyId;
	}

	// IBox3DBodyEventSink
	virtual void OnBox3DBodyMoved(int32 InstanceIndex, const b3WorldTransform& NewTransform, bool bFellAsleep) override;
	virtual UObject* GetBox3DSinkObject() override { return this; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	bool EnsureSubsystem();
	void FlushDirtyInstances(float Alpha);
	void DestroyAllBodies();

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem;

	FDelegateHandle SyncRenderHandle;

	// Parallel to ISM instance indices (instances are never removed).
	TArray<b3BodyId> BodyIds;
	// Bodies are unit-scale; each instance keeps its requested render scale.
	TArray<FVector> InstanceScales;
	// b3BodyDef.userData targets: must stay at stable addresses for the body
	// lifetime, which a chunked array guarantees across growth (TArray does not).
	TChunkedArray<FBox3DBodyUserData> UserDatas;

	// Move events accumulated since the last flush.
	TArray<int32> DirtyIndices;
	TArray<FTransform> DirtyTransforms;
};
