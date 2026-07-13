// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PharaonHullFragmentPoolComponent.generated.h"

class ABox3DBodyActor;
class UGeometryCollection;
class UGeometryCollectionComponent;

/** Everything required to turn one source GC leaf into a matching Box3D body. */
USTRUCT()
struct FPharaonHullFragmentActivation
{
	GENERATED_BODY()

	int32 TransformIndex = INDEX_NONE;
	FVector WorldCentroid = FVector::ZeroVector;
	FVector WorldSizeCm = FVector::ZeroVector;
	FTransform SourceComponentTransform = FTransform::Identity;
	FVector InitialLinearVelocityCmS = FVector::ZeroVector;
};

/**
 * Bounded pool of Box3D-driven enemy hull leaves. Each slot owns one dynamic
 * ABox3DBodyActor and a render-only Geometry Collection component. On activation
 * every rest transform except the requested leaf is collapsed, so the moving
 * visual is the exact geometry removed from the source hull rather than a crate
 * or barrel surrogate. Chaos never simulates these components.
 */
UCLASS(ClassGroup = (Pharaon), meta = (BlueprintSpawnableComponent))
class BOX3DDEMOS_API UPharaonHullFragmentPoolComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPharaonHullFragmentPoolComponent();

	/** Pre-spawn the bounded pool for RestCollection. Idempotent. */
	bool InitializePool(UGeometryCollection* RestCollection);

	/** Activate one exact GC leaf. False means the caller must keep the source
	 *  leaf visible (invalid input, uninitialized pool, or no free slot). */
	bool ActivateFragment(const FPharaonHullFragmentActivation& Activation);

	int32 GetActiveFragmentCount() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture", meta = (ClampMin = "1", ClampMax = "64"))
	int32 PoolSize = 24;

	/** Fixed Box3D proxy used by every visual leaf. The render geometry remains exact;
	 *  this bounded proxy avoids rebuilding Box3D shapes during combat. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture")
	FVector PhysicsHalfExtentCm = FVector(100.0, 35.0, 18.0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture", meta = (ClampMin = "1"))
	float WoodDensityKgM3 = 520.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture")
	float WaterLevelZ = 100.0f;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	FVector ParkLocation() const { return FVector(0.0, 0.0, -100000.0); }

	UPROPERTY(Transient)
	TObjectPtr<UGeometryCollection> Collection;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ABox3DBodyActor>> FragmentActors;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UGeometryCollectionComponent>> FragmentVisuals;

	TArray<FTransform> OriginalLocalTransforms;
	TArray<bool> ActiveSlots;
};

