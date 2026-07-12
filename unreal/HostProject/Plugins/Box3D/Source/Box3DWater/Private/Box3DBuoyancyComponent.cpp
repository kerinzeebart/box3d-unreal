// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DBuoyancyComponent.h"
#include "Box3DBodyComponent.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"
#include "WaterWaves.h"

// Deep-water depth (cm) passed to UWaterBodyComponent::GetWaveHeightAtPosition.
// The water body attenuates wave height toward shore by depth; a large value
// yields the full, unattenuated open-water surface (what the ocean shader draws
// away from the shoreline). Constant so the height stays a pure, deterministic
// function of (world XY, sim time).
static constexpr float Box3DWaterBodyQueryDepthCm = 1.0e5f;

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

UBox3DBuoyancyComponent::UBox3DBuoyancyComponent()
{
	// No per-frame tick: all work happens on the subsystem's fixed-step hook.
	PrimaryComponentTick.bCanEverTick = false;
}

void UBox3DBuoyancyComponent::BeginPlay()
{
	Super::BeginPlay();

	if (const UWorld* World = GetWorld())
	{
		Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	}
	Body = GetOwner() ? GetOwner()->FindComponentByClass<UBox3DBodyComponent>() : nullptr;

	if (!Subsystem)
	{
		UE_LOG(LogBox3D, Warning, TEXT("Box3DBuoyancy on %s: no Box3D world subsystem; buoyancy disabled."),
			*GetNameSafe(GetOwner()));
		return;
	}
	if (!Body)
	{
		UE_LOG(LogBox3D, Warning, TEXT("Box3DBuoyancy on %s: no UBox3DBodyComponent on the actor; buoyancy disabled."),
			*GetNameSafe(GetOwner()));
		return;
	}

	// The body may not have created its b3 body yet (component BeginPlay order
	// is not guaranteed); arm the hook now and lazily initialise on the first
	// step at which the body is valid.
	PreStepHandle = Subsystem->OnPreStep.AddUObject(this, &UBox3DBuoyancyComponent::HandlePreStep);
}

