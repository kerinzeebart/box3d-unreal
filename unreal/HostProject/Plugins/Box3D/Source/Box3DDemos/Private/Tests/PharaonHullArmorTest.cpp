// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "PharaonEnemyShip.h"
#include "PharaonHullArmorComponent.h"

#include <limits>

static constexpr EAutomationTestFlags PharaonHullArmorTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::CommandletContext |
	EAutomationTestFlags::ProductFilter;

namespace
{
int32 CountFace( const TArray<FPharaonArmorPanelDefinition>& Layout, EPharaonArmorFace Face )
{
	int32 Count = 0;
	for ( const FPharaonArmorPanelDefinition& Panel : Layout )
	{
		Count += Panel.Face == Face ? 1 : 0;
	}
	return Count;
}

int32 CountUpper( const TArray<FPharaonArmorPanelDefinition>& Layout, bool bUpper )
{
	int32 Count = 0;
	for ( const FPharaonArmorPanelDefinition& Panel : Layout )
	{
		Count += Panel.bUpper == bUpper ? 1 : 0;
	}
	return Count;
}

UWorld* MakeArmorPlayWorld( const TCHAR* Name )
{
	UWorld* World = UWorld::CreateWorld( EWorldType::Game, false, FName( Name ) );
	FWorldContext& Context = GEngine->CreateNewWorldContext( EWorldType::Game );
	Context.SetCurrentWorld( World );
	World->InitializeActorsForPlay( FURL() );
	World->GetWorldSettings()->NotifyBeginPlay();
	World->GetWorldSettings()->NotifyMatchStarted();
	return World;
}

void TearDownArmorWorld( UWorld* World )
{
	GEngine->DestroyWorldContext( World );
	World->DestroyWorld( false );
}

APharaonEnemyShip* SpawnArmorEnemy( UWorld* World )
{
	const FTransform Transform = FTransform::Identity;
	APharaonEnemyShip* Enemy = World->SpawnActorDeferred<APharaonEnemyShip>( APharaonEnemyShip::StaticClass(), Transform );
	if ( Enemy )
	{
		Enemy->FinishSpawning( Transform );
	}
	return Enemy;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorInitializationTest, "Box3D.Pharaon.HullArmor.Initialization",
								  PharaonHullArmorTestFlags )

bool FPharaonHullArmorInitializationTest::RunTest( const FString& Parameters )
{
	UWorld* World = MakeArmorPlayWorld( TEXT( "PharaonHullArmorInitialization" ) );
	APharaonEnemyShip* Enemy = SpawnArmorEnemy( World );
	if ( !TestNotNull( TEXT( "Enemy" ), Enemy ) )
	{
		TearDownArmorWorld( World );
		return false;
	}

	TestNotNull( TEXT( "Armor component" ), Enemy->HullArmor.Get() );
	if ( Enemy->HullArmor )
	{
		const TArray<FPharaonArmorPanelDefinition> Layout =
			UPharaonHullArmorComponent::BuildPanelLayout( Enemy->KeelHalfExtent );
		TestEqual( TEXT( "Attached armor panels" ), Enemy->HullArmor->GetAttachedPanelCount(), 24 );
		TestEqual( TEXT( "No detached armor" ), Enemy->HullArmor->GetDetachedPanelCount(), 0 );
		for ( int32 Index = 0; Index < 24; ++Index )
		{
			UStaticMeshComponent* Visual = Enemy->HullArmor->GetAttachedVisual( Index );
			TestNotNull( *FString::Printf( TEXT( "Panel %d visual" ), Index ), Visual );
			if ( Visual )
			{
				TestTrue( TEXT( "Attached panel is registered" ), Visual->IsRegistered() );
				TestTrue( TEXT( "Attached panel follows authoritative body" ), Visual->GetAttachParent() == Enemy->Body );
				TestNotNull( TEXT( "Attached panel has a mesh" ), Visual->GetStaticMesh().Get() );
				TestTrue( TEXT( "Attached panel has no collision" ),
						  Visual->GetCollisionEnabled() == ECollisionEnabled::NoCollision );
				TestFalse( TEXT( "Attached panel overlap generation is disabled" ), Visual->GetGenerateOverlapEvents() );
				TestFalse( TEXT( "Attached panel transform is finite" ), Visual->GetRelativeTransform().ContainsNaN() );
				const FVector RelativeScale = Visual->GetRelativeScale3D();
				TestTrue( TEXT( "Attached panel has finite positive scale" ),
						  FMath::IsFinite( RelativeScale.X ) && FMath::IsFinite( RelativeScale.Y ) &&
						  FMath::IsFinite( RelativeScale.Z ) &&
						  RelativeScale.GetMin() > 0.0 );
				if ( Layout.IsValidIndex( Index ) )
				{
					TestTrue( TEXT( "Attached panel uses deterministic relative location" ),
						Visual->GetRelativeLocation().Equals( Layout[Index].LocalTransform.GetLocation() ) );
					TestTrue( TEXT( "Attached panel uses deterministic relative rotation" ),
						Visual->GetRelativeRotation().Equals( Layout[Index].LocalTransform.Rotator() ) );
				}
			}
		}

		if ( Layout.Num() == 24 )
		{
			const int32 UpperIndex = Layout.IndexOfByPredicate(
				[]( const FPharaonArmorPanelDefinition& Panel ) { return Panel.bUpper; } );
			const int32 LowerIndex = Layout.IndexOfByPredicate(
				[]( const FPharaonArmorPanelDefinition& Panel ) { return !Panel.bUpper; } );
			if ( Layout.IsValidIndex( UpperIndex ) && Layout.IsValidIndex( LowerIndex ) )
			{
				const FTransform BodyTransform = Enemy->Body->GetComponentTransform();
				const FVector UpperImpact = BodyTransform.TransformPosition( Layout[UpperIndex].LocalTransform.GetLocation() );
				const FVector LowerImpact = BodyTransform.TransformPosition( Layout[LowerIndex].LocalTransform.GetLocation() );
				TestEqual( TEXT( "Initial upper panel releases on one light hit" ),
					Enemy->HullArmor->ApplyCannonImpact( UpperImpact, FVector( 0.0, -1.0, 0.0 ), 1,
						FVector::ZeroVector, FVector::ZeroVector ), 1 );
				TestEqual( TEXT( "Initial lower panel survives one light hit" ),
					Enemy->HullArmor->ApplyCannonImpact( LowerImpact, FVector( 0.0, -1.0, 0.0 ), 1,
						FVector::ZeroVector, FVector::ZeroVector ), 0 );
				TestTrue( TEXT( "Lower visual remains after its first light hit" ),
					Enemy->HullArmor->GetAttachedVisual( LowerIndex ) &&
					Enemy->HullArmor->GetAttachedVisual( LowerIndex )->IsVisible() );
			}
		}
	}
	TearDownArmorWorld( World );
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorLayoutTest, "Box3D.Pharaon.HullArmor.Layout", PharaonHullArmorTestFlags )

bool FPharaonHullArmorLayoutTest::RunTest( const FString& Parameters )
{
	const TArray<FPharaonArmorPanelDefinition> Layout =
		UPharaonHullArmorComponent::BuildPanelLayout( FVector( 1800.0, 500.0, 300.0 ) );

	TestEqual( TEXT( "Twenty-four panels" ), Layout.Num(), 24 );
	TestEqual( TEXT( "Port count" ), CountFace( Layout, EPharaonArmorFace::Port ), 8 );
	TestEqual( TEXT( "Starboard count" ), CountFace( Layout, EPharaonArmorFace::Starboard ), 8 );
	TestEqual( TEXT( "Bow count" ), CountFace( Layout, EPharaonArmorFace::Bow ), 4 );
	TestEqual( TEXT( "Stern count" ), CountFace( Layout, EPharaonArmorFace::Stern ), 4 );
	TestEqual( TEXT( "Upper count" ), CountUpper( Layout, true ), 12 );
	TestEqual( TEXT( "Lower count" ), CountUpper( Layout, false ), 12 );
	if ( Layout.Num() != 24 )
	{
		return false;
	}
	TestTrue( TEXT( "Port occupies first index range" ),
			  Layout[0].Face == EPharaonArmorFace::Port && Layout[7].Face == EPharaonArmorFace::Port );
	TestTrue( TEXT( "Starboard occupies second index range" ),
			  Layout[8].Face == EPharaonArmorFace::Starboard && Layout[15].Face == EPharaonArmorFace::Starboard );
	TestTrue( TEXT( "Bow occupies third index range" ),
			  Layout[16].Face == EPharaonArmorFace::Bow && Layout[19].Face == EPharaonArmorFace::Bow );
	TestTrue( TEXT( "Stern occupies final index range" ),
			  Layout[20].Face == EPharaonArmorFace::Stern && Layout[23].Face == EPharaonArmorFace::Stern );
	TestTrue( TEXT( "First side panel location" ),
			  Layout[0].LocalTransform.GetLocation().Equals( FVector( -1350.0, -500.0, -150.0 ) ) );
	TestTrue( TEXT( "Side panel uses six-percent gap" ), Layout[0].HalfExtentCm.Equals( FVector( 423.0, 12.0, 141.0 ) ) );
	TestTrue( TEXT( "First bow panel location" ),
			  Layout[16].LocalTransform.GetLocation().Equals( FVector( 1800.0, -250.0, -150.0 ) ) );
	TestTrue( TEXT( "End panel uses six-percent gap" ), Layout[16].HalfExtentCm.Equals( FVector( 12.0, 235.0, 141.0 ) ) );

	for ( int32 Index = 0; Index < Layout.Num(); ++Index )
	{
		TestEqual( TEXT( "Panel index matches stable array order" ), Layout[Index].Index, Index );
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorSelectionTest, "Box3D.Pharaon.HullArmor.Selection", PharaonHullArmorTestFlags )

bool FPharaonHullArmorSelectionTest::RunTest( const FString& Parameters )
{
	const TArray<FPharaonArmorPanelDefinition> Layout =
		UPharaonHullArmorComponent::BuildPanelLayout( FVector( 1800.0, 500.0, 300.0 ) );
	TArray<int32> Health;
	for ( const FPharaonArmorPanelDefinition& Panel : Layout )
	{
		Health.Add( Panel.bUpper ? 1 : 2 );
	}
	if ( Layout.Num() != 24 || Health.Num() != Layout.Num() )
	{
		AddError( TEXT( "Selection fixture requires the complete 24-panel layout" ) );
		return false;
	}

	for ( int32 RequestedCount = 0; RequestedCount <= 2; ++RequestedCount )
	{
		const TArray<int32> Capped = UPharaonHullArmorComponent::SelectNearestPanels(
			Layout, Health, Layout[5].LocalTransform.GetLocation(), RequestedCount );
		TestEqual( *FString::Printf( TEXT( "Selection honors explicit cap %d" ), RequestedCount ),
			Capped.Num(), RequestedCount );
	}

	const TArray<int32> Selected =
		UPharaonHullArmorComponent::SelectNearestPanels( Layout, Health, Layout[5].LocalTransform.GetLocation(), 3 );
	TestEqual( TEXT( "Three selected" ), Selected.Num(), 3 );
	if ( Selected.Num() > 0 )
	{
		TestEqual( TEXT( "Exact nearest first" ), Selected[0], 5 );
	}

	Health[5] = 0;
	const TArray<int32> WithoutReleased =
		UPharaonHullArmorComponent::SelectNearestPanels( Layout, Health, Layout[5].LocalTransform.GetLocation(), 5 );
	TestEqual( TEXT( "Selection clamps to three" ), WithoutReleased.Num(), 3 );
	if ( WithoutReleased.Num() > 0 )
	{
		TestNotEqual( TEXT( "Released panel is filtered" ), WithoutReleased[0], 5 );
	}

	TArray<FPharaonArmorPanelDefinition> TiedLayout;
	TiedLayout.AddDefaulted( 2 );
	TiedLayout[0].Index = 9;
	TiedLayout[0].LocalTransform.SetLocation( FVector( 10.0, 0.0, 0.0 ) );
	TiedLayout[1].Index = 3;
	TiedLayout[1].LocalTransform.SetLocation( FVector( -10.0, 0.0, 0.0 ) );
	const TArray<int32> TiedSelection =
		UPharaonHullArmorComponent::SelectNearestPanels( TiedLayout, { 1, 1 }, FVector::ZeroVector, 2 );
	if ( TestEqual( TEXT( "Tie fixture returns two panels" ), TiedSelection.Num(), 2 ) )
	{
		TestEqual( TEXT( "Equal distance sorts by panel index" ), TiedSelection[0], 1 );
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorDurabilityTest, "Box3D.Pharaon.HullArmor.Durability",
								  PharaonHullArmorTestFlags )

bool FPharaonHullArmorDurabilityTest::RunTest( const FString& Parameters )
{
	TestEqual( TEXT( "Light tier damage" ), UPharaonHullArmorComponent::GetDamageForTier( 1 ), 1 );
	TestEqual( TEXT( "Medium tier damage" ), UPharaonHullArmorComponent::GetDamageForTier( 2 ), 1 );
	TestEqual( TEXT( "Heavy tier damage" ), UPharaonHullArmorComponent::GetDamageForTier( 3 ), 2 );

	int32 UpperHealth = 1;
	TestTrue( TEXT( "Upper releases on light hit" ), UPharaonHullArmorComponent::ApplyPanelDamage( UpperHealth, 1 ) );
	int32 LowerHealth = 2;
	TestFalse( TEXT( "Lower loosens on first light hit" ), UPharaonHullArmorComponent::ApplyPanelDamage( LowerHealth, 1 ) );
	TestEqual( TEXT( "Lower has one health" ), LowerHealth, 1 );
	TestTrue( TEXT( "Lower releases on second light hit" ), UPharaonHullArmorComponent::ApplyPanelDamage( LowerHealth, 1 ) );
	LowerHealth = 2;
	TestTrue( TEXT( "Heavy hit releases lower immediately" ), UPharaonHullArmorComponent::ApplyPanelDamage( LowerHealth, 2 ) );
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorBoundsGuardTest, "Box3D.Pharaon.HullArmor.BoundsGuard",
								  PharaonHullArmorTestFlags )

bool FPharaonHullArmorBoundsGuardTest::RunTest( const FString& Parameters )
{
	TestTrue( TEXT( "Finite positive bounds are accepted" ),
			  UPharaonHullArmorComponent::HasFinitePositiveBounds( FVector( 50.0, 25.0, 10.0 ) ) );
	TestFalse( TEXT( "Zero bounds axis is rejected" ),
			   UPharaonHullArmorComponent::HasFinitePositiveBounds( FVector( 50.0, 0.0, 10.0 ) ) );
	TestFalse( TEXT( "Non-finite bounds axis is rejected" ), UPharaonHullArmorComponent::HasFinitePositiveBounds( FVector(
																 50.0, std::numeric_limits<double>::infinity(), 10.0 ) ) );
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorDetachmentTest, "Box3D.Pharaon.HullArmor.Detachment",
								  PharaonHullArmorTestFlags )

bool FPharaonHullArmorDetachmentTest::RunTest( const FString& Parameters )
{
	UWorld* World = MakeArmorPlayWorld( TEXT( "PharaonHullArmorDetachment" ) );
	APharaonEnemyShip* Enemy = SpawnArmorEnemy( World );
	if ( !TestNotNull( TEXT( "Enemy" ), Enemy ) || !TestNotNull( TEXT( "Armor" ), Enemy->HullArmor.Get() ) )
	{
		TearDownArmorWorld( World );
		return false;
	}

	UPharaonHullArmorComponent* Armor = Enemy->HullArmor;
	const TArray<FPharaonArmorPanelDefinition> Layout = UPharaonHullArmorComponent::BuildPanelLayout( Enemy->KeelHalfExtent );
	const FVector LocalUpperImpact = Layout[1].LocalTransform.GetLocation();
	const int32 Upper = Armor->FindNearestPanel( LocalUpperImpact, true );
	const FVector WorldUpperImpact = Enemy->Body->GetComponentTransform().TransformPosition( LocalUpperImpact );
	const int32 Before = Armor->GetAttachedPanelCount();
	const int32 Released = Armor->ApplyCannonImpact( WorldUpperImpact, FVector( 0.0, -1.0, 0.0 ), 1,
													 FVector( 0.0, 2500.0, 200.0 ), FVector( 300.0, 0.0, 0.0 ) );
	TestEqual( TEXT( "Light upper hit releases one" ), Released, 1 );
	TestEqual( TEXT( "One attached visual removed" ), Armor->GetAttachedPanelCount(), Before - 1 );
	ABox3DBodyActor* UpperFragment = Armor->GetDetachedPanelActor( Upper );
	TestNotNull( TEXT( "Detached actor" ), UpperFragment );
	TestTrue( TEXT( "Detached actor has valid Box3D body" ), UpperFragment && UpperFragment->GetBodyComponent()->HasValidBody() );
	UBox3DBoxShapeComponent* UpperShape =
		UpperFragment ? UpperFragment->FindComponentByClass<UBox3DBoxShapeComponent>() : nullptr;
	TestTrue( TEXT( "Detached shape uses authored panel extents" ),
			  UpperShape && UpperShape->HalfExtent.Equals( Layout[Upper].HalfExtentCm ) );
	TestTrue( TEXT( "Detached shape uses wood density and friction" ), UpperShape && FMath::IsNearlyEqual( UpperShape->Density, 520.0f ) &&
				  FMath::IsNearlyEqual( UpperShape->Friction, 0.45f ) );
	UBox3DBuoyancyComponent* UpperBuoyancy =
		UpperFragment ? UpperFragment->FindComponentByClass<UBox3DBuoyancyComponent>() : nullptr;
	TestTrue( TEXT( "Detached panel has configured buoyancy" ),
			  UpperBuoyancy && UpperBuoyancy->AutoSampleGrid == FIntPoint( 2, 2 ) &&
				  FMath::IsNearlyEqual( UpperBuoyancy->FluidDensity, 1025.0f ) );
	TestTrue( TEXT( "Detached panel uses water-body drag policy" ), UpperBuoyancy &&
				  UpperBuoyancy->SurfaceMode == EBox3DWaterSurfaceMode::WaterBody &&
				  FMath::IsNearlyEqual( UpperBuoyancy->WaterBodyWaveAmplitudeScale, 80.0f / 508.125f ) &&
				  FMath::IsNearlyEqual( UpperBuoyancy->LinearDragCoefficient, 4500.0f ) &&
				  FMath::IsNearlyEqual( UpperBuoyancy->AngularDragCoefficient, 3000.0f ) );
	TestTrue( TEXT( "Initial yaw is bounded" ),
			  FMath::Abs( UPharaonHullArmorComponent::ComputeInitialAngularVelocity( Upper ).Z ) <= 0.18 );
	FPharaonArmorImpact HeavyLaunch;
	HeavyLaunch.WorldImpact = FVector::ZeroVector;
	HeavyLaunch.ImpactNormal = FVector( 0.0, -1.0, 0.0 );
	HeavyLaunch.ProjectileVelocityCmS = FVector( 10000.0, 0.0, 0.0 );
	HeavyLaunch.Tier = 3;
	TestTrue( TEXT( "Projectile carry and tier kick follow launch contract" ),
			  UPharaonHullArmorComponent::ComputeLaunchVelocity( HeavyLaunch, FVector( 0.0, -1.0, 0.0 ) )
				  .Equals( FVector( 2200.0, -340.0, 240.0 ) ) );

	const FVector LocalLowerImpact = Layout[0].LocalTransform.GetLocation();
	const int32 Lower = Armor->FindNearestPanel( LocalLowerImpact, false );
	const FVector WorldLowerImpact = Enemy->Body->GetComponentTransform().TransformPosition( LocalLowerImpact );
	TestEqual( TEXT( "First lower light hit releases none" ),
			   Armor->ApplyCannonImpact( WorldLowerImpact, FVector( 0.0, -1.0, 0.0 ), 1, FVector( 0.0, 2500.0, 200.0 ),
										 FVector::ZeroVector ),
			   0 );
	UStaticMeshComponent* LowerVisual = Armor->GetAttachedVisual( Lower );
	TestTrue( TEXT( "Lower visual remains visible" ), LowerVisual && LowerVisual->IsVisible() );
	TestEqual( TEXT( "Second lower hit releases one" ),
			   Armor->ApplyCannonImpact( WorldLowerImpact, FVector( 0.0, -1.0, 0.0 ), 1, FVector( 0.0, 2500.0, 200.0 ),
										 FVector::ZeroVector ),
			   1 );
	TestNotNull( TEXT( "Lower detached actor" ), Armor->GetDetachedPanelActor( Lower ) );

	TearDownArmorWorld( World );
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorCanonicalOutwardTest, "Box3D.Pharaon.HullArmor.CanonicalOutward",
	PharaonHullArmorTestFlags )

bool FPharaonHullArmorCanonicalOutwardTest::RunTest( const FString& Parameters )
{
	UWorld* World = MakeArmorPlayWorld( TEXT( "PharaonHullArmorCanonicalOutward" ) );
	APharaonEnemyShip* Enemy = SpawnArmorEnemy( World );
	if ( !TestNotNull( TEXT( "Enemy" ), Enemy ) || !TestNotNull( TEXT( "Armor" ), Enemy->HullArmor.Get() ) )
	{
		TearDownArmorWorld( World );
		return false;
	}

	Enemy->SetActorRotation( FRotator( 8.0, 37.0, -4.0 ) );
	UPharaonHullArmorComponent* Armor = Enemy->HullArmor;
	const TArray<FPharaonArmorPanelDefinition> Layout = UPharaonHullArmorComponent::BuildPanelLayout( Enemy->KeelHalfExtent );
	const int32 RepresentativeIndices[] = { 1, 9, 17, 21 };
	for ( const int32 RepresentativeIndex : RepresentativeIndices )
	{
		const EPharaonArmorFace Face = Layout[RepresentativeIndex].Face;
		const FTransform BodyPose = Enemy->Body->GetCurrentFixedStepTransform();
		const FVector CanonicalOutward = UPharaonHullArmorComponent::ComputeWorldOutward( Face, BodyPose );
		const FVector TangentOffset = Face == EPharaonArmorFace::Port || Face == EPharaonArmorFace::Starboard
			? FVector( 110.0, 0.0, 45.0 )
			: FVector( 0.0, 70.0, 45.0 );
		const FVector OffCenterLocalImpact = Layout[RepresentativeIndex].LocalTransform.GetLocation() + TangentOffset;
		const FVector WorldImpact = BodyPose.TransformPosition( OffCenterLocalImpact );

		TSet<int32> PreviouslyDetached;
		for ( int32 Index = 0; Index < Layout.Num(); ++Index )
		{
			if ( Armor->GetDetachedPanelActor( Index ) )
			{
				PreviouslyDetached.Add( Index );
			}
		}
		TestEqual( TEXT( "Heavy off-center hit releases three adjacent panels" ),
			Armor->ApplyCannonImpact( WorldImpact, -CanonicalOutward, 3, FVector::ZeroVector, FVector::ZeroVector ), 3 );

		int32 NewFragments = 0;
		for ( int32 Index = 0; Index < Layout.Num(); ++Index )
		{
			ABox3DBodyActor* Fragment = Armor->GetDetachedPanelActor( Index );
			if ( !Fragment || PreviouslyDetached.Contains( Index ) )
			{
				continue;
			}
			++NewFragments;
			const FVector PanelOutward = UPharaonHullArmorComponent::ComputeWorldOutward( Layout[Index].Face, BodyPose );
			TestTrue( *FString::Printf( TEXT( "Face %d panel %d separates outward" ), int32( Face ), Index ),
				FVector::DotProduct( Fragment->GetBodyComponent()->GetLinearVelocity(), PanelOutward ) > 100.0 );
		}
		TestEqual( TEXT( "All three newly selected panels have actors" ), NewFragments, 3 );
	}

	TearDownArmorWorld( World );
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorFramePacingTest, "Box3D.Pharaon.HullArmor.FramePacing",
	PharaonHullArmorTestFlags )

bool FPharaonHullArmorFramePacingTest::RunTest( const FString& Parameters )
{
	struct FScenarioResult
	{
		int32 ReleasedIndex = INDEX_NONE;
		int32 ActiveFragments = INDEX_NONE;
		int32 DetachedPanels = INDEX_NONE;
	};
	const auto RunScenario = [this]( const TCHAR* WorldName, bool bBatchSteps )
	{
		FScenarioResult Result;
		UWorld* World = MakeArmorPlayWorld( WorldName );
		APharaonEnemyShip* Enemy = SpawnArmorEnemy( World );
		UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
		if ( !Enemy || !Enemy->HullArmor || !Subsystem )
		{
			TearDownArmorWorld( World );
			return Result;
		}

		UPharaonHullArmorComponent* Armor = Enemy->HullArmor;
		const TArray<FPharaonArmorPanelDefinition> Layout =
			UPharaonHullArmorComponent::BuildPanelLayout( Enemy->KeelHalfExtent );
		Armor->MaxFragmentLifetimeSeconds = Subsystem->GetFixedTimeStep() * 2.5f;
		Enemy->Body->SetAngularVelocity( FVector( 0.0, 0.0, 8.0 ) );
		int32 PostStepCount = 0;
		FDelegateHandle Handle = Subsystem->OnPostStep.AddLambda(
			[&]( UBox3DWorldSubsystem&, int64 )
			{
				++PostStepCount;
				if ( PostStepCount != 3 )
				{
					return;
				}
				const FTransform BodyPose = Enemy->Body->GetCurrentFixedStepTransform();
				const FVector BoundaryImpactLocal( 10.0, -Enemy->KeelHalfExtent.Y, 0.5 * Enemy->KeelHalfExtent.Z );
				const FVector WorldImpact = BodyPose.TransformPosition( BoundaryImpactLocal );
				const FVector Outward = UPharaonHullArmorComponent::ComputeWorldOutward( EPharaonArmorFace::Port, BodyPose );
				Armor->ApplyCannonImpact( WorldImpact, -Outward, 1, FVector::ZeroVector, FVector::ZeroVector );
				for ( int32 Index = 0; Index < Layout.Num(); ++Index )
				{
					if ( Armor->GetDetachedPanelActor( Index ) )
					{
						Result.ReleasedIndex = Index;
						break;
					}
				}
			} );

		const float FixedStep = Subsystem->GetFixedTimeStep();
		if ( bBatchSteps )
		{
			Subsystem->Tick( FixedStep * 6.01f );
		}
		else
		{
			for ( int32 Step = 0; Step < 6; ++Step )
			{
				Subsystem->Tick( FixedStep * 1.01f );
			}
		}
		Subsystem->OnPostStep.Remove( Handle );
		Result.ActiveFragments = Armor->GetActiveFragmentCount();
		Result.DetachedPanels = Armor->GetDetachedPanelCount();
		TearDownArmorWorld( World );
		return Result;
	};

	const FScenarioResult Sequential = RunScenario( TEXT( "PharaonArmorPacingSequential" ), false );
	const FScenarioResult Batched = RunScenario( TEXT( "PharaonArmorPacingBatched" ), true );
	TestTrue( TEXT( "Sequential scenario released a panel" ), Sequential.ReleasedIndex != INDEX_NONE );
	TestEqual( TEXT( "Selection is independent of frame pacing" ), Batched.ReleasedIndex, Sequential.ReleasedIndex );
	TestEqual( TEXT( "Sequential fragment reclaimed on fixed clock" ), Sequential.ActiveFragments, 0 );
	TestEqual( TEXT( "Batched fragment reclaimed on fixed clock" ), Batched.ActiveFragments, Sequential.ActiveFragments );
	TestEqual( TEXT( "Detached state is permanent in both pacing modes" ), Batched.DetachedPanels, Sequential.DetachedPanels );
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorRollbackTest, "Box3D.Pharaon.HullArmor.Rollback", PharaonHullArmorTestFlags )

bool FPharaonHullArmorRollbackTest::RunTest( const FString& Parameters )
{
	UWorld* World = MakeArmorPlayWorld( TEXT( "PharaonHullArmorRollback" ) );
	APharaonEnemyShip* Enemy = SpawnArmorEnemy( World );
	if ( !TestNotNull( TEXT( "Enemy" ), Enemy ) || !TestNotNull( TEXT( "Armor" ), Enemy->HullArmor.Get() ) )
	{
		TearDownArmorWorld( World );
		return false;
	}

	UPharaonHullArmorComponent* Armor = Enemy->HullArmor;
	const TArray<FPharaonArmorPanelDefinition> Layout = UPharaonHullArmorComponent::BuildPanelLayout( Enemy->KeelHalfExtent );
	const FVector LocalImpact = Layout[1].LocalTransform.GetLocation();
	const int32 PanelIndex = Armor->FindNearestPanel( LocalImpact, true );
	UStaticMeshComponent* Visual = Armor->GetAttachedVisual( PanelIndex );
	UStaticMesh* SavedMesh = Visual ? Visual->GetStaticMesh() : nullptr;
	const FVector WorldImpact = Enemy->Body->GetComponentTransform().TransformPosition( LocalImpact );
	if ( Visual )
	{
		Visual->SetStaticMesh( nullptr );
	}
	TestEqual( TEXT( "Activation failure releases no panel" ),
			   Armor->ApplyCannonImpact( WorldImpact, FVector( 0.0, -1.0, 0.0 ), 1, FVector::ZeroVector, FVector::ZeroVector ),
			   0 );
	TestTrue( TEXT( "Failed panel remains attached and visible" ),
			  Armor->GetAttachedVisual( PanelIndex ) && Armor->GetAttachedVisual( PanelIndex )->IsVisible() );
	if ( Visual )
	{
		Visual->SetStaticMesh( SavedMesh );
	}
	TestEqual( TEXT( "Retry succeeds because durability rolled back" ),
			   Armor->ApplyCannonImpact( WorldImpact, FVector( 0.0, -1.0, 0.0 ), 1, FVector::ZeroVector, FVector::ZeroVector ),
			   1 );

	TearDownArmorWorld( World );
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST( FPharaonHullArmorLifecycleTest, "Box3D.Pharaon.HullArmor.Lifecycle", PharaonHullArmorTestFlags )

bool FPharaonHullArmorLifecycleTest::RunTest( const FString& Parameters )
{
	TestEqual( TEXT( "Dry panel has full displacement" ),
			   UPharaonHullArmorComponent::EvaluateWaterloggedBuoyancyScale( -1.0, 20.0, 3.0f, 18.0f, 0.15f ), 1.0f );
	const float Delayed = UPharaonHullArmorComponent::EvaluateWaterloggedBuoyancyScale( 10.0, 13.0, 3.0f, 18.0f, 0.15f );
	const float Mid = UPharaonHullArmorComponent::EvaluateWaterloggedBuoyancyScale( 10.0, 22.0, 3.0f, 18.0f, 0.15f );
	const float Foundered = UPharaonHullArmorComponent::EvaluateWaterloggedBuoyancyScale( 10.0, 40.0, 3.0f, 18.0f, 0.15f );
	TestTrue( TEXT( "Waterlogging is monotonic" ), Delayed >= Mid && Mid >= Foundered );
	TestEqual( TEXT( "Waterlogging reaches foundered scale" ), Foundered, 0.15f );

	UWorld* World = MakeArmorPlayWorld( TEXT( "PharaonHullArmorLifecycle" ) );
	APharaonEnemyShip* Enemy = SpawnArmorEnemy( World );
	UBox3DWorldSubsystem* Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	if ( !TestNotNull( TEXT( "Enemy" ), Enemy ) || !TestNotNull( TEXT( "Subsystem" ), Subsystem ) ||
		 !TestNotNull( TEXT( "Armor" ), Enemy ? Enemy->HullArmor.Get() : nullptr ) )
	{
		TearDownArmorWorld( World );
		return false;
	}

	UPharaonHullArmorComponent* Armor = Enemy->HullArmor;
	const TArray<FPharaonArmorPanelDefinition> Layout = UPharaonHullArmorComponent::BuildPanelLayout( Enemy->KeelHalfExtent );
	const FVector LocalImpact = Layout[1].LocalTransform.GetLocation();
	const int32 PanelIndex = Armor->FindNearestPanel( LocalImpact, true );
	const FVector WorldImpact = Enemy->Body->GetComponentTransform().TransformPosition( LocalImpact );
	TestEqual( TEXT( "Panel detaches for lifecycle test" ),
			   Armor->ApplyCannonImpact( WorldImpact, FVector( 0.0, -1.0, 0.0 ), 1, FVector::ZeroVector, FVector::ZeroVector ),
			   1 );
	TestNotNull( TEXT( "Fragment starts active" ), Armor->GetDetachedPanelActor( PanelIndex ) );
	TestEqual( TEXT( "One active fragment" ), Armor->GetActiveFragmentCount(), 1 );

	for ( int32 Step = 0; Step < 2401; ++Step )
	{
		Subsystem->Tick( 1.0f / 60.0f );
	}
	TestNull( TEXT( "Fragment actor is reclaimed after forty seconds" ), Armor->GetDetachedPanelActor( PanelIndex ) );
	TestEqual( TEXT( "No active fragment after cleanup" ), Armor->GetActiveFragmentCount(), 0 );
	TestEqual( TEXT( "Panel remains permanently detached" ), Armor->GetDetachedPanelCount(), 1 );
	TestNull( TEXT( "Attached visual does not reappear" ), Armor->GetAttachedVisual( PanelIndex ) );

	TearDownArmorWorld( World );
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
