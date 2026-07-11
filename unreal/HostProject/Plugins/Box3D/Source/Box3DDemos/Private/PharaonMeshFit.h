// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPtr.h"

class UStaticMesh;
class UStaticMeshComponent;

/**
 * Soft-referenced showcase-art loader for the Operation Pharaon demo.
 *
 * The Pharaon actors default their visual meshes to soft paths inside the
 * "/Game/PharaonAssets" art pack, which only exists in showcase projects (UMCP).
 * These helpers load an asset ONLY when its package actually exists, so CI /
 * HostProject worlds fall back to engine primitives with clean logs, and they
 * refuse to load during object construction (CDO constructors must never pull
 * /Game content).
 */
namespace PharaonMeshFit
{
	/** Load Soft if (and only if) its package exists and we are not inside a
	 *  UObject constructor. Returns nullptr quietly otherwise. */
	UStaticMesh* LoadIfPresent(const TSoftObjectPtr<UStaticMesh>& Soft);

	/**
	 * Show Soft on MeshComp scaled and offset so its bounding box exactly fills a
	 * box of TargetHalfExtent centred on LocalCenter (parent-relative), after
	 * applying RelRot. The per-axis fit is exact for axis-swap rotations
	 * (multiples of 90 degrees) and approximate otherwise. Returns false — with
	 * MeshComp left untouched — when the asset can't be loaded, so callers keep
	 * their engine-primitive fallback.
	 */
	bool ApplyFitted(UStaticMeshComponent* MeshComp, const TSoftObjectPtr<UStaticMesh>& Soft,
		const FVector& TargetHalfExtent, const FVector& LocalCenter,
		const FRotator& RelRot = FRotator::ZeroRotator);
}
