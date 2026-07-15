// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

// The ONLY place UE <-> Box3D unit and handedness conversion lives.
// Never convert coordinates anywhere else (see PLAN.md risk table).
//
// UE:    centimeters, Z-up, left-handed,  FVector/FQuat are double
// Box3D: meters,      Z-up (by choice),   right-handed, b3Pos double / rest float
//
// The mapping mirrors the Y axis (reflection M = diag(1,-1,1) across the XZ
// plane, applied as M * x for points and M * R * M for rotations):
//   point/vector:  b3 = ( X*s, -Y*s,  Z*s )        s = 0.01 (cm -> m)
//   direction:     b3 = ( X,   -Y,    Z )           unscaled
//   quaternion:    b3 = (-qX,   qY,  -qZ,  qW )     axis mirrored via -M
//   angular vel:   b3 = (-wX,   wY,  -wZ )          pseudovector, rad/s both sides
// The same formulas apply in both directions (M is its own inverse).

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/math_functions.h"
THIRD_PARTY_INCLUDES_END

namespace Box3DMath
{
	inline constexpr double UEToMeters = 0.01;
	inline constexpr double MetersToUE = 100.0;

	// --- Scalar lengths (cm <-> m; magnitudes carry no handedness) ---

	FORCEINLINE float ToB3Length(float UECentimeters)
	{
		return float(UECentimeters * UEToMeters);
	}

	/** Double-precision scalar path for gameplay calculations that do not enter
	 * Box3D directly (for example, hydrodynamics). */
	FORCEINLINE double ToB3Length(double UECentimeters)
	{
		return UECentimeters * UEToMeters;
	}

	FORCEINLINE float ToUELength(float B3Meters)
	{
		return float(B3Meters * MetersToUE);
	}

	/** Unsigned half-extents/size. Unlike a polar vector, an extent is not
	 * mirrored on Y: it is a magnitude along each local axis. */
	FORCEINLINE b3Vec3 ToB3Extent(const FVector& UE)
	{
		return { ToB3Length(float(UE.X)), ToB3Length(float(UE.Y)), ToB3Length(float(UE.Z)) };
	}

	FORCEINLINE FVector ToUEExtent(const b3Vec3& B3)
	{
		return FVector(ToUELength(B3.x), ToUELength(B3.y), ToUELength(B3.z));
	}

	// --- Points (world positions; double precision on both sides) ---

	FORCEINLINE b3Pos ToB3Pos(const FVector& UE)
	{
		return { UE.X * UEToMeters, -UE.Y * UEToMeters, UE.Z * UEToMeters };
	}

	FORCEINLINE FVector ToUEPos(const b3Pos& B3)
	{
		return FVector(B3.x * MetersToUE, -B3.y * MetersToUE, B3.z * MetersToUE);
	}

	// --- Polar vectors with length units (velocities, offsets, gravity) ---

	FORCEINLINE b3Vec3 ToB3Vector(const FVector& UE)
	{
		return { float(UE.X * UEToMeters), float(-UE.Y * UEToMeters), float(UE.Z * UEToMeters) };
	}

	FORCEINLINE FVector ToUEVector(const b3Vec3& B3)
	{
		return FVector(B3.x * MetersToUE, -B3.y * MetersToUE, B3.z * MetersToUE);
	}

	// --- Scalar speeds (cm/s <-> m/s; magnitudes carry no handedness) ---

	FORCEINLINE float ToB3Speed(float UECentimetersPerSecond)
	{
		return float(UECentimetersPerSecond * UEToMeters);
	}

	FORCEINLINE float ToUESpeed(float B3MetersPerSecond)
	{
		return float(B3MetersPerSecond * MetersToUE);
	}

	// --- Semantic polar vectors (mass remains kg; each has one length factor) ---

	FORCEINLINE b3Vec3 ToB3Velocity(const FVector& UE)
	{
		return ToB3Vector(UE);
	}

	FORCEINLINE FVector ToUEVelocity(const b3Vec3& B3)
	{
		return ToUEVector(B3);
	}

	FORCEINLINE b3Vec3 ToB3Force(const FVector& UE)
	{
		return ToB3Vector(UE);
	}

	FORCEINLINE FVector ToUEForce(const b3Vec3& B3)
	{
		return ToUEVector(B3);
	}

	FORCEINLINE b3Vec3 ToB3LinearImpulse(const FVector& UE)
	{
		return ToB3Vector(UE);
	}

