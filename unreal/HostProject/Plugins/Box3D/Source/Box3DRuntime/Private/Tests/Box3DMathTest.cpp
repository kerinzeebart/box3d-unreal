// Copyright 2026 kerinzeebart. All Rights Reserved.

// Automation tests for Box3DMath.h — the single UE<->Box3D conversion layer.
//
// Handedness errors are silent (a consistently mirrored world still "works"),
// so beyond round-trips these tests pin the convention absolutely:
//   - KnownValues anchors the position/direction mapping to exact constants
//   - RotationHomomorphism pins the quaternion mapping relative to positions
//   - SpinDirection pins angular velocity relative to the quaternion mapping
//   - DropToRest / GyroscopicPrecession verify end-to-end in-sim behavior
//     observed through the conversions matches physical expectation in UE space

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DMath.h"
#include "Math/RandomStream.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
#include "box3d/math_functions.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

namespace
{
	FQuat RandomQuat(FRandomStream& Rand)
	{
		return FQuat(Rand.GetUnitVector(), Rand.FRandRange(-PI, PI)).GetNormalized();
	}

	// Quaternions are double covers: q and -q are the same rotation.
	double QuatError(const FQuat& A, const FQuat& B)
	{
		const double PlusErr = FMath::Max(
			FMath::Max(FMath::Abs(A.X - B.X), FMath::Abs(A.Y - B.Y)),
			FMath::Max(FMath::Abs(A.Z - B.Z), FMath::Abs(A.W - B.W)));
		const double MinusErr = FMath::Max(
			FMath::Max(FMath::Abs(A.X + B.X), FMath::Abs(A.Y + B.Y)),
			FMath::Max(FMath::Abs(A.Z + B.Z), FMath::Abs(A.W + B.W)));
		return FMath::Min(PlusErr, MinusErr);
	}

