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

	/** This chunk's physics-box half extent (cm), fixed at pool build. Varies per
	 *  chunk index via ChunkExtentJitter (deterministic, no RNG). Buoyancy reads
	 *  its Z to find the submerged fraction. */
	FVector HalfExtent = FVector::ZeroVector;

	/** RelativeScale3D that fits this chunk's visual mesh to HalfExtent, fixed at
	 *  pool build. The scale-shrink fade multiplies this base (variant meshes have
	 *  different local bounds, so the base is per chunk, not a global cube ratio). */
	FVector BaseMeshScale = FVector::OneVector;

	/** Deterministic sim-clock time (GetSimTimeSeconds) when last activated. */
	double SpawnSimTime = 0.0;

	/** Monotonic activation serial; smallest active serial is the oldest chunk
	 *  and is recycled first when the pool is exhausted. */
	int64 Serial = 0;

	/** Sim-clock time when this activation first became submerged; negative until
	 *  immersion. Reset whenever the pooled slot is activated or parked. */
	double FirstImmersedSimTime = -1.0;

	/** Stable per-slot absorption duration derived at activation. */
	float ResolvedWaterlogDurationSeconds = 0.0f;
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

	/** Visual mesh for chunks; the engine cube is used when unset and no variants
	 *  are supplied. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris")
	TObjectPtr<UStaticMesh> ChunkMesh = nullptr;

	/** Optional per-chunk mesh variants (e.g. real wooden planks/barrels). When
	 *  non-empty each pooled chunk is assigned variant ChunkIndex % Num at pool
	 *  build (BeginPlay), resolved synchronously ONCE there. Assignment is
	 *  index-based (no RNG), so a recorded run replays identically. Each is fitted
	 *  to the chunk's physics box exactly as the cube is (bounds-matched to
	 *  HalfExtent). Null-safe: a variant whose package is absent (CI / no art pack)
	 *  falls back to the engine cube. This component keeps no art paths itself; the
	 *  owner (e.g. a ship) fills this with its own showcase soft paths. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris")
	TArray<TSoftObjectPtr<UStaticMesh>> ChunkMeshVariants;

	/** Per-chunk half-extent variance [0..1] for a less uniform burst. Chunk i's
	 *  physics box = ChunkHalfExtentCm * (1 - Jitter + 2*Jitter*frac(i*0.618)),
	 *  fixed per chunk index at pool build (deterministic golden-ratio spread, no
	 *  RNG). 0 = every chunk the nominal size. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0", ClampMax = "1"))
	float ChunkExtentJitter = 0.35f;

	/** Seconds a chunk flies at full opacity before it begins to fade. Ignored
	 *  when LifeSeconds > 0 (which drives the whole lifetime via FadeStartFraction). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0"))
	float ActiveSeconds = 6.0f;

	/** Seconds a chunk spends fading before it is reparked. Ignored when
	 *  LifeSeconds > 0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0"))
	float FadeSeconds = 3.0f;

	/** Total chunk lifetime on the sim clock, seconds. When > 0 this OVERRIDES the
	 *  ActiveSeconds+FadeSeconds pair: a chunk lives LifeSeconds, and its visual
	 *  shrink starts only at FadeStartFraction*LifeSeconds (the last slice of life),
	 *  so persistent floating wreckage bobs at full size and only shrinks right
	 *  before it is reclaimed. 0 (default) keeps the legacy ActiveSeconds/FadeSeconds
	 *  behaviour byte-for-byte (fade over the last FadeSeconds). Ship wreckage pools
	 *  set this to 45 s. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0"))
	float LifeSeconds = 0.0f;

	/** Fraction of LifeSeconds a chunk lives at full size before the shrink begins
	 *  (only used when LifeSeconds > 0). 0.8 = shrink only in the last 20% of life,
	 *  so a floating plank does not visibly shrink while it is still bobbing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0", ClampMax = "1"))
	float FadeStartFraction = 0.8f;

	/** Fraction of the impactor's speed each chunk inherits (0.6-0.8 reads well). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0", ClampMax = "1"))
	float VelocityInheritFraction = 0.7f;

	/** Half angle (degrees) of the scatter cone around the impact normal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris", meta = (ClampMin = "0", ClampMax = "89"))
	float ConeHalfAngleDeg = 25.0f;

	// --- Floating wreckage (wood floats; off by default so existing behavior is
	//     byte-for-byte unchanged). Applied only to ACTIVE chunks, post-step, via
	//     the body-component force API — never to parked chunks, never mid-step. ---

	/** When true, active chunks get a simple deterministic buoyancy + drag each
	 *  step so wooden wreckage floats instead of sinking. Default false preserves
	 *  the original free-falling debris exactly. The owner sets this (and FloatWaterZ)
	 *  from its own water surface; Runtime keeps no water knowledge by default. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float")
	bool bFloatDebris = false;

	/** World Z (cm) of the flat water surface used for the submerged-fraction test.
	 *  Set by the owner from its buoyancy surface. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float")
	float FloatWaterZ = 0.0f;

	/** Optional C++ surface query used instead of FloatWaterZ. The owner supplies
	 *  the same deterministic surface its hull buoyancy uses; the pool pulls a Z
	 *  value per active chunk and fixed step so wreckage follows spatially varying
	 *  waves without depending on Box3DWater. WorldLocation is UE world space (cm)
	 *  and SimTimeSeconds is the Box3D simulation clock. */
	TFunction<double(const FVector& WorldLocation, float SimTimeSeconds)> FloatSurfaceProvider;

	/** Buoyancy strength as a multiple of the chunk's own weight at full submersion.
	 *  1 = neutrally buoyant; >1 = the net up-force lifts it (wood). At 1.8 a fully
	 *  submerged chunk settles at ~1/1.8 = 56% draft, so it rides the surface
	 *  decisively. Up-force = FloatBuoyancyFactor * (mass * g) * submergedFrac. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float", meta = (ClampMin = "0"))
	float FloatBuoyancyFactor = 1.8f;

	/** Per-second linear damping applied while submerged, so a chunk that plunges in
	 *  settles instead of bobbing forever. Drag force (kg*cm/s^2) = -Vel(cm/s) *
	 *  FloatDragPerKg * mass(kg); units are 1/s (an e-fold decay time of
	 *  1/FloatDragPerKg seconds). Scaled by the submerged fraction so airborne
	 *  chunks are undamped. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float", meta = (ClampMin = "0"))
	float FloatDragPerKg = 0.8f;

	/** Per-second angular-velocity damping while submerged. This removes the
	 *  impact spin quickly enough for planks to settle into a readable float pose. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float", meta = (ClampMin = "0"))
	float FloatAngularDragPerSecond = 0.0f;

	/** Deterministic float/sink mix by chunk index. 0 (default) = every chunk floats.
	 *  When >0, chunk indices where (i % SinkEveryNth == SinkEveryNth-1) get NO float
	 *  force and sink instead (e.g. SinkEveryNth=4 sinks every 4th chunk: indices 3,
	 *  7, 11, ...), so a ship's splinter field is a deterministic wood/iron mix with
	 *  no RNG. Chunks that sink still fade/repark on the same lifetime. Only meaningful
	 *  when bFloatDebris is true. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float", meta = (ClampMin = "0"))
	int32 SinkEveryNth = 0;

	/** Gradually reduce buoyancy after first immersion on the deterministic sim
	 *  clock. Off by default for backwards compatibility. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float")
	bool bWaterlogDebris = false;

	/** Time held at fresh-wood buoyancy after first immersion. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float", meta = (ClampMin = "0"))
	float WaterlogDelaySeconds = 2.0f;

	/** Base seconds spent absorbing water after the delay. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float", meta = (ClampMin = "0.1"))
	float WaterlogDurationSeconds = 20.0f;

	/** Stable per-slot duration spread [0..0.9], derived from chunk index. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float", meta = (ClampMin = "0", ClampMax = "0.9"))
	float WaterlogDurationJitter = 0.3f;

	/** Final buoyancy multiple after saturation. Below 1 makes the chunk founder. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Box3D|Debris|Float", meta = (ClampMin = "0"))
	float FounderedBuoyancyFactor = 0.3f;

	/** True iff chunk index i is a deterministic sink index under SinkEveryNth. */
	bool ChunkSinks(int32 ChunkIndex) const
	{
		return SinkEveryNth > 0 && (ChunkIndex % SinkEveryNth) == (SinkEveryNth - 1);
	}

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

	/** Effective weight-relative buoyancy for a slot at SimTimeSeconds. Public for
	 *  deterministic QA; returns fresh buoyancy before first immersion. */
	float GetEffectiveBuoyancyFactor(int32 ChunkIndex, double SimTimeSeconds) const;

	/** Fired after each SpawnBurst with (ImpactPoint, activated count). */
	UPROPERTY(BlueprintAssignable, Category = "Box3D|Debris")
	FBox3DDebrisSpawnedSignature OnDebrisSpawned;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Spawn one parked chunk actor (deferred so its box shape exists before the
	 *  body is created). ChunkIndex is the index it will occupy in Chunks; it seeds
	 *  the deterministic extent jitter and picks the mesh variant. Returns
	 *  INDEX_NONE on failure. */
	int32 SpawnChunkActor(int32 ChunkIndex);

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

	/** ChunkMeshVariants resolved to loaded meshes once at BeginPlay (index-parallel
	 *  to ChunkMeshVariants; a null entry means that variant's package was absent). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> ResolvedChunkMeshes;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem = nullptr;

	FDelegateHandle PostStepHandle;

	/** Monotonic activation counter feeding FBox3DDebrisChunk::Serial. */
	int64 NextSerial = 0;
};
