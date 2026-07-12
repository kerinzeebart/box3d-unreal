// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "PharaonShakes.generated.h"

/**
 * A tiny, fully self-contained camera-shake PATTERN for Operation Pharaon combat
 * juice. Deliberately NOT the EngineCameras plugin's Perlin/WaveOscillator
 * patterns: UCameraShakePattern lives in the Engine module (Camera/
 * CameraShakeBase.h), so a hand-rolled pattern keeps the whole feature inside
 * Box3DDemos with no extra module/.uplugin dependency to verify or ship.
 *
 * The offset is a sum of incommensurate sines per axis (a cheap band-limited
 * pseudo-noise) so it reads as an organic rattle rather than a pure sinusoid,
 * and it is a pure function of elapsed pattern time — deterministic, no engine
 * wall-clock, no randomness. Blend-in/out and finite/looping duration are
 * reported through FCameraShakeInfo so the UCameraShakeBase owner applies the
 * envelope automatically (this pattern returns raw, additive, local offsets).
 */
UCLASS()
class BOX3DDEMOS_API UPharaonShakePattern : public UCameraShakePattern
{
	GENERATED_BODY()

public:
	UPharaonShakePattern(const FObjectInitializer& ObjectInitializer);

	/** Peak positional offset, cm. */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Shake")
	float LocAmplitude = 8.0f;

	/** Peak rotational offset, degrees (pitch/yaw/roll). */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Shake")
	float RotAmplitude = 0.8f;

	/** Base oscillation frequency, Hz. */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Shake", meta = (ClampMin = "0"))
	float Frequency = 8.0f;

	/** Total duration, seconds. <= 0 means an infinite (looping) shake that must
	 *  be stopped explicitly (the flooding sway). */
	UPROPERTY(EditAnywhere, Category = "Pharaon|Shake")
	float Duration = 0.4f;

	UPROPERTY(EditAnywhere, Category = "Pharaon|Shake", meta = (ClampMin = "0"))
	float BlendInTime = 0.05f;

	UPROPERTY(EditAnywhere, Category = "Pharaon|Shake", meta = (ClampMin = "0"))
	float BlendOutTime = 0.2f;

private:
	virtual void GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const override;
	virtual void StartShakePatternImpl(const FCameraShakePatternStartParams& Params) override;
	virtual void UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult) override;
	virtual bool IsFinishedImpl() const override;

	float ElapsedTime = 0.0f;
};

/**
 * Sharp, short shake fired on the player ship's OnHullBreached — the ~0.4 s
 * "you just got hit" kick. Ships with sensible defaults; artists retune the CDO
 * or subclass in Blueprint.
 */
UCLASS(Blueprintable)
class BOX3DDEMOS_API UPharaonBreachShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UPharaonBreachShake(const FObjectInitializer& ObjectInitializer);
};

/**
 * Low, continuous sway looped while the player ship is flooding/foundering — the
 * uneasy "she's going down" drift. Infinite duration; the game mode stops it when
 * the flooding clears or the mission ends.
 */
UCLASS(Blueprintable)
class BOX3DDEMOS_API UPharaonFloodSwayShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UPharaonFloodSwayShake(const FObjectInitializer& ObjectInitializer);
};