	b3WorldId CreateTestWorld(const FVector& UEGravityCmPerS2)
	{
		b3WorldDef Def = b3DefaultWorldDef();
		Def.gravity = Box3DMath::ToB3Vector(UEGravityCmPerS2);
		Def.workerCount = 1; // determinism for tests
		return b3CreateWorld(&Def);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DMathRoundTripTest, "Box3D.Math.RoundTrip", Box3DTestFlags)
bool FBox3DMathRoundTripTest::RunTest(const FString& Parameters)
{
	FRandomStream Rand(20260705);
	for (int32 i = 0; i < 1000; ++i)
	{
		// Positions up to 10 km from origin exercise the double-precision path.
		const FVector UEPos = Rand.GetUnitVector() * Rand.FRandRange(0.0f, 1000000.0f);
		const FQuat UEQuat = RandomQuat(Rand);

		const FVector PosBack = Box3DMath::ToUEPos(Box3DMath::ToB3Pos(UEPos));
		const FQuat QuatBack = Box3DMath::ToUEQuat(Box3DMath::ToB3Quat(UEQuat));

		if (!(PosBack - UEPos).IsNearlyZero(1e-4))
		{
			AddError(FString::Printf(TEXT("Position round-trip error at iter %d: %s vs %s"), i, *UEPos.ToString(), *PosBack.ToString()));
			return false;
		}
		if (QuatError(QuatBack, UEQuat) > 1e-6)
		{
			AddError(FString::Printf(TEXT("Quat round-trip error at iter %d: err=%g"), i, QuatError(QuatBack, UEQuat)));
			return false;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DMathKnownValuesTest, "Box3D.Math.KnownValues", Box3DTestFlags)
bool FBox3DMathKnownValuesTest::RunTest(const FString& Parameters)
{
	// Position: cm -> m with Y mirrored.
	const b3Pos P = Box3DMath::ToB3Pos(FVector(100.0, 200.0, 300.0));
	TestEqual(TEXT("Pos.x"), P.x, 1.0, 1e-12);
	TestEqual(TEXT("Pos.y"), P.y, -2.0, 1e-12);
	TestEqual(TEXT("Pos.z"), P.z, 3.0, 1e-12);

	// Directions: mirrored, unscaled.
	const b3Vec3 DirY = Box3DMath::ToB3Direction(FVector(0, 1, 0));
	TestEqual(TEXT("DirY.y"), DirY.y, -1.0f, 1e-6f);
	const b3Vec3 DirZ = Box3DMath::ToB3Direction(FVector(0, 0, 1));
	TestEqual(TEXT("DirZ.z"), DirZ.z, 1.0f, 1e-6f);

	// Vectors (velocities/offsets): mirrored and scaled.
	const b3Vec3 Vel = Box3DMath::ToB3Vector(FVector(0, 0, -981.0));
	TestEqual(TEXT("Gravity.z"), Vel.z, -9.81f, 1e-4f);
	TestEqual(TEXT("Speed cm/s -> m/s"), Box3DMath::ToB3Speed(1234.5f), 12.345f, 1e-4f);
	TestEqual(TEXT("Speed m/s -> cm/s"), Box3DMath::ToUESpeed(12.345f), 1234.5f, 1e-3f);
	TestEqual(TEXT("Length cm -> m"), Box3DMath::ToB3Length(250.0f), 2.5f, 1e-5f);
	TestEqual(TEXT("Length m -> cm"), Box3DMath::ToUELength(2.5f), 250.0f, 1e-4f);
	const b3Vec3 Extent = Box3DMath::ToB3Extent(FVector(100.0, 200.0, 300.0));
	TestEqual(TEXT("Extent.x is scaled without mirroring"), Extent.x, 1.0f, 1e-5f);
	TestEqual(TEXT("Extent.y is scaled without mirroring"), Extent.y, 2.0f, 1e-5f);
	TestEqual(TEXT("Extent.z is scaled without mirroring"), Extent.z, 3.0f, 1e-5f);
	const b3Vec3 Force = Box3DMath::ToB3Force(FVector(100.0, -200.0, 300.0));
	TestEqual(TEXT("Force.x"), Force.x, 1.0f, 1e-5f);
	TestEqual(TEXT("Force.y mirrors"), Force.y, 2.0f, 1e-5f);
	TestEqual(TEXT("Force.z"), Force.z, 3.0f, 1e-5f);
	const b3Vec3 Torque = Box3DMath::ToB3Torque(FVector(10000.0, 20000.0, 30000.0));
	TestEqual(TEXT("Torque.x mirrors and squares the length scale"), Torque.x, -1.0f, 1e-5f);
	TestEqual(TEXT("Torque.y squares the length scale"), Torque.y, 2.0f, 1e-5f);
	TestEqual(TEXT("Torque.z mirrors and squares the length scale"), Torque.z, -3.0f, 1e-5f);

	// Quaternion: +90 deg UE yaw must take UE +X to UE +Y. Verified through
	// Box3D's own rotate function: b3 result must be the mirror of the UE result.
	const FQuat Yaw90(FVector::UpVector, HALF_PI);
	const FVector UERotated = Yaw90.RotateVector(FVector::ForwardVector); // (0,1,0)
	const b3Vec3 B3Rotated = b3RotateVector(Box3DMath::ToB3Quat(Yaw90), Box3DMath::ToB3Direction(FVector::ForwardVector));
	TestEqual(TEXT("Yaw90.x"), B3Rotated.x, (float)UERotated.X, 1e-5f);
	TestEqual(TEXT("Yaw90.y"), B3Rotated.y, (float)-UERotated.Y, 1e-5f);
	TestEqual(TEXT("Yaw90.z"), B3Rotated.z, (float)UERotated.Z, 1e-5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DMathHomomorphismTest, "Box3D.Math.RotationHomomorphism", Box3DTestFlags)
bool FBox3DMathHomomorphismTest::RunTest(const FString& Parameters)
{
	// For all Q, V: convert(Q rotate V) == convert(Q) rotate convert(V).
	// This pins the quaternion mapping relative to the vector mapping; a wrong
	// conjugation passes round-trip tests but fails here.
	FRandomStream Rand(97531);
	for (int32 i = 0; i < 500; ++i)
	{
		const FQuat Q = RandomQuat(Rand);
		const FVector V = Rand.GetUnitVector();

		const b3Vec3 ViaUE = Box3DMath::ToB3Direction(Q.RotateVector(V));
		const b3Vec3 ViaB3 = b3RotateVector(Box3DMath::ToB3Quat(Q), Box3DMath::ToB3Direction(V));

		if (FMath::Abs(ViaUE.x - ViaB3.x) > 1e-4f || FMath::Abs(ViaUE.y - ViaB3.y) > 1e-4f || FMath::Abs(ViaUE.z - ViaB3.z) > 1e-4f)
		{
			AddError(FString::Printf(TEXT("Homomorphism broken at iter %d: viaUE=(%f %f %f) viaB3=(%f %f %f)"),
				i, ViaUE.x, ViaUE.y, ViaUE.z, ViaB3.x, ViaB3.y, ViaB3.z));
			return false;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DDropToRestTest, "Box3D.Functional.DropToRest", Box3DTestFlags)
bool FBox3DDropToRestTest::RunTest(const FString& Parameters)
{
	// A 100 cm cube dropped from 100 cm with zero restitution must come to rest
	// with its center at half-height (50 cm) above the ground plane.
	const b3WorldId World = CreateTestWorld(FVector(0, 0, -981.0));

	b3BodyDef GroundDef = b3DefaultBodyDef();
	GroundDef.type = b3_staticBody;
	GroundDef.position = Box3DMath::ToB3Pos(FVector(0, 0, -50.0));
	const b3BodyId Ground = b3CreateBody(World, &GroundDef);
	const b3BoxHull GroundHull = b3MakeBoxHull(50.0f, 50.0f, 0.5f); // 100x100x1 m slab, top at z=0
	b3ShapeDef GroundShape = b3DefaultShapeDef();
	b3CreateHullShape(Ground, &GroundShape, &GroundHull.base);

	b3BodyDef BoxDef = b3DefaultBodyDef();
	BoxDef.type = b3_dynamicBody;
	BoxDef.position = Box3DMath::ToB3Pos(FVector(0, 0, 100.0));
	const b3BodyId Box = b3CreateBody(World, &BoxDef);
	const b3BoxHull BoxHull = b3MakeBoxHull(0.5f, 0.5f, 0.5f); // 100 cm cube
	b3ShapeDef BoxShape = b3DefaultShapeDef();
	b3CreateHullShape(Box, &BoxShape, &BoxHull.base);

	for (int32 Step = 0; Step < 240; ++Step)
	{
		b3World_Step(World, 1.0f / 60.0f, 4);
	}

	const FVector Rest = Box3DMath::ToUEPos(b3Body_GetPosition(Box));
	b3DestroyWorld(World);

	TestEqual(TEXT("Rest height (cm)"), Rest.Z, 50.0, 1.0);
	TestEqual(TEXT("Rest X drift (cm)"), Rest.X, 0.0, 0.5);
	TestEqual(TEXT("Rest Y drift (cm)"), Rest.Y, 0.0, 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DSpinDirectionTest, "Box3D.Functional.SpinDirection", Box3DTestFlags)
bool FBox3DSpinDirectionTest::RunTest(const FString& Parameters)
{
	// A body given +90 deg/s yaw (UE convention: +X rotates toward +Y) must,
	// after 1 simulated second, show +90 deg yaw when read back through the
	// conversions. Catches a wrong pseudovector sign in angular velocity.
	const b3WorldId World = CreateTestWorld(FVector::ZeroVector);

	b3BodyDef Def = b3DefaultBodyDef();
	Def.type = b3_dynamicBody;
	const b3BodyId Body = b3CreateBody(World, &Def);
	const b3Sphere Sphere = { { 0, 0, 0 }, 0.5f };
	b3ShapeDef Shape = b3DefaultShapeDef();
	b3CreateSphereShape(Body, &Shape, &Sphere);

	b3Body_SetAngularVelocity(Body, Box3DMath::ToB3AngularVelocity(FVector(0, 0, HALF_PI))); // rad/s
	for (int32 Step = 0; Step < 60; ++Step)
	{
		b3World_Step(World, 1.0f / 60.0f, 4);
	}

	const FQuat FinalRot = Box3DMath::ToUEQuat(b3Body_GetRotation(Body));
	b3DestroyWorld(World);

	const FVector RotatedX = FinalRot.RotateVector(FVector::ForwardVector);
	TestEqual(TEXT("Yawed +X lands on +Y (X)"), RotatedX.X, 0.0, 0.02);
	TestEqual(TEXT("Yawed +X lands on +Y (Y)"), RotatedX.Y, 1.0, 0.02);
	TestEqual(TEXT("Yawed +X lands on +Y (Z)"), RotatedX.Z, 0.0, 0.02);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBox3DGyroPrecessionTest, "Box3D.Functional.GyroscopicPrecession", Box3DTestFlags)
bool FBox3DGyroPrecessionTest::RunTest(const FString& Parameters)
{
	// Spinning top on a ball joint, axis tilted toward UE +X, spin positive
	// along the axis in UE terms. In the right-handed Box3D world this is
	// negative spin along the mirrored axis, whose gravity torque precesses
	// the axis toward -y_b3, i.e. toward +Y in UE. The azimuth of the body
	// center must therefore drift positive. Wrong handedness gives -Y drift:
	// round-trip tests cannot catch this class of error.
	const b3WorldId World = CreateTestWorld(FVector(0, 0, -981.0));

	b3BodyDef AnchorDef = b3DefaultBodyDef();
	AnchorDef.type = b3_staticBody;
	const b3BodyId Anchor = b3CreateBody(World, &AnchorDef);

	// Top: disk-like box whose local +Z is the spin axis; center 30 cm from
	// the pivot along the axis; axis tilted 30 deg from UE +Z toward UE +X.
	const FQuat UETilt(FVector(0, 1, 0), PI / 6.0); // takes +Z toward +X (FQuat is standard axis-angle algebra)
	const FVector UEAxis = UETilt.RotateVector(FVector::UpVector);
	if (!TestTrue(TEXT("Setup: axis tilted toward +X"), UEAxis.X > 0.4 && UEAxis.Z > 0.8))
	{
		b3DestroyWorld(World);
		return false;
	}

	b3BodyDef TopDef = b3DefaultBodyDef();
	TopDef.type = b3_dynamicBody;
	TopDef.position = Box3DMath::ToB3Pos(UEAxis * 30.0);
	TopDef.rotation = Box3DMath::ToB3Quat(UETilt);
	const b3BodyId Top = b3CreateBody(World, &TopDef);
	const b3BoxHull TopHull = b3MakeBoxHull(0.15f, 0.15f, 0.02f);
	b3ShapeDef TopShape = b3DefaultShapeDef();
	b3CreateHullShape(Top, &TopShape, &TopHull.base);

	b3SphericalJointDef JointDef = b3DefaultSphericalJointDef();
	JointDef.base.bodyIdA = Anchor;
	JointDef.base.bodyIdB = Top;
	JointDef.base.localFrameA = b3Transform_identity; // pivot at world origin
	JointDef.base.localFrameB = Box3DMath::ToB3LocalTransform(FTransform(FQuat::Identity, FVector(0, 0, -30.0)));
	b3CreateSphericalJoint(World, &JointDef);

	// Spin fast about the axis: +40 rad/s along the UE axis direction.
	b3Body_SetAngularVelocity(Top, Box3DMath::ToB3AngularVelocity(UEAxis * 40.0));

	double AccumulatedAzimuth = 0.0;
	double PrevAzimuth = FMath::Atan2(0.0, 1.0);
	for (int32 Step = 0; Step < 120; ++Step)
	{
		b3World_Step(World, 1.0f / 60.0f, 4);
		const FVector Center = Box3DMath::ToUEPos(b3Body_GetPosition(Top));
		const double Azimuth = FMath::Atan2(Center.Y, Center.X);
		AccumulatedAzimuth += FMath::FindDeltaAngleRadians(PrevAzimuth, Azimuth);
		PrevAzimuth = Azimuth;
	}
	b3DestroyWorld(World);

	// Expect a clearly positive azimuth drift (toward +Y) over 2 seconds.
	TestTrue(FString::Printf(TEXT("Precession azimuth drift positive (got %f rad)"), AccumulatedAzimuth),
		AccumulatedAzimuth > 0.05);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
