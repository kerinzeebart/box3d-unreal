// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Box3DGerstnerWave.h"
#include "Box3DBuoyancyComponent.generated.h"

class UBox3DBodyComponent;
class UBox3DWorldSubsystem;
class UWaterBodyComponent;

/**
 * How the buoyancy solve obtains the water surface height at a world column.
 */
UENUM(BlueprintType)
enum class EBox3DWaterSurfaceMode : uint8
{
	/** Flat WaterLevelZ plus the component's own analytic Gerstner Waves array
	 *  (the original, fully self-contained deterministic model). */
	AnalyticWaves,
	/** Sample the bound engine Water plugin water body's rendered Gerstner
	 *  surface (UWaterBodyComponent::GetWaveHeightAtPosition) at the subsystem's
	 *  deterministic sim time, so physics tracks exactly the surface the engine
	 *  draws. WaterLevelZ and the analytic Waves array are ignored in this mode
	 *  (the base surface height comes from the water body component itself). */
	WaterBody
};

/**
 * Deterministic pontoon-model buoyancy for a Box3D rigid body. Attach to an
 * actor that also carries a UBox3DBodyComponent; each fixed simulation step
 * (via the subsystem's OnPreStep hook) this component samples the analytic
 * water surface at a set of body-space points and applies buoyant + drag
 * forces at those points through the Box3D force-at-point API.
 *
 * Water surface: a flat baseline WaterLevelZ plus a sum of analytic Gerstner
 * waves (see FBox3DGerstnerWave), evaluated as a pure function of
 * (world x, world y, sim time). Sim time is the subsystem's fixed-step clock —
 * NOT engine time — so the whole simulation stays deterministic and replays
 * identically (the headline differentiator vs. Chaos water).
 *
 * Sampling (pontoon model): N sample points in body space, each carrying an
 * equal share of the body's displaced volume and an immersion depth equal to
 * the body's bounds height. Per step and per sample the submerged fraction of
 * a slab centred on the sample is computed from the local surface height; the
 * buoyant force is rho * g * V_i * fraction along -gravity. Righting torque
 * emerges from the geometry of the sample layout (no explicit torque term for
 * it). Linear drag opposes each sample's point velocity; a single angular drag
 * torque opposes the body's spin scaled by mean submersion.
 *
 * All UE<->Box3D conversion goes through Box3DMath.h (only the sample world
 * points cross the boundary); force vectors are assembled directly in Box3D
 * space from the world's gravity and the body's own velocities.
 */
