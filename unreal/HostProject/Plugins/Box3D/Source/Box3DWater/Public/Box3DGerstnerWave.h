// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Box3DGerstnerWave.generated.h"

/**
 * One analytic Gerstner (trochoidal) wave component of a water surface.
 *
 * A flat resting ocean at height Z is displaced by summing waves. For a wave
 * with amplitude A, wavelength L, unit direction D = (cos(theta), sin(theta))
 * and steepness Q in [0,1], a surface particle whose rest position is the
 * horizontal point s = (sx, sy) is displaced to:
 *
 *     phase p = k * dot(D, s) - w * t          k = 2*pi / L   (wavenumber)
 *                                              w = sqrt(g * k) (deep-water
 *                                                               dispersion)
 *     horizontal:  s.xy + Q * A * D * cos(p)
 *     vertical  :  Z    +     A     * sin(p)
 *
 * To read the surface height at a fixed world column (x, y) we invert the
 * horizontal displacement with a short fixed-point iteration to recover the
 * source s, then evaluate the vertical sum. Steepness Q therefore sharpens
 * crests / flattens troughs (its physical effect) rather than being inert.
 * All lengths are in UE centimetres; g is UE gravity (~980 cm/s^2); the whole
 * evaluation is a pure function of (x, y, simTime).
 */
USTRUCT(BlueprintType)
struct FBox3DGerstnerWave
{
	GENERATED_BODY()

	/** Peak vertical displacement from the flat surface, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water", meta = (ClampMin = "0"))
	float Amplitude = 20.0f;

	/** Crest-to-crest distance, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water", meta = (ClampMin = "1"))
	float Wavelength = 800.0f;

	/** Travel direction of the wave in the XY plane, degrees (0 = +X, 90 = +Y). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water")
	float DirectionDegrees = 0.0f;

	/** Crest sharpness in [0,1]; 0 = pure sine, 1 = sharp trochoid crests. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Box3D|Water", meta = (ClampMin = "0", ClampMax = "1"))
	float Steepness = 0.5f;
};
