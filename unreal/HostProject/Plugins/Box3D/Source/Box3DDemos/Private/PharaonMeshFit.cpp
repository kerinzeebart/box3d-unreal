// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonMeshFit.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectThreadContext.h"

UStaticMesh* PharaonMeshFit::LoadIfPresent(const TSoftObjectPtr<UStaticMesh>& Soft)
{
	if (Soft.IsNull())
	{
		return nullptr;
	}
	// Loading /Game content from inside a UObject constructor (CDO creation at
	// module load) is unsafe; the callers re-run from OnConstruction/BeginPlay
	// where this succeeds.
	if (FUObjectThreadContext::Get().IsInConstructor > 0)
	{
		return nullptr;
	}
	// DoesPackageExist keeps CI logs clean: the PharaonAssets pack only ships in
	// showcase projects, and a raw LoadSynchronous on a missing path warns loudly.
	const FString PackageName = Soft.ToSoftObjectPath().GetLongPackageName();
	if (PackageName.IsEmpty() || !FPackageName::DoesPackageExist(PackageName))
	{
		return nullptr;
	}
	return Soft.LoadSynchronous();
}

bool PharaonMeshFit::ApplyFitted(UStaticMeshComponent* MeshComp, const TSoftObjectPtr<UStaticMesh>& Soft,
	const FVector& TargetHalfExtent, const FVector& LocalCenter, const FRotator& RelRot)
{
	if (!MeshComp)
	{
		return false;
	}
	UStaticMesh* Mesh = LoadIfPresent(Soft);
	if (!Mesh)
	{
		return false;
	}

	const FBox MeshBox = Mesh->GetBoundingBox();
	const FVector MeshExtent = MeshBox.GetExtent();
	if (MeshExtent.GetMin() <= KINDA_SMALL_NUMBER || TargetHalfExtent.GetMin() <= 0.0)
	{
		return false;
	}

	// Component transform order is Scale -> Rotate -> Translate, so the scale is
	// solved in MESH-LOCAL axes: map the target extents back through the rotation
	// (|R^T| * H — exact when R only swaps axes) and fill them per axis.
	const FQuat Q = RelRot.Quaternion();
	const FQuat QInv = Q.Inverse();
	const FVector BackX = QInv.RotateVector(FVector::XAxisVector);
	const FVector BackY = QInv.RotateVector(FVector::YAxisVector);
	const FVector BackZ = QInv.RotateVector(FVector::ZAxisVector);
	const FVector LocalTarget(
		FMath::Abs(BackX.X) * TargetHalfExtent.X + FMath::Abs(BackY.X) * TargetHalfExtent.Y + FMath::Abs(BackZ.X) * TargetHalfExtent.Z,
		FMath::Abs(BackX.Y) * TargetHalfExtent.X + FMath::Abs(BackY.Y) * TargetHalfExtent.Y + FMath::Abs(BackZ.Y) * TargetHalfExtent.Z,
		FMath::Abs(BackX.Z) * TargetHalfExtent.X + FMath::Abs(BackY.Z) * TargetHalfExtent.Y + FMath::Abs(BackZ.Z) * TargetHalfExtent.Z);
	const FVector Scale = LocalTarget / MeshExtent;

	// Re-centre: the mesh bounds centre lands at Q * (Scale * c); cancel it so the
	// fitted box is centred on LocalCenter (usually the collision shape's centre).
	const FVector ScaledCenter = Q.RotateVector(Scale * MeshBox.GetCenter());

	MeshComp->SetStaticMesh(Mesh);
	MeshComp->SetRelativeRotation(RelRot);
	MeshComp->SetRelativeScale3D(Scale);
	MeshComp->SetRelativeLocation(LocalCenter - ScaledCenter);
	MeshComp->SetVisibility(true);
	return true;
}