	FORCEINLINE FVector ToUELinearImpulse(const b3Vec3& B3)
	{
		return ToUEVector(B3);
	}

	/** Scalar acceleration changes only by the cm-to-m length factor. */
	FORCEINLINE float ToB3Acceleration(float UECentimetersPerSecondSquared)
	{
		return ToB3Length(UECentimetersPerSecondSquared);
	}

	FORCEINLINE double ToB3Acceleration(double UECentimetersPerSecondSquared)
	{
		return ToB3Length(UECentimetersPerSecondSquared);
	}

	// --- Unitless directions ---

	FORCEINLINE b3Vec3 ToB3Direction(const FVector& UE)
	{
		return { float(UE.X), float(-UE.Y), float(UE.Z) };
	}

	FORCEINLINE FVector ToUEDirection(const b3Vec3& B3)
	{
		return FVector(B3.x, -B3.y, B3.z);
	}

	// --- Rotations (M * R * M conjugation mirrors the axis: -M * axis) ---

	FORCEINLINE b3Quat ToB3Quat(const FQuat& UE)
	{
		return { { float(-UE.X), float(UE.Y), float(-UE.Z) }, float(UE.W) };
	}

	FORCEINLINE FQuat ToUEQuat(const b3Quat& B3)
	{
		return FQuat(-B3.v.x, B3.v.y, -B3.v.z, B3.s);
	}

	// --- Angular velocity / torque axes (pseudovectors; rad/s, no unit scale) ---

	FORCEINLINE b3Vec3 ToB3AngularVelocity(const FVector& UE)
	{
		return { float(-UE.X), float(UE.Y), float(-UE.Z) };
	}

	FORCEINLINE FVector ToUEAngularVelocity(const b3Vec3& B3)
	{
		return FVector(-B3.x, B3.y, -B3.z);
	}

	// --- Torque / angular impulse (moment of a length-scaled vector) ---
	// Torque = r x F and angular impulse = r x p each carry TWO length factors,
	// so they scale by UEToMeters^2 (not once like a velocity); and being axial
	// vectors they mirror like angular velocity (-X, Y, -Z). Torque (N*m) and
	// angular impulse (N*m*s) share this spatial transform -- only the units
	// differ. Derivation: L_b3 = (s*M*r) x (s*M*F) = -s^2 * M * (r x F), and
	// -M = (-X, Y, -Z). Using ToB3AngularVelocity here (no s^2) would be wrong
	// by 1e4 -- a silent scale bug, hence the dedicated functions + eval test.
	inline constexpr double UEToMetersSq = UEToMeters * UEToMeters; // 1e-4
	inline constexpr double MetersToUESq = MetersToUE * MetersToUE; // 1e4

	FORCEINLINE b3Vec3 ToB3AngularImpulse(const FVector& UE)
	{
		return { float(-UE.X * UEToMetersSq), float(UE.Y * UEToMetersSq), float(-UE.Z * UEToMetersSq) };
	}

	FORCEINLINE FVector ToUEAngularImpulse(const b3Vec3& B3)
	{
		return FVector(-B3.x * MetersToUESq, B3.y * MetersToUESq, -B3.z * MetersToUESq);
	}

	FORCEINLINE b3Vec3 ToB3Torque(const FVector& UE)
	{
		return ToB3AngularImpulse(UE);
	}

	FORCEINLINE FVector ToUETorque(const b3Vec3& B3)
	{
		return ToUEAngularImpulse(B3);
	}

	// --- Transforms ---

	/** World transform: double-precision translation (Large World Coordinates on both sides). */
	FORCEINLINE b3WorldTransform ToB3Transform(const FTransform& UE)
	{
		return { ToB3Pos(UE.GetLocation()), ToB3Quat(UE.GetRotation()) };
	}

	FORCEINLINE FTransform ToUETransform(const b3WorldTransform& B3)
	{
		return FTransform(ToUEQuat(B3.q), ToUEPos(B3.p));
	}

	/** Local-space transform (joint frames, shape offsets): float translation. */
	FORCEINLINE b3Transform ToB3LocalTransform(const FTransform& UE)
	{
		return { ToB3Vector(UE.GetLocation()), ToB3Quat(UE.GetRotation()) };
	}

	FORCEINLINE FTransform ToUELocalTransform(const b3Transform& B3)
	{
		return FTransform(ToUEQuat(B3.q), ToUEVector(B3.p));
	}
}
