// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Box3DDebrisPoolComponent.generated.h"

class ABox3DBodyActor;
class UBox3DBodyComponent;
class UBox3DWorldSubsystem;
class UStaticMesh;

/** Fired whenever SpawnBurst activates one or more chunks. ImpactPoint is the
 *  burst origin (UE world space, cm); Count is how many chunks were activated. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FBox3DDebrisSpawnedSignature, FVector, ImpactPoint, int32, Count);

/** Bookkeeping for one pooled debris chunk. The actor is kept alive for the
 *  component's lifetime; only its active/parked state and lifecycle timers
 *  change as it is recycled. */
USTRUCT()
struct FBox3DDebrisChunk
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<ABox3DBodyActor> Actor = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DBodyComponent> Body = nullptr;

	/** True while flying; false while parked (disabled + hidden). */
	bool bActive = false;

	/** Deterministic sim-clock time (GetSimTimeSeconds) when last activated. */
	double SpawnSimTime = 0.0;

	/** Monotonic activation serial; smallest active serial is the oldest chunk
	 *  and is recycled first when the pool is exhausted. */
	int64 Serial = 0;
};

/**
 * Pooled, deterministic debris bursts. Pre-spawns PoolSize ABox3DBodyActor
 * chunks at BeginPlay (each a box-shaped Box3D body), parks them disabled and
 * hidden, and never allocates mid-play. SpawnBurst() teleports Count chunks
 * into a jittered cluster at an impact point and fires them in a cone around
 * the impact normal with a magnitude inherited from the impactor; scatter is
 * driven entirely by an FRandomStream seeded from the subsystem's step index,
 * so a recorded run replays identically. Lifecycle runs on the sim clock (an
 * OnPostStep listener), not engine time: each chunk lives ActiveSeconds, fades
 * over FadeSeconds, then is reparked.
 *
 * This component does not bind hit events itself; a caller (e.g. a projectile's
 * OnBox3DHit handler) invokes SpawnBurst.
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DRUNTIME_API UBox3DDebrisPoolComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBox3DDebrisPoolComponent();

	/** Number of chunk actors pre-spawned at BeginPlay; the hard cap on live
	 *  debris. Bursts requesting more recycle the oldest active chunks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "1"))
	int32 PoolSize = 64;

	/** Half extents (cm) of each chunk's box shape and visual mesh. Plank-ish. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris")
	FVector ChunkHalfExtentCm = FVector(30.0, 20.0, 8.0);

	/** Visual mesh for chunks; the engine cube is used when unset. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris")
	TObjectPtr<UStaticMesh> ChunkMesh = nullptr;

	/** Seconds a chunk flies at full opacity before it begins to fade. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0"))
	float ActiveSeconds = 6.0f;

	/** Seconds a chunk spends fading before it is reparked. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0"))
	float FadeSeconds = 3.0f;

	/** Fraction of the impactor's speed each chunk inherits (0.6-0.8 reads well). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0", ClampMax = "1"))
	float VelocityInheritFraction = 0.7f;

	/** Half angle (degrees) of the scatter cone around the impact normal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0", ClampMax = "89"))
	float ConeHalfAngleDeg = 25.0f;

	/**
	 * Activate Count chunks (clamped to PoolSize) as a burst at ImpactPoint.
	 * Uses free chunks first, then recycles the oldest active chunks. Each chunk
	 * teleports into a small jittered cluster and is launched in a random cone
	 * direction around ImpactNormal with speed |InheritedVelocityCmS| *
	 * VelocityInheritFraction, plus a random spin. All randomness derives from
	 * FRandomStream(step index) so replays match. Returns the number activated.
	 */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Debris")
	int32 SpawnBurst(FVector ImpactPoint, FVector ImpactNormal, FVector InheritedVelocityCmS, int32 Count);

	/** Number of chunks currently flying (parked chunks excluded). */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Debris")
	int32 GetActiveCount() const;

	/** Number of chunk actors owned by the pool (== PoolSize once begun play). */
	int32 GetPoolActorCount() const { return Chunks.Num(); }

	/** Fired after each SpawnBurst with (ImpactPoint, activated count). */
	UPROPERTY(BlueprintAssignable, Category = "Box3D|Debris")
	FBox3DDebrisSpawnedSignature OnDebrisSpawned;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Spawn one parked chunk actor (deferred so its box shape exists before the
	 *  body is created). Returns INDEX_NONE on failure. */
	int32 SpawnChunkActor();

	/** Enable + teleport + launch a chunk; marks it active. */
	void ActivateChunk(int32 ChunkIndex, const FVector& Location, const FVector& LaunchVelocity, const FVector& AngularVelocity, const FRotator& Rotation);

	/** Zero velocities, disable the body, hide + sink the actor, mark parked. */
	void ParkChunk(int32 ChunkIndex);

	/** OnPostStep listener: repark chunks past their ActiveSeconds+FadeSeconds. */
	void HandlePostStep(UBox3DWorldSubsystem& InSubsystem, int64 StepIndex);

	/** World-space parking spot far below the playfield (brief fallback depth). */
	FVector GetParkLocation() const { return FVector(0.0, 0.0, -100000.0); }

	UPROPERTY(Transient)
	TArray<FBox3DDebrisChunk> Chunks;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem = nullptr;

	FDelegateHandle PostStepHandle;

	/** Monotonic activation counter feeding FBox3DDebrisChunk::Serial. */
	int64 NextSerial = 0;
};
