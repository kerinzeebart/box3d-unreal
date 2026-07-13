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
	FVector ImpactPoint = FVector::ZeroVector;
	FVector ImpactNormal = FVector::UpVector;
	FVector ShipVelocityCmS = FVector::ZeroVector;
	int32 Tier = 1;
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
	int32 GetAvailableFragmentSlots() const
	{
		return FMath::Max(0, ActiveSlots.Num() - GetActiveFragmentCount());
	}

	/** Deterministic displacement remaining after a fragment first enters water. */
	static float EvaluateWaterloggedBuoyancyScale(
		double FirstImmersedSimTime, double SimTimeSeconds, float DelaySeconds,
		float DurationSeconds, float FounderedScale);
	static FVector ComputeProxyHalfExtent(
		FVector WorldSizeCm, FVector MinHalfExtentCm, FVector MaxHalfExtentCm);
	static FVector ComputeLaunchVelocity(const FPharaonHullFragmentActivation& Activation);
	static bool ShouldReclaim(
		double ActivationTime, double SimTime, double Z, double SurfaceZ,
		float MaxLifetime, float CleanupDepth);
	static bool HasAvailableSlot(int32 ActiveCount, int32 Capacity)
	{
		return Capacity > 0 && ActiveCount >= 0 && ActiveCount < Capacity;
	}

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture", meta = (ClampMin = "1", ClampMax = "64"))
	int32 PoolSize = 24;

	/** Per-axis clamps applied after deriving a proxy from half the GC leaf bounds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture")
	FVector MinPhysicsHalfExtentCm = FVector(8.0, 8.0, 5.0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture")
	FVector MaxPhysicsHalfExtentCm = FVector(180.0, 90.0, 45.0);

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

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture|Cleanup", meta = (ClampMin = "1"))
	float MaxFragmentLifetimeSeconds = 40.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pharaon|Fracture|Cleanup", meta = (ClampMin = "1"))
	float CleanupDepthCm = 700.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void HandlePostStep(UBox3DWorldSubsystem& InSubsystem, int64 StepIndex);
	void ReclaimSlot(int32 SlotIndex);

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
	TArray<double> ActivationSimTimes;
	TArray<float> ResolvedWaterlogDurations;
	TArray<float> FragmentBuoyancyScales;
	TArray<FVector> FragmentHalfExtents;
	FDelegateHandle PostStepHandle;
};
