// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PharaonHullFragmentPoolComponent.generated.h"

class ABox3DBodyActor;
class UBox3DBuoyancyComponent;
class UBox3DWorldSubsystem;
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

	/** Deterministic displacement remaining after a fragment first enters water. */
	static float EvaluateWaterloggedBuoyancyScale(
		double FirstImmersedSimTime, double SimTimeSeconds, float DelaySeconds,
		float DurationSeconds, float FounderedScale);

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

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture|Waterlogging", meta = (ClampMin = "0"))
	float WaterlogDelaySeconds = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture|Waterlogging", meta = (ClampMin = "0.01"))
	float WaterlogDurationSeconds = 18.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture|Waterlogging", meta = (ClampMin = "0", ClampMax = "0.9"))
	float WaterlogDurationJitter = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture|Waterlogging", meta = (ClampMin = "0", ClampMax = "1"))
	float FounderedBuoyancyScale = 0.15f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void HandlePostStep(UBox3DWorldSubsystem& InSubsystem, int64 StepIndex);
	FVector ParkLocation() const { return FVector(0.0, 0.0, -100000.0); }

	UPROPERTY(Transient)
	TObjectPtr<UGeometryCollection> Collection;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ABox3DBodyActor>> FragmentActors;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UGeometryCollectionComponent>> FragmentVisuals;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UBox3DBuoyancyComponent>> FragmentBuoyancies;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem;

	TArray<FTransform> OriginalLocalTransforms;
	TArray<bool> ActiveSlots;
	TArray<double> FirstImmersedSimTimes;
	TArray<float> ResolvedWaterlogDurations;
	TArray<float> FragmentBuoyancyScales;
	FDelegateHandle PostStepHandle;
};
