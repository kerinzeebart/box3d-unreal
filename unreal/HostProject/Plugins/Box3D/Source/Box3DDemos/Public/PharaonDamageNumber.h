// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PharaonDamageNumber.generated.h"

class UTextRenderComponent;

/**
 * Purely cosmetic floating combat damage number: a world-space, camera-facing
 * UTextRenderComponent that shows the hit's integer damage at the impact point,
 * rises ~RiseCm over its life and fades out, then self-destructs. It replaces the
 * old SDF impact-glow flash — a re-skin, not a new system (the ship still caps a
 * handful live and destroys the oldest, and the actor is spawned from the ship's
 * post-step hull-hit handler).
 *
 * NOTHING here touches the Box3D fixed-step sim: the text has no collision, the
 * rise/fade run on engine wall-clock time in Tick, and the actor is spawned after
 * the step from the hit handler. It only draws a number on screen.
 *
 * Unlike the old glow this is NOT pack-gated: the engine's default text font is
 * always present, so both own and enemy hits show a number in every build
 * (headless included — the actor just has no viewport to draw into there).
 */
UCLASS()
class BOX3DDEMOS_API APharaonDamageNumber : public AActor
{
	GENERATED_BODY()

public:
	APharaonDamageNumber();

	virtual void Tick(float DeltaSeconds) override;

	/** Spawn a rising damage number at WorldPoint (UE cm) reading DamageInt, sized
	 *  by breach Tier (1/2/3 -> small/medium/large text). Returns the spawned actor,
	 *  or null when the world is unavailable. The only entry point. */
	static APharaonDamageNumber* SpawnAtImpact(UWorld* World, const FVector& WorldPoint, int32 Tier, int32 DamageInt);

	/** Seconds the number takes to rise + fade fully out, then self-destruct. */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|Damage", meta = (ClampMin = "0.05"))
	float LifeSeconds = 1.5f;

	/** How far the number rises over its life (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float RiseCm = 150.0f;

	/** World-up offset (cm) the number spawns ABOVE the raw impact point, so it
	 *  clears the NS_Explosion smoke/flash that now bursts at the same spot and
	 *  reads over the blast. Tunable after a visual check. */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float SpawnHeightOffsetCm = 350.0f;

	/** Pop-in punch: seconds over which the number scales from small up to full as
	 *  it appears (a quick "hit" emphasis). 0 disables the pop. */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|Damage", meta = (ClampMin = "0"))
	float PopInSeconds = 0.12f;

	/** World text height (cm) per breach tier (1/2/3 -> small/medium/large). Bigger
	 *  hits read bigger; sized up so a number reads over the impact explosion. */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|Damage")
	FVector TierTextHeightsCm = FVector(120.0f, 180.0f, 280.0f);

private:
	/** Orient the text to face the local player camera (cosmetic; no-op headless). */
	void FaceCamera();

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> Text;

	FVector SpawnLocation = FVector::ZeroVector;
	float Age = 0.0f;
};
