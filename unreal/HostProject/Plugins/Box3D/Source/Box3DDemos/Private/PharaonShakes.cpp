// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonShakes.h"

UPharaonShakePattern::UPharaonShakePattern(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UPharaonShakePattern::GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const
{
	OutInfo.Duration = Duration > 0.0f ? FCameraShakeDuration(Duration) : FCameraShakeDuration::Infinite();
	OutInfo.BlendIn = BlendInTime;
	OutInfo.BlendOut = BlendOutTime;
}

void UPharaonShakePattern::StartShakePatternImpl(const FCameraShakePatternStartParams& /*Params*/)
{
	ElapsedTime = 0.0f;
}

void UPharaonShakePattern::UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult)
{
	ElapsedTime += Params.DeltaTime;

	// Sum of incommensurate sines per axis: a cheap band-limited pseudo-noise that
	// reads as an organic rattle, not a clean tone. Pure function of ElapsedTime.
	const float W = 2.0f * PI * Frequency;
	const float T = ElapsedTime;

	OutResult.Location = FVector(
		LocAmplitude * FMath::Sin(T * W * 1.00f + 0.0f),
		LocAmplitude * FMath::Sin(T * W * 1.37f + 1.7f),
		0.7f * LocAmplitude * FMath::Sin(T * W * 0.83f + 3.1f));

	OutResult.Rotation = FRotator(
		RotAmplitude * FMath::Sin(T * W * 1.11f + 2.2f),  // Pitch
		RotAmplitude * FMath::Sin(T * W * 0.91f + 0.6f),  // Yaw
		RotAmplitude * FMath::Sin(T * W * 1.23f + 4.0f)); // Roll

	// Default flags: additive, local, base class applies dynamic scale + blend.
}

bool UPharaonShakePattern::IsFinishedImpl() const
{
	return Duration > 0.0f && ElapsedTime >= Duration;
}

UPharaonBreachShake::UPharaonBreachShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	UPharaonShakePattern* Pattern =
		ObjectInitializer.CreateDefaultSubobject<UPharaonShakePattern>(this, TEXT("BreachPattern"));
	// Toned down from the first pass (14 cm / 1.3 deg) after playtest feedback:
	// rotational shake on all three axes at that size read as "the camera goes
	// all over the place" on every hit. A camera-system pass will revisit this.
	Pattern->LocAmplitude = 4.0f;
	Pattern->RotAmplitude = 0.3f;
	Pattern->Frequency = 13.0f;
	Pattern->Duration = 0.35f;     // sharp, ~0.35 s
	Pattern->BlendInTime = 0.02f;
	Pattern->BlendOutTime = 0.22f;
	SetRootShakePattern(Pattern);
}

UPharaonFloodSwayShake::UPharaonFloodSwayShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	UPharaonShakePattern* Pattern =
		ObjectInitializer.CreateDefaultSubobject<UPharaonShakePattern>(this, TEXT("SwayPattern"));
	// Kept gentle for the same playtest reason as the breach shake above.
	Pattern->LocAmplitude = 2.0f;
	Pattern->RotAmplitude = 0.2f;
	Pattern->Frequency = 1.1f;
	Pattern->Duration = 0.0f;      // infinite loop; stopped by the game mode
	Pattern->BlendInTime = 0.8f;
	Pattern->BlendOutTime = 1.0f;
	SetRootShakePattern(Pattern);
}
