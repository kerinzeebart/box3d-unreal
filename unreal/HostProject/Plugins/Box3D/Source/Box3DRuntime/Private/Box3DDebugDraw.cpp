// Copyright 2026 kerinzeebart. All Rights Reserved.

// b3DebugDraw -> DrawDebug* helpers (world line batcher, one-frame lifetime).
// Only the callbacks with a natural UE primitive are implemented; the rest keep
// the no-op stubs from b3DefaultDebugDraw. Shape outlines require the
// retained-mode createDebugShape path (b3WorldDef callbacks) and are not drawn
// yet; per-shape AABBs (drawBounds) stand in for them.

#include "Box3DDebugDraw.h"
#include "Box3DMath.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

namespace
{
	FColor ToUEColor(b3HexColor Color)
	{
		return FColor(uint8(Color >> 16), uint8(Color >> 8), uint8(Color), 255);
	}

	void DrawSegmentFcn(b3Pos P1, b3Pos P2, b3HexColor Color, void* Context)
	{
		DrawDebugLine(static_cast<const UWorld*>(Context), Box3DMath::ToUEPos(P1), Box3DMath::ToUEPos(P2), ToUEColor(Color));
	}

	void DrawPointFcn(b3Pos P, float Size, b3HexColor Color, void* Context)
	{
		DrawDebugPoint(static_cast<const UWorld*>(Context), Box3DMath::ToUEPos(P), Size, ToUEColor(Color));
	}

	void DrawSphereFcn(b3Pos P, float Radius, b3HexColor Color, float /*Alpha*/, void* Context)
	{
		DrawDebugSphere(static_cast<const UWorld*>(Context), Box3DMath::ToUEPos(P),
			float(Radius * Box3DMath::MetersToUE), 12, ToUEColor(Color));
	}

	void DrawCapsuleFcn(b3Pos P1, b3Pos P2, float Radius, b3HexColor Color, float /*Alpha*/, void* Context)
	{
		const UWorld* World = static_cast<const UWorld*>(Context);
		const FVector A = Box3DMath::ToUEPos(P1);
		const FVector B = Box3DMath::ToUEPos(P2);
		const float RadiusUE = float(Radius * Box3DMath::MetersToUE);
		const FVector Axis = B - A;
		const double AxisLength = Axis.Length();
		if (AxisLength < UE_KINDA_SMALL_NUMBER)
		{
			DrawDebugSphere(World, A, RadiusUE, 12, ToUEColor(Color));
			return;
		}
		// UE capsule HalfHeight spans center to cap tip; the segment spans the
		// hemisphere centers.
		DrawDebugCapsule(World, (A + B) * 0.5, float(AxisLength * 0.5) + RadiusUE, RadiusUE,
			FQuat::FindBetweenNormals(FVector::UpVector, Axis / AxisLength), ToUEColor(Color));
	}

	void DrawTransformFcn(b3WorldTransform Transform, void* Context)
	{
		const FTransform UE = Box3DMath::ToUETransform(Transform);
		DrawDebugCoordinateSystem(static_cast<const UWorld*>(Context), UE.GetLocation(), UE.Rotator(), 50.0f);
	}

	void DrawBoundsFcn(b3AABB Aabb, b3HexColor Color, void* Context)
	{
		// The Y mirror swaps which converted corner is "lower"; recenter.
		const FVector A = Box3DMath::ToUEVector(Aabb.lowerBound);
		const FVector B = Box3DMath::ToUEVector(Aabb.upperBound);
		DrawDebugBox(static_cast<const UWorld*>(Context), (A + B) * 0.5, (B - A).GetAbs() * 0.5, ToUEColor(Color));
	}

	void DrawBoxFcn(b3Vec3 Extents, b3WorldTransform Transform, b3HexColor Color, void* Context)
	{
		const FTransform UE = Box3DMath::ToUETransform(Transform);
		// Extents are unsigned half sizes; only the length scale applies.
		const FVector ExtentsUE(Extents.x * Box3DMath::MetersToUE, Extents.y * Box3DMath::MetersToUE, Extents.z * Box3DMath::MetersToUE);
		DrawDebugBox(static_cast<const UWorld*>(Context), UE.GetLocation(), ExtentsUE, UE.GetRotation(), ToUEColor(Color));
	}
}

namespace Box3DDebugDraw
{
	void Draw(const UWorld* World, b3WorldId WorldId)
	{
		if (!World || !b3World_IsValid(WorldId))
		{
			return;
		}

		b3DebugDraw Draw = b3DefaultDebugDraw();
		Draw.DrawSegmentFcn = &DrawSegmentFcn;
		Draw.DrawPointFcn = &DrawPointFcn;
		Draw.DrawSphereFcn = &DrawSphereFcn;
		Draw.DrawCapsuleFcn = &DrawCapsuleFcn;
		Draw.DrawTransformFcn = &DrawTransformFcn;
		Draw.DrawBoundsFcn = &DrawBoundsFcn;
		Draw.DrawBoxFcn = &DrawBoxFcn;
		Draw.drawShapes = true; // needs retained-mode debug shapes; harmless until then
		Draw.drawJoints = true;
		Draw.drawBounds = true;
		Draw.context = const_cast<UWorld*>(World);

		b3World_Draw(WorldId, &Draw, B3_DEFAULT_MASK_BITS);
	}
}
