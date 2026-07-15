// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DFloodingComponent.h"
#include "Box3DBodyComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DMath.h"
#include "Box3DRuntimeLog.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

// Live-tunable combat knob (UBox3DCombatSettings / box3d.combat.FloodRateScale):
// per-step multiplier on every breach's Torricelli inflow, read fresh each step
// so a designer can retune the flood rate mid-Simulate. The IConsoleVariable* is
// cached on first call; GetFloat() per step is cheap. Registered in Box3DRuntime
// (a dependency of this module), so it exists before the first read.
static float Box3DReadFloodRateScale()
{
	static IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("box3d.combat.FloodRateScale"));
	return CVar ? CVar->GetFloat() : 1.0f;
}

UBox3DFloodingComponent::UBox3DFloodingComponent()
{
	// No per-frame tick: all work happens on the subsystem's fixed-step hook.
	PrimaryComponentTick.bCanEverTick = false;
}

void UBox3DFloodingComponent::BeginPlay()
{
	Super::BeginPlay();

	if (const UWorld* World = GetWorld())
	{
		Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	}
	if (AActor* Owner = GetOwner())
	{
		Body = Owner->FindComponentByClass<UBox3DBodyComponent>();
		Buoyancy = Owner->FindComponentByClass<UBox3DBuoyancyComponent>();
	}

	if (!Subsystem)
	{
		UE_LOG(LogBox3D, Warning, TEXT("Box3DFlooding on %s: no Box3D world subsystem; flooding disabled."),
			*GetNameSafe(GetOwner()));
		return;
	}
	if (!Body)
	{
		UE_LOG(LogBox3D, Warning, TEXT("Box3DFlooding on %s: no UBox3DBodyComponent on the actor; flooding disabled."),
			*GetNameSafe(GetOwner()));
		return;
	}
	if (!Buoyancy)
	{
		UE_LOG(LogBox3D, Warning, TEXT("Box3DFlooding on %s: no UBox3DBuoyancyComponent on the actor; flooding needs one for the shared water surface. Disabled."),
			*GetNameSafe(GetOwner()));
		return;
	}

	// Body/buoyancy may not have initialised yet (component BeginPlay order is not
	// guaranteed); arm the hook now and lazily initialise on the first step at
	// which the body is valid.
	PreStepHandle = Subsystem->OnPreStep.AddUObject(this, &UBox3DFloodingComponent::HandlePreStep);
}