UCLASS(ClassGroup = (Box3D), meta = (BlueprintSpawnableComponent))
class BOX3DWATER_API UBox3DBuoyancyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UBox3DBuoyancyComponent();

	// --- Water surface -------------------------------------------------------

	/**
	 * Where the water surface height comes from. AnalyticWaves (default) keeps
	 * the original self-contained model; WaterBody binds to an engine Water
	 * plugin water body and samples the exact rendered surface.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water")
	EBox3DWaterSurfaceMode SurfaceMode = EBox3DWaterSurfaceMode::AnalyticWaves;

	/**
	 * WaterBody mode only: the AWaterBody-derived actor to sample. If unset, the
	 * first AWaterBody-derived actor found in the world at init is used (logged).
	 * If no water body can be resolved, the component logs a one-time warning and
	 * falls back to AnalyticWaves behaviour.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water",
		meta = (EditCondition = "SurfaceMode == EBox3DWaterSurfaceMode::WaterBody"))
	TSoftObjectPtr<AActor> WaterBodyActor;

	/** WaterBody mode only: scales the engine Water wave displacement around the
	 *  component's base Z. Keep 1 for native Water materials; showcase materials
	 *  with independent WPO can use this to match their visible amplitude. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water",
		meta = (EditCondition = "SurfaceMode == EBox3DWaterSurfaceMode::WaterBody", ClampMin = "0"))
	float WaterBodyWaveAmplitudeScale = 1.0f;

	/** Flat resting water height, in cm (UE world Z). Ignored in WaterBody mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water",
		meta = (EditCondition = "SurfaceMode == EBox3DWaterSurfaceMode::AnalyticWaves"))
	float WaterLevelZ = 0.0f;

	/** Analytic waves summed on top of WaterLevelZ. Empty = flat water. Ignored
	 *  in WaterBody mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water",
		meta = (EditCondition = "SurfaceMode == EBox3DWaterSurfaceMode::AnalyticWaves"))
	TArray<FBox3DGerstnerWave> Waves;

	// --- Sampling ------------------------------------------------------------

	/**
	 * Explicit sample points in body-local space (cm). If empty, an
	 * AutoSampleGrid grid is generated across the body's shape bounds when the
	 * body first exists.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water")
	TArray<FVector> SamplePointsLocal;

	/** Grid resolution (columns x rows) used to auto-generate SamplePointsLocal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water")
	FIntPoint AutoSampleGrid = FIntPoint(2, 2);

	/**
	 * Total displaced volume of the body, in cm^3, shared equally across the
	 * samples. 0 = auto-derive from the body's shape-bounds box volume.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water", meta = (ClampMin = "0"))
	float TotalDisplacedVolume = 0.0f;

	// --- Fluid ---------------------------------------------------------------

	/** Fluid density in kg/m^3. Water = 1000; a body whose shape Density is
	 *  below this floats, above it sinks (UE shape default Density is 1000). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water", meta = (ClampMin = "0"))
	float FluidDensity = 1000.0f;

	/** Per-sample linear drag, N per (m/s) of submerged point velocity. Raise
	 *  to settle float oscillation faster. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water", meta = (ClampMin = "0"))
	float LinearDragCoefficient = 2000.0f;

	/** Angular drag, N*m per (rad/s) of spin, scaled by mean submersion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water", meta = (ClampMin = "0"))
	float AngularDragCoefficient = 2000.0f;

	/**
	 * Water surface height at a world column, in cm. Pure function of
	 * (WorldLocation.XY, SimTimeSeconds) — the buoyancy solve and any surface
	 * visualisation share it. Deterministic.
	 */
	UFUNCTION(BlueprintCallable, Category = "Box3D|Water")
	double GetWaterSurfaceZ(FVector WorldLocation, float SimTimeSeconds) const;

	/**
	 * Optional per-sample volume-scale provider (C++-only; set by
	 * UBox3DFloodingComponent). Given a sample's index and its body-local point,
	 * returns a factor in [0,1] that scales that sample's displaced volume — 1 is
	 * dry, 0 is a fully flooded compartment that displaces nothing. Buoyancy pulls
	 * this inside its own pre-step, so there is no delegate-ordering dependency.
	 * Index matches ResolvedSamplesLocal.
	 */
	TFunction<float(int32 SampleIndex, const FVector& SampleLocal)> SampleVolumeScale;

	/** Body-local sample points (cm) actually in use. Empty until the component
	 *  has initialised (first pre-step with a valid body). Read-only: the
	 *  flooding component uses this to warn when a compartment contains no
	 *  sample (its fill could then never remove any displaced volume). */
	const TArray<FVector>& GetResolvedSamplesLocal() const { return ResolvedSamplesLocal; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Resolve the sibling body + subsystem and (once the body exists) derive
	 *  sample points, per-sample volume and immersion depth. Returns true once
	 *  the component is armed and non-degenerate. */
	bool EnsureInitialized();

	/** Resolve (once) the water body to bind in WaterBody mode: explicit actor,
	 *  else first AWaterBody in the world; on failure warn once and fall back to
	 *  AnalyticWaves. Sets ResolvedWaterBody / bWaterBodyModeActive. */
	void ResolveWaterSurfaceMode();

	/** OnPreStep listener: apply buoyant + drag forces for the step to come. */
	void HandlePreStep(UBox3DWorldSubsystem& Subsystem, int64 StepIndex);

	UPROPERTY(Transient)
	TObjectPtr<UBox3DBodyComponent> Body;

	UPROPERTY(Transient)
	TObjectPtr<UBox3DWorldSubsystem> Subsystem;

	/** Bound water body component in WaterBody mode (null in AnalyticWaves mode
	 *  or after a failed bind that fell back to analytic). */
	UPROPERTY(Transient)
	TObjectPtr<UWaterBodyComponent> ResolvedWaterBody;

	FDelegateHandle PreStepHandle;

	/** True once WaterBody mode has successfully bound a water body component. */
	bool bWaterBodyModeActive = false;

	/** WaterBody-mode bind attempted (so ResolveWaterSurfaceMode runs once). */
	bool bWaterSurfaceModeResolved = false;

	/** One-shot guard for the fall-back-to-analytic warning. */
	bool bWaterBodyFallbackWarned = false;

	// Derived at first-valid-body init (body-local cm / cm^3 / cm).
	TArray<FVector> ResolvedSamplesLocal;
	double PerSampleVolumeCm3 = 0.0;
	double ImmersionDepthCm = 0.0;
	double GravityAccelCmS2 = 980.0;

	bool bInitialized = false;
	bool bDegenerate = false;
};