void UBox3DBuoyancyComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Subsystem && PreStepHandle.IsValid())
	{
		Subsystem->OnPreStep.Remove(PreStepHandle);
		PreStepHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

double UBox3DBuoyancyComponent::GetWaterSurfaceZ(FVector WorldLocation, float SimTimeSeconds) const
{
	const double X = WorldLocation.X;
	const double Y = WorldLocation.Y;
	const double T = SimTimeSeconds;

	// WaterBody mode: sample the bound water body's own rendered surface. The
	// base plane height is the water body component's world Z (WaterLevelZ is
	// ignored); waves add the Gerstner perturbation the engine draws, evaluated
	// at the deterministic sim time so replays match exactly.
	if (bWaterBodyModeActive && ResolvedWaterBody)
	{
		const double BaseZ = ResolvedWaterBody->GetComponentLocation().Z;
		// UWaterBodyComponent::GetWaveHeightAtPosition is protected; call the same
		// public wave-evaluation path it delegates to (GetWaterWaves()->...). This
		// is the render-matching Gerstner evaluation (bBlendLWCTiles), and unlike
		// the solver-safe path it honours waves on Custom (Transition) bodies too.
		// HasWaves() guarantees GetWaterWaves() is non-null here.
		if (ResolvedWaterBody->HasWaves())
		{
			if (UWaterWavesBase* WavesBase = ResolvedWaterBody->GetWaterWaves())
			{
				const FVector QueryPos(X, Y, BaseZ);
				FVector OutNormal = FVector::UpVector;
				const double WaveZ = WavesBase->GetWaveHeightAtPosition(
					QueryPos, Box3DWaterBodyQueryDepthCm, SimTimeSeconds, OutNormal);
				return BaseZ + WaveZ * static_cast<double>(WaterBodyWaveAmplitudeScale);
			}
		}
		// Flat water body (no waves asset): its surface is just the base plane.
		return BaseZ;
	}

	if (Waves.Num() == 0)
	{
		return WaterLevelZ;
	}

	const double G = GravityAccelCmS2 > 1.0 ? GravityAccelCmS2 : 980.0;

	// Invert the Gerstner horizontal displacement to recover the source column
	// s whose displaced position lands at (X, Y). Two fixed-point iterations are
	// plenty for gentle-to-moderate seas and keep the sampler deterministic.
	double Sx = X;
	double Sy = Y;
	for (int32 Iter = 0; Iter < 2; ++Iter)
	{
		double Dx = 0.0;
		double Dy = 0.0;
		for (const FBox3DGerstnerWave& W : Waves)
		{
			const double L = FMath::Max<double>(W.Wavelength, 1.0);
			const double K = 2.0 * PI / L;
			const double Omega = FMath::Sqrt(G * K);
			const double Rad = FMath::DegreesToRadians(W.DirectionDegrees);
			const double Dirx = FMath::Cos(Rad);
			const double Diry = FMath::Sin(Rad);
			const double Phase = K * (Dirx * Sx + Diry * Sy) - Omega * T;
			const double Q = FMath::Clamp<double>(W.Steepness, 0.0, 1.0);
			const double C = Q * W.Amplitude * FMath::Cos(Phase);
			Dx += C * Dirx;
			Dy += C * Diry;
		}
		Sx = X - Dx;
		Sy = Y - Dy;
	}

	double Z = WaterLevelZ;
	for (const FBox3DGerstnerWave& W : Waves)
	{
		const double L = FMath::Max<double>(W.Wavelength, 1.0);
		const double K = 2.0 * PI / L;
		const double Omega = FMath::Sqrt(G * K);
		const double Rad = FMath::DegreesToRadians(W.DirectionDegrees);
		const double Phase = K * (FMath::Cos(Rad) * Sx + FMath::Sin(Rad) * Sy) - Omega * T;
		Z += W.Amplitude * FMath::Sin(Phase);
	}
	return Z;
}

void UBox3DBuoyancyComponent::ResolveWaterSurfaceMode()
{
	if (bWaterSurfaceModeResolved)
	{
		return;
	}
	bWaterSurfaceModeResolved = true;
	bWaterBodyModeActive = false;
	ResolvedWaterBody = nullptr;

	if (SurfaceMode != EBox3DWaterSurfaceMode::WaterBody)
	{
		return; // AnalyticWaves: nothing to bind.
	}

	// Resolve the target actor: explicit soft ptr wins; otherwise auto-find the
	// first AWaterBody-derived actor in the world.
	AActor* Actor = WaterBodyActor.Get();
	if (!Actor && !WaterBodyActor.IsNull())
	{
		Actor = WaterBodyActor.LoadSynchronous();
	}
	bool bAutoFound = false;
	if (!Actor)
	{
		if (UWorld* World = GetWorld())
		{
			TActorIterator<AWaterBody> It(World);
			if (It)
			{
				Actor = *It;
				bAutoFound = true;
			}
		}
	}

	AWaterBody* WaterBody = Cast<AWaterBody>(Actor);
	UWaterBodyComponent* Comp = WaterBody ? WaterBody->GetWaterBodyComponent() : nullptr;
	if (!Comp)
	{
		if (!bWaterBodyFallbackWarned)
		{
			bWaterBodyFallbackWarned = true;
			UE_LOG(LogBox3D, Warning,
				TEXT("Box3DBuoyancy on %s: WaterBody mode but no AWaterBody water body could be resolved%s; falling back to AnalyticWaves (WaterLevelZ / Waves)."),
				*GetNameSafe(GetOwner()),
				WaterBodyActor.IsNull() ? TEXT(" (auto-find found none)") : TEXT(" (WaterBodyActor invalid)"));
		}
		return;
	}

	ResolvedWaterBody = Comp;
	bWaterBodyModeActive = true;
	UE_LOG(LogBox3D, Log,
		TEXT("Box3DBuoyancy on %s: WaterBody mode bound to %s%s. WaterLevelZ ignored; base surface Z from the water body component (%.1f cm), waves=%s."),
		*GetNameSafe(GetOwner()), *GetNameSafe(WaterBody),
		bAutoFound ? TEXT(" (auto-found first water body)") : TEXT(""),
		Comp->GetComponentLocation().Z, Comp->HasWaves() ? TEXT("yes") : TEXT("flat (no waves asset)"));
}

bool UBox3DBuoyancyComponent::EnsureInitialized()
{
	if (bInitialized)
	{
		return !bDegenerate;
	}
	if (!Body || !Body->HasValidBody() || !Subsystem)
	{
		return false; // body not created yet — try again next step.
	}

	bInitialized = true;

	ResolveWaterSurfaceMode();

	const b3WorldId WorldId = Subsystem->GetBox3DWorldId();
	if (const UWorld* World = GetWorld())
	{
		GravityAccelCmS2 = FMath::Abs(World->GetGravityZ());
	}

	const b3BodyId BodyId = Body->GetBodyId();

	// Body shape bounds, computed in BODY-LOCAL space and mapped to UE cm.
	// b3Body_ComputeAABB() returns the WORLD AABB, which is only equal to the
	// body-local extents when the body happens to be axis-aligned at this
	// instant; a body spawned with any other yaw (e.g. Pharaon debris planks,
	// fanned out on evenly spaced bearings) gets a world AABB inflated by the
	// rotation — up to ~4.5x the true box volume at 60 degrees — which then
	// overshoots the buoyant force and launches the body. Instead, union each
	// attached shape's OWN local-space AABB (identity transform): hull data is
	// already baked with its shape-local offset at creation time, and sphere/
	// capsule centers are stored in body-local space by definition, so this is
	// exact and independent of the body's current world orientation.
	b3AABB Aabb = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
	bool bHaveAabb = false;
	{
		const int32 ShapeCount = b3Body_GetShapeCount(BodyId);
		if (ShapeCount > 0)
		{
			TArray<b3ShapeId> ShapeIds;
			ShapeIds.SetNumUninitialized(ShapeCount);
			const int32 Written = b3Body_GetShapes(BodyId, ShapeIds.GetData(), ShapeCount);
			for (int32 i = 0; i < Written; ++i)
			{
				const b3ShapeId ShapeId = ShapeIds[i];
				if (!b3Shape_IsValid(ShapeId))
				{
					continue;
				}
				b3AABB ShapeAabb;
				bool bValidShape = true;
				switch (b3Shape_GetType(ShapeId))
				{
					case b3_hullShape:
					{
						const b3HullData* Hull = b3Shape_GetHull(ShapeId);
						bValidShape = Hull != nullptr;
						if (bValidShape)
						{
							ShapeAabb = b3ComputeHullAABB(Hull, b3Transform_identity);
						}
						break;
					}
					case b3_sphereShape:
					{
						const b3Sphere Sphere = b3Shape_GetSphere(ShapeId);
						ShapeAabb = b3ComputeSphereAABB(&Sphere, b3Transform_identity);
						break;
					}
					case b3_capsuleShape:
					{
						const b3Capsule Capsule = b3Shape_GetCapsule(ShapeId);
						ShapeAabb = b3ComputeCapsuleAABB(&Capsule, b3Transform_identity);
						break;
					}
					default:
						bValidShape = false; // mesh/height-field/compound: not a buoyant-body use case today.
						break;
				}
				if (!bValidShape)
				{
					continue;
				}
				Aabb = bHaveAabb ? b3AABB_Union(Aabb, ShapeAabb) : ShapeAabb;
				bHaveAabb = true;
			}
		}
	}

	const FVector SizeUE(
		FMath::Abs(Aabb.upperBound.x - Aabb.lowerBound.x) * Box3DMath::MetersToUE,
		FMath::Abs(Aabb.upperBound.y - Aabb.lowerBound.y) * Box3DMath::MetersToUE,
		FMath::Abs(Aabb.upperBound.z - Aabb.lowerBound.z) * Box3DMath::MetersToUE);

	// Aabb is already body-local, so its centre converts straight into the
	// local-frame offset used below — no world transform round-trip needed.
	const b3Pos LocalCenterB3 = {
		0.5 * (Aabb.lowerBound.x + Aabb.upperBound.x),
		0.5 * (Aabb.lowerBound.y + Aabb.upperBound.y),
		0.5 * (Aabb.lowerBound.z + Aabb.upperBound.z) };
	const FVector LocalCenter = Box3DMath::ToUEPos(LocalCenterB3);

	ImmersionDepthCm = SizeUE.Z;

	const double BoxVolumeCm3 = double(SizeUE.X) * double(SizeUE.Y) * double(SizeUE.Z);
	const double TotalVolumeCm3 = TotalDisplacedVolume > 0.0f ? double(TotalDisplacedVolume) : BoxVolumeCm3;

	// Sample points: explicit authoring wins; otherwise an NxM grid across the
	// bounds box, at the bounds centre height.
	ResolvedSamplesLocal.Reset();
	if (SamplePointsLocal.Num() > 0)
	{
		ResolvedSamplesLocal = SamplePointsLocal;
	}
	else
	{
		const int32 NX = FMath::Max(AutoSampleGrid.X, 1);
		const int32 NY = FMath::Max(AutoSampleGrid.Y, 1);
		for (int32 ix = 0; ix < NX; ++ix)
		{
			const double Fx = NX == 1 ? 0.5 : double(ix) / double(NX - 1);
			for (int32 iy = 0; iy < NY; ++iy)
			{
				const double Fy = NY == 1 ? 0.5 : double(iy) / double(NY - 1);
				const double Px = LocalCenter.X + (Fx - 0.5) * SizeUE.X;
				const double Py = LocalCenter.Y + (Fy - 0.5) * SizeUE.Y;
				ResolvedSamplesLocal.Emplace(Px, Py, LocalCenter.Z);
			}
		}
	}

	const int32 Count = ResolvedSamplesLocal.Num();
	if (Count == 0 || TotalVolumeCm3 <= KINDA_SMALL_NUMBER || ImmersionDepthCm <= KINDA_SMALL_NUMBER)
	{
		bDegenerate = true;
		UE_LOG(LogBox3D, Warning,
			TEXT("Box3DBuoyancy on %s: degenerate configuration (samples=%d, volume=%.1f cm^3, depth=%.1f cm); no forces applied."),
			*GetNameSafe(GetOwner()), Count, TotalVolumeCm3, ImmersionDepthCm);
		return false;
	}

	PerSampleVolumeCm3 = TotalVolumeCm3 / double(Count);
	return true;
}

void UBox3DBuoyancyComponent::HandlePreStep(UBox3DWorldSubsystem& InSubsystem, int64 /*StepIndex*/)
{
	if (!EnsureInitialized())
	{
		return;
	}
	if (!Body || !Body->HasValidBody())
	{
		return; // body destroyed mid-sim: skip cleanly (EndPlay unsubscribes).
	}

	const b3WorldId WorldId = InSubsystem.GetBox3DWorldId();
	const b3BodyId BodyId = Body->GetBodyId();

	// Deterministic sim clock and the body's exact post-previous-step pose.
	const float SimTime = float(InSubsystem.GetSimTimeSeconds());
	const FTransform BodyXf = Box3DMath::ToUETransform(b3Body_GetTransform(BodyId));

	// Up direction and g, taken directly in Box3D space from the world gravity.
	const b3Vec3 GravityB3 = b3World_GetGravity(WorldId);
	const float G = b3Length(GravityB3);
	if (G <= 0.0f)
	{
		return; // no gravity, no buoyancy.
	}
	const b3Vec3 UpB3 = { -GravityB3.x / G, -GravityB3.y / G, -GravityB3.z / G };

	const double HalfImmersionCm = 0.5 * ImmersionDepthCm;
	const double VolumeM3 = PerSampleVolumeCm3 * 1e-6; // cm^3 -> m^3
	const double LinDrag = double(LinearDragCoefficient);

	double SumFraction = 0.0;
	const int32 Count = ResolvedSamplesLocal.Num();
	for (int32 SampleIdx = 0; SampleIdx < Count; ++SampleIdx)
	{
		const FVector& LocalP = ResolvedSamplesLocal[SampleIdx];
		const FVector WorldP = BodyXf.TransformPosition(LocalP);
		const double SurfaceZ = GetWaterSurfaceZ(WorldP, SimTime);

		// Submerged fraction of a slab of height ImmersionDepth centred on the
		// sample: 0.5 when the sample sits exactly at the surface, so a body of
		// neutral relative density rests half-submerged.
		const double SlabBottom = WorldP.Z - HalfImmersionCm;
		const double Fraction = FMath::Clamp((SurfaceZ - SlabBottom) / ImmersionDepthCm, 0.0, 1.0);
		SumFraction += Fraction;
		if (Fraction <= 0.0)
		{
			continue;
		}

		// Optional flooding hook: a flooded compartment displaces less water, so
		// this sample's effective volume is scaled down (0 = fully flooded). Pulled
		// here so there is no dependency on delegate ordering.
		const double VolumeScale = SampleVolumeScale
			? FMath::Clamp<double>(SampleVolumeScale(SampleIdx, LocalP), 0.0, 1.0)
			: 1.0;
		const double EffectiveVolumeM3 = VolumeM3 * VolumeScale;

		const b3Pos PointB3 = Box3DMath::ToB3Pos(WorldP);

		// Buoyant force (N) along -gravity: rho * g * V_i * fraction.
		const float BuoyMag = float(double(FluidDensity) * double(G) * EffectiveVolumeM3 * Fraction);
		b3Vec3 ForceB3 = { UpB3.x * BuoyMag, UpB3.y * BuoyMag, UpB3.z * BuoyMag };

		// Linear drag opposing this point's velocity (already Box3D space, m/s).
		const b3Vec3 PointVel = b3Body_GetWorldPointVelocity(BodyId, PointB3);
		const float DragScale = float(LinDrag * Fraction);
		ForceB3.x -= PointVel.x * DragScale;
		ForceB3.y -= PointVel.y * DragScale;
		ForceB3.z -= PointVel.z * DragScale;

		b3Body_ApplyForce(BodyId, ForceB3, PointB3, true);
	}

	// Single angular-drag torque opposing spin, scaled by mean submersion.
	const double MeanFraction = Count > 0 ? SumFraction / double(Count) : 0.0;
	if (MeanFraction > 0.0 && AngularDragCoefficient > 0.0f)
	{
		const b3Vec3 Omega = b3Body_GetAngularVelocity(BodyId);
		const float AngScale = float(double(AngularDragCoefficient) * MeanFraction);
		const b3Vec3 Torque = { -Omega.x * AngScale, -Omega.y * AngScale, -Omega.z * AngScale };
		b3Body_ApplyTorque(BodyId, Torque, true);
	}
}