void UBox3DFloodingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Subsystem && PreStepHandle.IsValid())
	{
		Subsystem->OnPreStep.Remove(PreStepHandle);
		PreStepHandle.Reset();
	}
	// Drop the volume-scale hook so buoyancy stops calling into a dead component.
	if (Buoyancy)
	{
		Buoyancy->SampleVolumeScale = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

int32 UBox3DFloodingComponent::NumCompartments() const
{
	return FMath::Max(CompartmentGrid.X, 1) * FMath::Max(CompartmentGrid.Y, 1);
}

int32 UBox3DFloodingComponent::CompartmentForLocalPoint(const FVector& LocalPointCm) const
{
	const int32 GX = FMath::Max(CompartmentGrid.X, 1);
	const int32 GY = FMath::Max(CompartmentGrid.Y, 1);
	if (BoundsSizeCm.X <= KINDA_SMALL_NUMBER || BoundsSizeCm.Y <= KINDA_SMALL_NUMBER)
	{
		return -1; // bounds not derived yet
	}
	const double Fx = (LocalPointCm.X - BoundsMinCm.X) / BoundsSizeCm.X;
	const double Fy = (LocalPointCm.Y - BoundsMinCm.Y) / BoundsSizeCm.Y;
	const int32 Ix = FMath::Clamp(FMath::FloorToInt(Fx * GX), 0, GX - 1);
	const int32 Iy = FMath::Clamp(FMath::FloorToInt(Fy * GY), 0, GY - 1);
	return Ix * GY + Iy;
}

bool UBox3DFloodingComponent::EnsureInitialized()
{
	if (bInitialized)
	{
		return !bDegenerate;
	}
	if (!Body || !Body->HasValidBody() || !Subsystem || !Buoyancy)
	{
		return false; // body not created yet — try again next step.
	}

	bInitialized = true;

	if (const UWorld* World = GetWorld())
	{
		// UE gravity is cm/s^2; Torricelli wants m/s^2.
		const double GCmS2 = FMath::Abs(World->GetGravityZ());
		GravityAccelMS2 = GCmS2 > 1.0 ? Box3DMath::ToB3Acceleration(GCmS2) : 9.81;
	}

	// Hull shape bounds in BODY-LOCAL space, mapped to UE cm. This mirrors
	// UBox3DBuoyancyComponent::EnsureInitialized exactly: union each attached
	// shape's OWN local-space AABB (identity transform) rather than the body's
	// world AABB, so the compartment grid is independent of the hull's current
	// orientation (a listing ship must keep the same compartments).
	const b3BodyId BodyId = Body->GetBodyId();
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
						bValidShape = false;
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

	// Box3D local AABB -> UE cm through Box3DMath (the only place conversion may
	// live). The Y mirror swaps which converted corner is "lower" in Y, so take
	// the component-wise min/max of the two corners to keep BoundsMin the true
	// lower corner in UE space.
	const FVector CornerA = Box3DMath::ToUEVector(Aabb.lowerBound);
	const FVector CornerB = Box3DMath::ToUEVector(Aabb.upperBound);
	BoundsMinCm = CornerA.ComponentMin(CornerB);
	BoundsSizeCm = CornerA.ComponentMax(CornerB) - BoundsMinCm;

	// Explicit hull-bounds override (e.g. a ship pinning flooding to its real hull so
	// above-deck sail proxies don't inflate the flooded volume) wins over the shape
	// union. Marks the AABB valid so a body made only of "excluded" shapes can't be
	// mis-flagged degenerate.
	if (bHasBoundsOverride)
	{
		BoundsMinCm = BoundsOverrideCenterCm - BoundsOverrideHalfExtentCm;
		BoundsSizeCm = BoundsOverrideHalfExtentCm * 2.0;
		bHaveAabb = true;
	}

	const double HullVolumeCm3 = double(BoundsSizeCm.X) * double(BoundsSizeCm.Y) * double(BoundsSizeCm.Z);
	const int32 NComp = NumCompartments();
	CompartmentCapacityCm3 = NComp > 0 ? HullVolumeCm3 / double(NComp) : 0.0;

	if (!bHaveAabb || HullVolumeCm3 <= KINDA_SMALL_NUMBER || CompartmentCapacityCm3 <= KINDA_SMALL_NUMBER)
	{
		bDegenerate = true;
		UE_LOG(LogBox3D, Warning,
			TEXT("Box3DFlooding on %s: degenerate hull bounds (volume=%.1f cm^3, compartments=%d); flooding disabled."),
			*GetNameSafe(GetOwner()), HullVolumeCm3, NComp);
		return false;
	}

	CompartmentFillCm3.Init(0.0, NComp);
	LastBroadcastFraction.Init(0.0, NComp);

	// Assign compartments to any breaches added before the bounds were known.
	for (FBox3DHullBreach& B : Breaches)
	{
		if (B.Compartment < 0)
		{
			B.Compartment = CompartmentForLocalPoint(B.LocalPoint);
		}
	}

	// Register the per-sample volume-scale provider on the sibling buoyancy
	// component. Buoyancy PULLS this inside its own pre-step (no ordering
	// dependency): a flooded compartment loses its displaced volume.
	TWeakObjectPtr<UBox3DFloodingComponent> WeakThis(this);
	Buoyancy->SampleVolumeScale = [WeakThis](int32 /*SampleIndex*/, const FVector& SampleLocal) -> float
	{
		const UBox3DFloodingComponent* Self = WeakThis.Get();
		if (!Self || Self->CompartmentCapacityCm3 <= 0.0)
		{
			return 1.0f;
		}
		const int32 Comp = Self->CompartmentForLocalPoint(SampleLocal);
		if (!Self->CompartmentFillCm3.IsValidIndex(Comp))
		{
			return 1.0f;
		}
		const double Frac = Self->CompartmentFillCm3[Comp] / Self->CompartmentCapacityCm3;
		return float(FMath::Clamp(1.0 - Frac, 0.0, 1.0));
	};

	return true;
}

void UBox3DFloodingComponent::HandlePreStep(UBox3DWorldSubsystem& InSubsystem, int64 /*StepIndex*/)
{
	if (!EnsureInitialized())
	{
		return;
	}
	if (!Body || !Body->HasValidBody() || !Buoyancy)
	{
		return; // body destroyed mid-sim: skip cleanly (EndPlay unsubscribes).
	}

	const int32 NComp = CompartmentFillCm3.Num();
	if (NComp == 0)
	{
		return;
	}

	// One-shot coverage check (once the buoyancy component has resolved its
	// samples, which happens lazily on its own first pre-step): a compartment
	// containing NO buoyancy sample can fill but never removes displaced volume,
	// so the hull will not settle when it floods — silent with both components'
	// defaults (2x2 corner samples vs 3x2 compartments). Warn loudly.
	if (!bCoverageChecked)
	{
		const TArray<FVector>& Samples = Buoyancy->GetResolvedSamplesLocal();
		if (Samples.Num() > 0)
		{
			bCoverageChecked = true;
			TArray<bool> Covered;
			Covered.Init(false, NComp);
			for (const FVector& S : Samples)
			{
				const int32 Comp = CompartmentForLocalPoint(S);
				if (Covered.IsValidIndex(Comp))
				{
					Covered[Comp] = true;
				}
			}
			FString Uncovered;
			for (int32 c = 0; c < NComp; ++c)
			{
				if (!Covered[c])
				{
					Uncovered += FString::Printf(TEXT(" %d"), c);
				}
			}
			if (!Uncovered.IsEmpty())
			{
				UE_LOG(LogBox3D, Warning,
					TEXT("Box3DFlooding on %s: compartment(s)%s contain no buoyancy sample point — flooding there adds weight but never removes displaced volume, so the hull may refuse to settle/sink. Align the buoyancy sample grid with CompartmentGrid (%dx%d), e.g. AutoSampleGrid >= the compartment grid."),
					*GetNameSafe(GetOwner()), *Uncovered, CompartmentGrid.X, CompartmentGrid.Y);
			}
		}
	}

	const b3WorldId WorldId = InSubsystem.GetBox3DWorldId();
	const b3BodyId BodyId = Body->GetBodyId();
	const double Dt = double(InSubsystem.GetFixedTimeStep());
	const float SimTime = float(InSubsystem.GetSimTimeSeconds());
	const FTransform BodyXf = Box3DMath::ToUETransform(b3Body_GetTransform(BodyId));

	// --- 1. Torricelli ingress through unplugged breaches ---
	// Live combat knob: scale the per-step inflow (0 freezes the fill, >1 speeds
	// it). Read once per step; pump/weight/free-surface paths are unaffected.
	const double FloodRateScale = double(Box3DReadFloodRateScale());
	for (const FBox3DHullBreach& B : Breaches)
	{
		if (B.bPlugged || !CompartmentFillCm3.IsValidIndex(B.Compartment))
		{
			continue;
		}
		const FVector HoleWorld = BodyXf.TransformPosition(B.LocalPoint); // cm
		const double SurfaceZ = Buoyancy->GetWaterSurfaceZ(HoleWorld, SimTime); // cm
		const double HeadCm = SurfaceZ - HoleWorld.Z;
		if (HeadCm <= 0.0)
		{
			continue; // hole above the surface ingests nothing (emergent counterplay)
		}
		const double HeadM = Box3DMath::ToB3Length(HeadCm);
		const double AreaM2 = double(B.HoleAreaCm2) * 1.0e-4; // cm^2 -> m^2
		// Q = Cd * A * sqrt(2 g h)  [m^3/s]
		const double QM3S = double(DischargeCoefficient) * AreaM2 * FMath::Sqrt(2.0 * GravityAccelMS2 * HeadM);
		const double InflowCm3 = QM3S * Dt * 1.0e6 * FloodRateScale; // m^3 -> cm^3, scaled
		CompartmentFillCm3[B.Compartment] += InflowCm3;
	}

	// --- 2. Pump: PumpRate (L/s) total, split across currently-flooding compartments ---
	{
		int32 NumFlooding = 0;
		for (int32 c = 0; c < NComp; ++c)
		{
			if (CompartmentFillCm3[c] > 0.0)
			{
				++NumFlooding;
			}
		}
		if (NumFlooding > 0 && PumpRateLitersPerS > 0.0f)
		{
			// 1 liter = 1000 cm^3; split the per-step pump volume evenly.
			const double PumpStepCm3 = double(PumpRateLitersPerS) * 1000.0 * Dt;
			const double PerCompCm3 = PumpStepCm3 / double(NumFlooding);
			for (int32 c = 0; c < NComp; ++c)
			{
				if (CompartmentFillCm3[c] > 0.0)
				{
					CompartmentFillCm3[c] = FMath::Max(0.0, CompartmentFillCm3[c] - PerCompCm3);
				}
			}
		}
	}

	// Clamp every compartment to [0, capacity].
	for (int32 c = 0; c < NComp; ++c)
	{
		CompartmentFillCm3[c] = FMath::Clamp(CompartmentFillCm3[c], 0.0, CompartmentCapacityCm3);
	}

	// --- 3. Apply flood-water weight at the (bias-shifted) compartment centroids ---
	const b3Vec3 GravityB3 = b3World_GetGravity(WorldId); // m/s^2, Box3D space (down)
	const double FluidDensity = double(Buoyancy->FluidDensity); // kg/m^3
	const int32 GX = FMath::Max(CompartmentGrid.X, 1);
	const int32 GY = FMath::Max(CompartmentGrid.Y, 1);
	const double CellSizeX = BoundsSizeCm.X / double(GX);
	const double CellSizeY = BoundsSizeCm.Y / double(GY);
	const double HalfCellY = 0.5 * CellSizeY;

	// Which way is "down the beam": moving +Y local changes world Z by
	// LocalYWorldZ; the low side is the sign that lowers Z. Free water pools
	// there, shifting the water CG toward it (the destabilising free-surface
	// effect that makes a listing ship list harder).
	const double LocalYWorldZ = BodyXf.TransformVector(FVector(0.0, 1.0, 0.0)).Z;
	const double LowSideSign = LocalYWorldZ != 0.0 ? -FMath::Sign(LocalYWorldZ) : 0.0;

	for (int32 c = 0; c < NComp; ++c)
	{
		const double FillCm3 = CompartmentFillCm3[c];
		if (FillCm3 <= 0.0)
		{
			continue;
		}
		const int32 Ix = c / GY;
		const int32 Iy = c % GY;
		// Body-local centroid of the compartment cell (bounds centre in Z).
		FVector CentroidLocal(
			BoundsMinCm.X + (double(Ix) + 0.5) * CellSizeX,
			BoundsMinCm.Y + (double(Iy) + 0.5) * CellSizeY,
			BoundsMinCm.Z + 0.5 * BoundsSizeCm.Z);
		// Free-surface bias: shift the water CG toward the low side within the cell.
		CentroidLocal.Y += LowSideSign * double(FreeSurfaceBias) * HalfCellY;

		const FVector CentroidWorld = BodyXf.TransformPosition(CentroidLocal);
		const b3Pos PointB3 = Box3DMath::ToB3Pos(CentroidWorld);

		// Weight = mass * gravity vector (N, pointing down in Box3D space).
		const double WaterMassKg = (FillCm3 * 1.0e-6) * FluidDensity; // cm^3->m^3 * density
		const b3Vec3 WeightB3 = {
			float(GravityB3.x * WaterMassKg),
			float(GravityB3.y * WaterMassKg),
			float(GravityB3.z * WaterMassKg) };
		b3Body_ApplyForce(BodyId, WeightB3, PointB3, true);
	}

	// --- Delegates: per-compartment fill changes + sinking-state crossing ---
	double TotalFillCm3 = 0.0;
	for (int32 c = 0; c < NComp; ++c)
	{
		TotalFillCm3 += CompartmentFillCm3[c];
		const double Frac = CompartmentCapacityCm3 > 0.0 ? CompartmentFillCm3[c] / CompartmentCapacityCm3 : 0.0;
		if (FMath::Abs(Frac - LastBroadcastFraction[c]) > 0.01)
		{
			LastBroadcastFraction[c] = Frac;
			OnCompartmentFloodingChanged.Broadcast(c, float(Frac));
		}
	}
	const double TotalCapacityCm3 = CompartmentCapacityCm3 * double(NComp);
	const bool bNowSinking = TotalFillCm3 > 0.5 * TotalCapacityCm3;
	if (bNowSinking != bSinking)
	{
		bSinking = bNowSinking;
		OnSinkingStateChanged.Broadcast(bSinking);
	}
}

void UBox3DFloodingComponent::SetHullBoundsOverride(FVector CenterCm, FVector HalfExtentCm)
{
	BoundsOverrideCenterCm = CenterCm;
	BoundsOverrideHalfExtentCm = HalfExtentCm;
	bHasBoundsOverride = !HalfExtentCm.IsNearlyZero();
}

int32 UBox3DFloodingComponent::AddBreach(FVector BodyLocalPointCm, float HoleAreaCm2)
{
	if (HoleAreaCm2 <= 0.0f)
	{
		return -1;
	}
	FBox3DHullBreach B;
	B.LocalPoint = BodyLocalPointCm;
	B.HoleAreaCm2 = HoleAreaCm2;
	B.Compartment = bInitialized ? CompartmentForLocalPoint(BodyLocalPointCm) : -1;
	B.bPlugged = false;
	return Breaches.Add(B);
}

bool UBox3DFloodingComponent::PlugBreach(int32 BreachId)
{
	if (!Breaches.IsValidIndex(BreachId))
	{
		return false;
	}
	Breaches[BreachId].bPlugged = true;
	return true;
}

float UBox3DFloodingComponent::GetCompartmentFill(int32 Compartment) const
{
	if (!CompartmentFillCm3.IsValidIndex(Compartment) || CompartmentCapacityCm3 <= 0.0)
	{
		return 0.0f;
	}
	return float(FMath::Clamp(CompartmentFillCm3[Compartment] / CompartmentCapacityCm3, 0.0, 1.0));
}

float UBox3DFloodingComponent::GetTotalFloodedLiters() const
{
	double SumCm3 = 0.0;
	for (const double Fill : CompartmentFillCm3)
	{
		SumCm3 += Fill;
	}
	return float(SumCm3 / 1000.0); // 1 liter = 1000 cm^3
}

float UBox3DFloodingComponent::GetTotalCapacityLiters() const
{
	// Per-compartment capacity times the compartment count = full hull interior
	// volume. Zero until EnsureInitialized has derived the hull bounds.
	const double TotalCm3 = CompartmentCapacityCm3 * double(NumCompartments());
	return float(TotalCm3 / 1000.0); // 1 liter = 1000 cm^3
}
