// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Box3DFloodingVisualizer.h"

#include "Box3DBodyComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DFloodingComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PrimitiveDrawingUtils.h"
#include "SceneManagement.h"

namespace
{
	// Blue (dry) -> red (full) tint for a compartment fill fraction in [0,1].
	FLinearColor FillTint(float Fraction)
	{
		const float F = FMath::Clamp(Fraction, 0.0f, 1.0f);
		return FMath::Lerp(FLinearColor(0.15f, 0.45f, 1.0f), FLinearColor(1.0f, 0.15f, 0.1f), F);
	}
}

void FBox3DFloodingVisualizer::DrawVisualization(const UActorComponent* Component, const FSceneView* View,
	FPrimitiveDrawInterface* PDI)
{
	const UBox3DFloodingComponent* Flooding = Cast<const UBox3DFloodingComponent>(Component);
	if (!Flooding || !PDI)
	{
		return;
	}

	// Hull bounds are derived only after the component's first pre-step with a
	// valid body; a zero size means "not yet initialised" — draw nothing.
	const FVector BoundsMin = Flooding->GetBoundsMinCm();
	const FVector BoundsSize = Flooding->GetBoundsSizeCm();
	if (BoundsSize.X <= KINDA_SMALL_NUMBER || BoundsSize.Y <= KINDA_SMALL_NUMBER || BoundsSize.Z <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	AActor* Owner = Flooding->GetOwner();
	if (!Owner)
	{
		return;
	}

	// The compartment bounds are in the driven body frame; use the body
	// component's world transform (rigid, no scale) to place them, matching how
	// the flooding solve transforms body-local points to world. Fall back to the
	// actor transform when no body component is present (they coincide for ships).
	const UBox3DBodyComponent* Body = Owner->FindComponentByClass<UBox3DBodyComponent>();
	FTransform BodyXf = Body ? Body->GetBodyFrameTransform() : Owner->GetActorTransform();
	BodyXf.RemoveScaling();
	const FMatrix BodyMatrix = BodyXf.ToMatrixNoScale();

	const int32 GX = FMath::Max(Flooding->CompartmentGrid.X, 1);
	const int32 GY = FMath::Max(Flooding->CompartmentGrid.Y, 1);
	const double CellX = BoundsSize.X / double(GX);
	const double CellY = BoundsSize.Y / double(GY);

	// --- Compartments: wireframe boxes tinted by fill ------------------------
	// Layout matches UBox3DFloodingComponent: compartment c has Ix = c / GY,
	// Iy = c % GY, full hull height in Z.
	for (int32 c = 0; c < GX * GY; ++c)
	{
		const int32 Ix = c / GY;
		const int32 Iy = c % GY;
		const FVector CellMin(
			BoundsMin.X + double(Ix) * CellX,
			BoundsMin.Y + double(Iy) * CellY,
			BoundsMin.Z);
		const FVector CellMax(
			CellMin.X + CellX,
			CellMin.Y + CellY,
			BoundsMin.Z + BoundsSize.Z);
		const FBox CompartmentBox(CellMin, CellMax);
		DrawWireBox(PDI, BodyMatrix, CompartmentBox, FillTint(Flooding->GetCompartmentFill(c)), SDPG_World, 1.5f);
	}

	// --- Breaches: spheres; plugged ones dimmed + X-ed out -------------------
	const FVector LocalAxisX = BodyXf.TransformVectorNoScale(FVector(1, 0, 0)).GetSafeNormal();
	const FVector LocalAxisY = BodyXf.TransformVectorNoScale(FVector(0, 1, 0)).GetSafeNormal();
	for (const FBox3DHullBreach& Breach : Flooding->GetBreaches())
	{
		const FVector WorldPoint = BodyXf.TransformPosition(Breach.LocalPoint);
		// Physical hole radius from its area, clamped to a readable viewport size.
		const double Radius = FMath::Clamp(FMath::Sqrt(FMath::Max(Breach.HoleAreaCm2, 0.0f) / PI), 8.0, 40.0);

		if (Breach.bPlugged)
		{
			const FLinearColor Dim(0.4f, 0.4f, 0.4f);
			DrawWireSphere(PDI, WorldPoint, Dim, Radius, 12, SDPG_World, 1.0f);
			// X across the plugged hole, spanning a little past the sphere.
			const double S = Radius * 1.4;
			PDI->DrawLine(WorldPoint - LocalAxisX * S - LocalAxisY * S,
				WorldPoint + LocalAxisX * S + LocalAxisY * S, Dim, SDPG_World, 2.0f);
			PDI->DrawLine(WorldPoint - LocalAxisX * S + LocalAxisY * S,
				WorldPoint + LocalAxisX * S - LocalAxisY * S, Dim, SDPG_World, 2.0f);
		}
		else
		{
			DrawWireSphere(PDI, WorldPoint, FLinearColor(1.0f, 0.5f, 0.0f), Radius, 12, SDPG_World, 2.0f);
		}
	}

	// --- Water line: the surface where it cuts the hull footprint ------------
	const UBox3DBuoyancyComponent* Buoyancy = Owner->FindComponentByClass<UBox3DBuoyancyComponent>();
	if (Buoyancy)
	{
		// Deterministic sim time so the drawn waterline matches the simulated
		// surface during Simulate; 0 (resting phase) before the sim runs.
		float SimTime = 0.0f;
		if (const UWorld* World = Flooding->GetWorld())
		{
			if (const UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>())
			{
				SimTime = float(Subsystem->GetSimTimeSeconds());
			}
		}

		// World-XY footprint of the hull box (8 corners transformed to world).
		FVector Corner0 = BodyXf.TransformPosition(BoundsMin);
		double MinX = Corner0.X, MaxX = Corner0.X, MinY = Corner0.Y, MaxY = Corner0.Y;
		for (int32 Bits = 1; Bits < 8; ++Bits)
		{
			const FVector Local(
				BoundsMin.X + ((Bits & 1) ? BoundsSize.X : 0.0),
				BoundsMin.Y + ((Bits & 2) ? BoundsSize.Y : 0.0),
				BoundsMin.Z + ((Bits & 4) ? BoundsSize.Z : 0.0));
			const FVector W = BodyXf.TransformPosition(Local);
			MinX = FMath::Min(MinX, W.X); MaxX = FMath::Max(MaxX, W.X);
			MinY = FMath::Min(MinY, W.Y); MaxY = FMath::Max(MaxY, W.Y);
		}

		// Sample the surface along the footprint rectangle's edges and draw it as
		// a closed polyline (waves make it non-flat, so subdivide each edge).
		const FLinearColor WaterColor(0.1f, 0.6f, 1.0f);
		const int32 Segments = 12;
		auto SurfacePoint = [&](double X, double Y)
		{
			return FVector(X, Y, Buoyancy->GetWaterSurfaceZ(FVector(X, Y, 0.0), SimTime));
		};
		// Perimeter vertices: bottom, right, top, left edges.
		TArray<FVector2D> Loop;
		for (int32 i = 0; i < Segments; ++i) { const double t = double(i) / Segments; Loop.Add(FVector2D(FMath::Lerp(MinX, MaxX, t), MinY)); }
		for (int32 i = 0; i < Segments; ++i) { const double t = double(i) / Segments; Loop.Add(FVector2D(MaxX, FMath::Lerp(MinY, MaxY, t))); }
		for (int32 i = 0; i < Segments; ++i) { const double t = double(i) / Segments; Loop.Add(FVector2D(FMath::Lerp(MaxX, MinX, t), MaxY)); }
		for (int32 i = 0; i < Segments; ++i) { const double t = double(i) / Segments; Loop.Add(FVector2D(MinX, FMath::Lerp(MaxY, MinY, t))); }
		for (int32 i = 0; i < Loop.Num(); ++i)
		{
			const FVector2D& A = Loop[i];
			const FVector2D& B = Loop[(i + 1) % Loop.Num()];
			PDI->DrawLine(SurfacePoint(A.X, A.Y), SurfacePoint(B.X, B.Y), WaterColor, SDPG_World, 1.0f);
		}
	}
}
