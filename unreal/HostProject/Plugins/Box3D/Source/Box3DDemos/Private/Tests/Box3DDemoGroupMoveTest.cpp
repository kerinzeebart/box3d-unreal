// Copyright 2026 kerinzeebart. All Rights Reserved.

// A demo actor is the transform handle for a large set of independent Box3D
// bodies. Moving that actor in Simulate/PIE must move the whole live scene, not
// only its ISM container. This is deliberately a separate test file so it does
// not overlap the evolving showcase/Physics Lab test work.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBoxStackDemo.h"
#include "Box3DBodyActor.h"
#include "Box3DInstancedBodiesComponent.h"
#include "Box3DMath.h"
#include "Box3DWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

THIRD_PARTY_INCLUDES_START
#include "box3d/box3d.h"
THIRD_PARTY_INCLUDES_END

static constexpr EAutomationTestFlags Box3DDemoGroupMoveTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::CommandletContext |
	EAutomationTestFlags::ProductFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FBox3DDemoGroupMoveTest, "Box3D.Demos.LiveGroupMoveAppliesQueuedEdit", Box3DDemoGroupMoveTestFlags )
bool FBox3DDemoGroupMoveTest::RunTest( const FString& Parameters )
{
	UWorld* World = UWorld::CreateWorld( EWorldType::Game, false, TEXT( "Box3DDemoGroupMoveTest" ) );
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext( EWorldType::Game );
	WorldContext.SetCurrentWorld( World );
	World->InitializeActorsForPlay( FURL() );
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	bool bOk = true;
	{
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		bOk &= TestNotNull( TEXT( "Box3D subsystem exists" ), Subsystem );
		if ( Subsystem )
		{
			const FTransform InitialTransform( FVector( 400.0, -300.0, 0.0 ) );
			ABox3DBoxStackDemo* Demo =
				World->SpawnActorDeferred<ABox3DBoxStackDemo>( ABox3DBoxStackDemo::StaticClass(), InitialTransform );
			Demo->BoxCount = 1;
			Demo->FinishSpawning( InitialTransform );

			const b3BodyId FirstBody = Demo->GetBodyIdAt( 0 );
			bOk &= TestTrue( TEXT( "Demo has a valid first body" ), b3Body_IsValid( FirstBody ) );
			if ( b3Body_IsValid( FirstBody ) )
			{
				// Isolate momentum preservation from floor contact/friction.
				b3Body_SetTransform( FirstBody,
					Box3DMath::ToB3Pos( Box3DMath::ToUEPos( b3Body_GetPosition( FirstBody ) ) + FVector( 0.0, 0.0, 500.0 ) ),
					b3Body_GetRotation( FirstBody ) );
				const FVector PositionBeforeMove = Box3DMath::ToUEPos( b3Body_GetPosition( FirstBody ) );
				const FQuat RotationBeforeMove = Box3DMath::ToUEQuat( b3Body_GetRotation( FirstBody ) );
				const FVector SeedLinearVelocity( 180.0, -75.0, 0.0 );
				const FVector SeedAngularVelocity( 0.4, -0.7, 1.1 );
				b3Body_SetLinearVelocity( FirstBody, Box3DMath::ToB3Velocity( SeedLinearVelocity ) );
				b3Body_SetAngularVelocity( FirstBody, Box3DMath::ToB3AngularVelocity( SeedAngularVelocity ) );

				const FTransform GroupDelta( FRotator( 0.0, 90.0, 0.0 ), FVector( 30000.0, -24000.0, 0.0 ) );
				const FTransform MovedActorTransform = GroupDelta * InitialTransform;
				Demo->SetActorLocationAndRotation( MovedActorTransform.GetLocation(), MovedActorTransform.GetRotation(), false,
											   nullptr, ETeleportType::TeleportPhysics );

				// OnPreStep is intentionally public for force producers. Broadcasting it
				// must not execute a remote/editor mutation: only the subsystem-owned
				// endpoint drain may do that, immediately before a real fixed step.
				Subsystem->OnPreStep.Broadcast( *Subsystem, Subsystem->GetStepCount() );
				bOk &= TestTrue( TEXT( "Group move remains queued until the command endpoint drains" ),
					Box3DMath::ToUEPos( b3Body_GetPosition( FirstBody ) ).Equals( PositionBeforeMove, 0.01 ) );

				Subsystem->Tick( 1.0f / 60.0f );

				const FVector ExpectedPosition = GroupDelta.TransformPosition( PositionBeforeMove );
				const FVector PositionAfterMove = Box3DMath::ToUEPos( b3Body_GetPosition( FirstBody ) );
				bOk &= TestTrue( TEXT( "Moving the demo actor moves the live Box3D body in X/Y" ),
								 FVector2D( PositionAfterMove.X, PositionAfterMove.Y )
									 .Equals( FVector2D( ExpectedPosition.X, ExpectedPosition.Y ), 5.0 ) );

				FQuat ExpectedRotation = GroupDelta.GetRotation() * RotationBeforeMove;
				ExpectedRotation.Normalize();
				const FQuat RotationAfterMove = Box3DMath::ToUEQuat( b3Body_GetRotation( FirstBody ) );
				bOk &= TestTrue( TEXT( "Moving the demo actor rotates the live Box3D body with the group" ),
								 RotationAfterMove.Equals( ExpectedRotation, 0.02 ) );

				const FQuat DeltaRotation = GroupDelta.GetRotation();
				const FVector ExpectedLinearVelocity = DeltaRotation.RotateVector( SeedLinearVelocity ) +
					Box3DMath::ToUEVelocity( b3World_GetGravity( Subsystem->GetBox3DWorldId() ) ) * Subsystem->GetFixedTimeStep();
				bOk &= TestTrue( TEXT( "Group rotation preserves velocity and the real step integrates gravity" ),
					Box3DMath::ToUEVelocity( b3Body_GetLinearVelocity( FirstBody ) ).Equals( ExpectedLinearVelocity, 0.5 ) );
				bOk &= TestTrue( TEXT( "Group rotation preserves and rotates angular velocity" ),
					Box3DMath::ToUEAngularVelocity( b3Body_GetAngularVelocity( FirstBody ) )
						.Equals( DeltaRotation.RotateVector( SeedAngularVelocity ), 0.01 ) );

				// Probe near a known slab corner, far from the single stack body, so
				// the hit cannot be satisfied accidentally by the dynamic shape.
				const FVector FloorCornerBeforeMove = InitialTransform.TransformPosition( FVector( 3500.0, 3500.0, 0.0 ) );
				const FVector MovedFloorProbe = GroupDelta.TransformPosition( FloorCornerBeforeMove );
				const b3RayResult FloorHit = b3World_CastRayClosest( Subsystem->GetBox3DWorldId(),
					Box3DMath::ToB3Pos( MovedFloorProbe + FVector( 0.0, 0.0, 500.0 ) ),
					Box3DMath::ToB3Velocity( FVector( 0.0, 0.0, -1000.0 ) ), b3DefaultQueryFilter() );
				bOk &= TestTrue( TEXT( "Static demo floor is included in the queued group move" ), FloorHit.hit );
				if ( FloorHit.hit )
				{
					const FVector FloorSurface = Box3DMath::ToUEPos( FloorHit.point );
					bOk &= TestTrue( TEXT( "Ray hits the transformed floor corner in X/Y" ),
						FVector2D( FloorSurface.X, FloorSurface.Y ).Equals(
							FVector2D( MovedFloorProbe.X, MovedFloorProbe.Y ), 1.0 ) );
					bOk &= TestEqual( TEXT( "Moved floor top remains at the demo actor Z" ), FloorSurface.Z,
						MovedActorTransform.GetLocation().Z, 1.0 );
				}

				FTransform InstanceTransform;
				Demo->GetBodies()->GetInstanceTransform( 0, InstanceTransform, /*bWorldSpace*/ true );
				bOk &= TestTrue( TEXT( "ISM visual follows the moved live body" ),
								 FVector2D( InstanceTransform.GetLocation().X, InstanceTransform.GetLocation().Y )
									 .Equals( FVector2D( PositionAfterMove.X, PositionAfterMove.Y ), 1.0 ) );

				Demo->SetActorScale3D( FVector( 2.0, 0.5, 1.5 ) );
				bOk &= TestTrue( TEXT( "Unsupported live scale is rejected and restored" ),
					Demo->GetActorScale3D().Equals( FVector::OneVector, KINDA_SMALL_NUMBER ) );
			}

			const FTransform ActorModeInitial( FVector( -5000.0, 7000.0, 0.0 ) );
			ABox3DBoxStackDemo* ActorModeDemo =
				World->SpawnActorDeferred<ABox3DBoxStackDemo>( ABox3DBoxStackDemo::StaticClass(), ActorModeInitial );
			ActorModeDemo->BoxCount = 1;
			ActorModeDemo->bUseActorBodies = true;
			ActorModeDemo->FinishSpawning( ActorModeInitial );
			const b3BodyId ActorModeBody = ActorModeDemo->GetBodyIdAt( 0 );
			bOk &= TestTrue( TEXT( "Actor-body demo creates a valid native body" ), b3Body_IsValid( ActorModeBody ) );
			ABox3DBodyActor* DrivenBodyActor = ActorModeDemo->GetBodyActors().IsValidIndex( 0 )
				? ActorModeDemo->GetBodyActors()[0].Get()
				: nullptr;
			bOk &= TestNotNull( TEXT( "Actor-body demo exposes its driven body actor" ), DrivenBodyActor );
			if ( b3Body_IsValid( ActorModeBody ) )
			{
				b3Body_SetTransform( ActorModeBody,
					Box3DMath::ToB3Pos( Box3DMath::ToUEPos( b3Body_GetPosition( ActorModeBody ) ) + FVector( 0.0, 0.0, 500.0 ) ),
					b3Body_GetRotation( ActorModeBody ) );
				const FVector ActorBodyPositionBefore = Box3DMath::ToUEPos( b3Body_GetPosition( ActorModeBody ) );
				const FQuat ActorBodyRotationBefore = Box3DMath::ToUEQuat( b3Body_GetRotation( ActorModeBody ) );
				const FVector ActorLinearSeed( 90.0, 40.0, 0.0 );
				const FVector ActorAngularSeed( -0.3, 0.5, 0.8 );
				b3Body_SetLinearVelocity( ActorModeBody, Box3DMath::ToB3Velocity( ActorLinearSeed ) );
				b3Body_SetAngularVelocity( ActorModeBody, Box3DMath::ToB3AngularVelocity( ActorAngularSeed ) );

				const FTransform ActorGroupDelta( FRotator( 0.0, -60.0, 0.0 ), FVector( -18000.0, 16000.0, 0.0 ) );
				const FTransform ActorModeMoved = ActorGroupDelta * ActorModeInitial;
				ActorModeDemo->SetActorLocationAndRotation( ActorModeMoved.GetLocation(), ActorModeMoved.GetRotation(), false,
					nullptr, ETeleportType::TeleportPhysics );
				Subsystem->Tick( Subsystem->GetFixedTimeStep() );

				const FVector ActorBodyAfter = Box3DMath::ToUEPos( b3Body_GetPosition( ActorModeBody ) );
				const FVector ActorBodyExpected = ActorGroupDelta.TransformPosition( ActorBodyPositionBefore );
				bOk &= TestTrue( TEXT( "Actor-body mode moves through the queued group edit" ),
					FVector2D( ActorBodyAfter.X, ActorBodyAfter.Y ).Equals(
						FVector2D( ActorBodyExpected.X, ActorBodyExpected.Y ), 3.0 ) );
				FQuat ActorRotationExpected = ActorGroupDelta.GetRotation() * ActorBodyRotationBefore;
				ActorRotationExpected.Normalize();
				bOk &= TestTrue( TEXT( "Actor-body mode rotates through the queued group edit" ),
					Box3DMath::ToUEQuat( b3Body_GetRotation( ActorModeBody ) ).Equals( ActorRotationExpected, 0.02 ) );
				const FVector ActorVelocityExpected = ActorGroupDelta.GetRotation().RotateVector( ActorLinearSeed ) +
					Box3DMath::ToUEVelocity( b3World_GetGravity( Subsystem->GetBox3DWorldId() ) ) * Subsystem->GetFixedTimeStep();
				bOk &= TestTrue( TEXT( "Actor-body mode rotates linear velocity before integration" ),
					Box3DMath::ToUEVelocity( b3Body_GetLinearVelocity( ActorModeBody ) ).Equals( ActorVelocityExpected, 0.5 ) );
				bOk &= TestTrue( TEXT( "Actor-body mode rotates angular velocity" ),
					Box3DMath::ToUEAngularVelocity( b3Body_GetAngularVelocity( ActorModeBody ) )
						.Equals( ActorGroupDelta.GetRotation().RotateVector( ActorAngularSeed ), 0.01 ) );
				bOk &= TestTrue( TEXT( "Body-component render sync does not reset the demo group handle" ),
					ActorModeDemo->GetActorTransform().Equals( ActorModeMoved, 0.01 ) );
				if ( DrivenBodyActor )
				{
					bOk &= TestTrue( TEXT( "Actor-body visual follows the native move-event position" ),
						DrivenBodyActor->GetActorLocation().Equals( ActorBodyAfter, 1.0 ) );
					bOk &= TestTrue( TEXT( "Actor-body visual follows the native move-event rotation" ),
						DrivenBodyActor->GetActorQuat().Equals(
							Box3DMath::ToUEQuat( b3Body_GetRotation( ActorModeBody ) ), 0.02 ) );
				}
			}
		}
	}

	World->EndPlay( EEndPlayReason::Quit );
	GEngine->DestroyWorldContext( World );
	World->DestroyWorld( false );
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FBox3DDemoGroupMoveTeardownTest,
	"Box3D.Demos.LiveGroupMoveTeardownCancelsPendingEdit", Box3DDemoGroupMoveTestFlags )
bool FBox3DDemoGroupMoveTeardownTest::RunTest( const FString& Parameters )
{
	const int32 WorldCountBaseline = b3GetWorldCount();
	UWorld* World = UWorld::CreateWorld( EWorldType::Game, false, TEXT( "Box3DDemoGroupMoveTeardownTest" ) );
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext( EWorldType::Game );
	WorldContext.SetCurrentWorld( World );
	World->InitializeActorsForPlay( FURL() );
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();

	ABox3DBoxStackDemo* Demo = World->SpawnActor<ABox3DBoxStackDemo>();
	Demo->SetActorLocation( FVector( 25000.0, 0.0, 0.0 ), false, nullptr, ETeleportType::TeleportPhysics );
	// Teardown happens before the endpoint's next drain. The pending edit must
	// be cancelled without dereferencing the destroyed actor or native world.
	World->EndPlay( EEndPlayReason::EndPlayInEditor );
	GEngine->DestroyWorldContext( World );
	World->DestroyWorld( false );
	return TestEqual( TEXT( "Teardown before drain returns native world count to baseline" ),
		b3GetWorldCount(), WorldCountBaseline );
}

#endif // WITH_DEV_AUTOMATION_TESTS
