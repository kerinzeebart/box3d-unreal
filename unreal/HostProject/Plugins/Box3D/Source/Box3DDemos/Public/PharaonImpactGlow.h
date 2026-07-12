// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PharaonImpactGlow.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * Purely cosmetic, world-anchored impact glow: a small camera-facing plane with a
 * dynamic instance of the UIMaterialLab SDF-effects material, spawned at a hull
 * hit point, that fades out over ~GlowLifeSeconds and destroys itself.
 *
 * NOTHING here touches the Box3D fixed-step sim: the plane has no collision, the
 * fade runs on engine wall-clock time in Tick, and the actor is spawned from the
 * ship's post-step hit handler. It exists only to draw a flash on screen.
 *
 * Pack-gated: SpawnAtImpact loads the SDF material through a null-safe soft path
 * (the UIMaterialLab pack ships only in the showcase project). Where that package
 * does not exist — CI, the HostProject test env — SpawnAtImpact spawns NOTHING
 * and returns null (never a grey placeholder plane), so headless runs are clean.
 */
UCLASS()
class BOX3DDEMOS_API APharaonImpactGlow : public AActor
{
	GENERATED_BODY()

public:
	APharaonImpactGlow();

	virtual void Tick(float DeltaSeconds) override;

	/** Spawn a glow at WorldPoint (UE cm) sized by breach Tier (1/2/3). Returns the
	 *  spawned actor, or null when the UIMaterialLab pack is absent (no spawn made)
	 *  or the world/plane mesh is unavailable. The only entry point — the ctor sets
	 *  no material so a bare CDO/placement never shows anything. */
	static APharaonImpactGlow* SpawnAtImpact(UWorld* World, const FVector& WorldPoint, int32 Tier);

	/** Soft path to the SDF effects material skinned onto the glow. Overridable, but
	 *  only meaningful where the UIMaterialLab pack exists. */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|Glow")
	TSoftObjectPtr<UMaterialInterface> GlowMaterial =
		TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(
			TEXT("/Game/UIMaterialLab/Materials/4_Shapes/5_SDF_Effects/MI_UI_SDF_Effects_2.MI_UI_SDF_Effects_2")));

	/** Seconds the glow takes to fade fully out, then self-destruct. */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|Glow", meta = (ClampMin = "0.05"))
	float GlowLifeSeconds = 1.5f;

	/** Plane edge size (cm) per breach tier (1/2/3 -> small/medium/large). */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|Glow")
	FVector TierSizesCm = FVector(150.0f, 250.0f, 400.0f);

private:
	/** Orient the plane to face the local player camera (cosmetic; no-op with no PC). */
	void FaceCamera();

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> PlaneMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GlowMID;

	// Scalar params discovered on the material at spawn (empty NAME_None => absent).
	FName OpacityParam = NAME_None; // driven 1 -> 0 as the glow fades
	FName PulseParam = NAME_None;   // driven 0 -> 1 as an optional radial pulse

	float Age = 0.0f;
};
