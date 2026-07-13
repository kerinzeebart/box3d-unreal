// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonHullArmorComponent.h"

#include "Box3DBodyActor.h"
#include "Box3DBodyComponent.h"
#include "Box3DBoxShapeComponent.h"
#include "Box3DBuoyancyComponent.h"
#include "Box3DWorldSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "PharaonEnemyShip.h"
#include "PharaonHullFragmentPoolComponent.h"

namespace
{
constexpr double PanelFill = 0.94;
constexpr double PanelThicknessCm = 12.0;
constexpr float WoodDensityKgM3 = 520.0f;

FVector GetPanelOutward( EPharaonArmorFace Face )
{
	switch ( Face )
	{
		case EPharaonArmorFace::Port:
			return FVector( 0.0, -1.0, 0.0 );
		case EPharaonArmorFace::Starboard:
			return FVector( 0.0, 1.0, 0.0 );
		case EPharaonArmorFace::Bow:
			return FVector( 1.0, 0.0, 0.0 );
		case EPharaonArmorFace::Stern:
			return FVector( -1.0, 0.0, 0.0 );
		default:
			return FVector::UpVector;
	}
}

void AddPanel( TArray<FPharaonArmorPanelDefinition>& Layout, EPharaonArmorFace Face, bool bUpper, const FVector& Location,
			   const FVector& HalfExtentCm )
{
	FPharaonArmorPanelDefinition& Panel = Layout.AddDefaulted_GetRef();
	Panel.Index = Layout.Num() - 1;
	Panel.Face = Face;
	Panel.bUpper = bUpper;
	Panel.LocalTransform.SetLocation( Location );
	Panel.HalfExtentCm = HalfExtentCm;
}
} // namespace

UPharaonHullArmorComponent::UPharaonHullArmorComponent()
{
	PanelMesh = TSoftObjectPtr<UStaticMesh>(
		FSoftObjectPath( TEXT( "/Game/PharaonAssets/Meshes/Props/SM_Pirate_Board_00.SM_Pirate_Board_00" ) ) );
}

void UPharaonHullArmorComponent::BeginPlay()
{
	Super::BeginPlay();
	if ( const UWorld* World = GetWorld() )
	{
		Subsystem = World->GetSubsystem<UBox3DWorldSubsystem>();
	}
	if ( Subsystem )
	{
		PostStepHandle = Subsystem->OnPostStep.AddUObject( this, &UPharaonHullArmorComponent::HandlePostStep );
	}
}

bool UPharaonHullArmorComponent::HasFinitePositiveBounds( FVector BoundsHalfExtent )
{
	return FMath::IsFinite( BoundsHalfExtent.X ) && BoundsHalfExtent.X > SMALL_NUMBER && FMath::IsFinite( BoundsHalfExtent.Y ) &&
		   BoundsHalfExtent.Y > SMALL_NUMBER && FMath::IsFinite( BoundsHalfExtent.Z ) && BoundsHalfExtent.Z > SMALL_NUMBER;
}

bool UPharaonHullArmorComponent::InitializeArmor( APharaonEnemyShip* InOwner )
{
	if ( !InOwner || !InOwner->Body )
	{
		return false;
	}
	if ( AttachedVisuals.Num() > 0 )
	{
		return AttachedVisuals.Num() == Panels.Num();
	}

	UStaticMesh* Mesh = nullptr;
	const FString PackageName = PanelMesh.ToSoftObjectPath().GetLongPackageName();
	if ( !PackageName.IsEmpty() && FPackageName::DoesPackageExist( PackageName ) )
	{
		Mesh = PanelMesh.LoadSynchronous();
	}
	if ( !Mesh )
	{
		Mesh = LoadObject<UStaticMesh>( nullptr, TEXT( "/Engine/BasicShapes/Cube.Cube" ) );
	}
	if ( Mesh && !HasFinitePositiveBounds( Mesh->GetBounds().BoxExtent ) )
	{
		Mesh = LoadObject<UStaticMesh>( nullptr, TEXT( "/Engine/BasicShapes/Cube.Cube" ) );
	}
	if ( !Mesh || !HasFinitePositiveBounds( Mesh->GetBounds().BoxExtent ) )
	{
		return false;
	}

	ArmorOwner = InOwner;
	Panels = BuildPanelLayout( InOwner->KeelHalfExtent );
	AttachedVisuals.Reserve( Panels.Num() );
	PanelHealth.Reserve( Panels.Num() );
	Detached.Reserve( Panels.Num() );
	DetachedActors.SetNum( Panels.Num() );
	DetachedBuoyancies.SetNum( Panels.Num() );
	FirstImmersedSimTimes.Init( -1.0, Panels.Num() );
	ActivationSimTimes.Init( -1.0, Panels.Num() );
	FragmentBuoyancyScales.Init( 1.0f, Panels.Num() );
	const FVector MeshHalfExtent = Mesh->GetBounds().BoxExtent;
	for ( const FPharaonArmorPanelDefinition& Panel : Panels )
	{
		UStaticMeshComponent* Visual =
			NewObject<UStaticMeshComponent>( InOwner, *FString::Printf( TEXT( "HullArmorPanel_%02d" ), Panel.Index ) );
		Visual->SetStaticMesh( Mesh );
		Visual->SetCollisionEnabled( ECollisionEnabled::NoCollision );
		Visual->SetGenerateOverlapEvents( false );
		Visual->AttachToComponent( InOwner->Body, FAttachmentTransformRules::KeepRelativeTransform );
		Visual->SetRelativeTransform( Panel.LocalTransform );
		Visual->SetRelativeScale3D( Panel.HalfExtentCm / MeshHalfExtent );
		Visual->RegisterComponent();

		AttachedVisuals.Add( Visual );
		PanelHealth.Add( Panel.bUpper ? 1 : 2 );
		Detached.Add( false );
	}
	return AttachedVisuals.Num() == 24;
}

FVector UPharaonHullArmorComponent::ComputeWorldOutward( EPharaonArmorFace Face, const FTransform& BodyWorldTransform )
{
	return BodyWorldTransform.TransformVectorNoScale( GetPanelOutward( Face ) ).GetSafeNormal();
}

FVector UPharaonHullArmorComponent::ComputeLaunchVelocity( const FPharaonArmorImpact& Impact, const FVector& WorldOutward )
{
	const int32 Tier = FMath::Clamp( Impact.Tier, 1, 3 );
	const double CarryFraction = 0.1 + 0.1 * Tier;
	const FVector ProjectileCarry = ( Impact.ProjectileVelocityCmS * CarryFraction ).GetClampedToMaxSize( 2200.0 );
	const FVector Outward = WorldOutward.GetSafeNormal( SMALL_NUMBER, FVector::UpVector );
	const double OutwardSpeed[] = { 180.0, 260.0, 340.0 };
	const double UpwardSpeed[] = { 120.0, 180.0, 240.0 };
	return Impact.ShipVelocityCmS + ProjectileCarry + Outward * OutwardSpeed[Tier - 1] +
		   FVector::UpVector * UpwardSpeed[Tier - 1];
}

FVector UPharaonHullArmorComponent::ComputeInitialAngularVelocity( int32 PanelIndex )
{
	const double Seed = FMath::Frac( ( FMath::Max( 0, PanelIndex ) + 1 ) * 0.7548776662466927 );
	return FVector( 0.35 + 0.45 * Seed, 0.55 - 0.25 * Seed, 0.06 + 0.12 * Seed );
}

float UPharaonHullArmorComponent::EvaluateWaterloggedBuoyancyScale( double FirstImmersedSimTime, double SimTimeSeconds,
																	float DelaySeconds, float DurationSeconds,
																	float FounderedScale )
{
	return UPharaonHullFragmentPoolComponent::EvaluateWaterloggedBuoyancyScale( FirstImmersedSimTime, SimTimeSeconds,
																				DelaySeconds, DurationSeconds, FounderedScale );
}

int32 UPharaonHullArmorComponent::FindNearestPanel( const FVector& LocalImpact, bool bUpper ) const
{
	int32 BestIndex = INDEX_NONE;
	double BestDistanceSquared = TNumericLimits<double>::Max();
	for ( int32 Index = 0; Index < Panels.Num(); ++Index )
	{
		if ( Panels[Index].bUpper != bUpper || !PanelHealth.IsValidIndex( Index ) || PanelHealth[Index] <= 0 )
		{
			continue;
		}
		const double DistanceSquared = FVector::DistSquared( Panels[Index].LocalTransform.GetLocation(), LocalImpact );
		if ( DistanceSquared < BestDistanceSquared || ( DistanceSquared == BestDistanceSquared && Index < BestIndex ) )
		{
			BestDistanceSquared = DistanceSquared;
			BestIndex = Index;
		}
	}
	return BestIndex;
}

int32 UPharaonHullArmorComponent::ApplyCannonImpact( const FVector& WorldImpact, const FVector& ImpactNormal, int32 Tier,
													 const FVector& ProjectileVelocityCmS, const FVector& ShipVelocityCmS )
{
	if ( !ArmorOwner || !ArmorOwner->Body || !ArmorOwner->Body->HasValidBody() || Panels.Num() == 0 )
	{
		return 0;
	}

	const FPharaonArmorImpact Impact{ WorldImpact, ImpactNormal, ProjectileVelocityCmS, ShipVelocityCmS,
									  FMath::Clamp( Tier, 1, 3 ) };
	const FTransform OwnerBodyPose = ArmorOwner->Body->GetCurrentFixedStepTransform();
	const FVector LocalImpact = OwnerBodyPose.InverseTransformPosition( WorldImpact );
	const TArray<int32> Selected = SelectNearestPanels( Panels, PanelHealth, LocalImpact, Impact.Tier );
	int32 Released = 0;
	for ( const int32 Index : Selected )
	{
		if ( !PanelHealth.IsValidIndex( Index ) )
		{
			continue;
		}
		const int32 OldHealth = PanelHealth[Index];
		if ( !ApplyPanelDamage( PanelHealth[Index], GetDamageForTier( Impact.Tier ) ) )
		{
			ApplyLoosenedVisual( Index );
			continue;
		}
		if ( TryDetachPanel( Index, Impact, OwnerBodyPose ) )
		{
			++Released;
		}
		else
		{
			PanelHealth[Index] = OldHealth;
		}
	}
	return Released;
}

bool UPharaonHullArmorComponent::TryDetachPanel( int32 Index, const FPharaonArmorImpact& Impact,
														  const FTransform& OwnerBodyPose )
{
	if ( !Panels.IsValidIndex( Index ) || !AttachedVisuals.IsValidIndex( Index ) || !Detached.IsValidIndex( Index ) ||
		 Detached[Index] || !AttachedVisuals[Index] )
	{
		return false;
	}
	UWorld* World = GetWorld();
	UStaticMeshComponent* AttachedVisual = AttachedVisuals[Index];
	UStaticMesh* Mesh = AttachedVisual->GetStaticMesh();
	if ( !World || !Mesh || !HasFinitePositiveBounds( Mesh->GetBounds().BoxExtent ) )
	{
		return false;
	}

	const FTransform AttachedRelative = AttachedVisual->GetRelativeTransform();
	const FTransform PanelRelative( AttachedRelative.GetRotation(), AttachedRelative.GetLocation() );
	const FTransform SpawnTransform = PanelRelative * OwnerBodyPose;
	const FVector Outward = ComputeWorldOutward( Panels[Index].Face, OwnerBodyPose );
	ABox3DBodyActor* Fragment = World->SpawnActorDeferred<ABox3DBodyActor>(
		ABox3DBodyActor::StaticClass(), SpawnTransform, ArmorOwner, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn );
	if ( !Fragment )
	{
		return false;
	}

	UBox3DBodyComponent* Body = Fragment->GetBodyComponent();
	Body->BodyType = EBox3DBodyType::Dynamic;
	Body->bEnableSleep = true;

	UBox3DBoxShapeComponent* Shape = NewObject<UBox3DBoxShapeComponent>( Fragment );
	Fragment->AddInstanceComponent( Shape );
	Shape->HalfExtent = Panels[Index].HalfExtentCm;
	Shape->Density = WoodDensityKgM3;
	Shape->Friction = 0.45f;
	Shape->AttachToComponent( Body, FAttachmentTransformRules::KeepRelativeTransform );
	Shape->RegisterComponent();

	UStaticMeshComponent* Visual = Fragment->GetMeshComponent();
	Visual->SetStaticMesh( Mesh );
	Visual->SetCollisionEnabled( ECollisionEnabled::NoCollision );
	Visual->SetGenerateOverlapEvents( false );
	Visual->SetRelativeTransform( FTransform::Identity );
	Visual->SetRelativeScale3D( Panels[Index].HalfExtentCm / Mesh->GetBounds().BoxExtent );

	UBox3DBuoyancyComponent* Buoyancy = NewObject<UBox3DBuoyancyComponent>( Fragment );
	Fragment->AddInstanceComponent( Buoyancy );
	Buoyancy->SurfaceMode = EBox3DWaterSurfaceMode::WaterBody;
	Buoyancy->WaterLevelZ = ArmorOwner ? ArmorOwner->WaterLevelZ : 0.0f;
	Buoyancy->WaterBodyWaveAmplitudeScale = 80.0f / 508.125f;
	Buoyancy->FluidDensity = 1025.0f;
	Buoyancy->AutoSampleGrid = FIntPoint( 2, 2 );
	Buoyancy->LinearDragCoefficient = 4500.0f;
	Buoyancy->AngularDragCoefficient = 3000.0f;
	TWeakObjectPtr<UPharaonHullArmorComponent> WeakThis( this );
	Buoyancy->SampleVolumeScale = [WeakThis, Index]( int32, const FVector& ) -> float {
		const UPharaonHullArmorComponent* Self = WeakThis.Get();
		return Self && Self->FragmentBuoyancyScales.IsValidIndex( Index ) ? Self->FragmentBuoyancyScales[Index] : 1.0f;
	};
	Buoyancy->RegisterComponent();

	UGameplayStatics::FinishSpawningActor( Fragment, SpawnTransform );
	if ( !Body->HasValidBody() )
	{
		Buoyancy->SampleVolumeScale = nullptr;
		Fragment->Destroy();
		return false;
	}

	Body->SetLinearVelocity( ComputeLaunchVelocity( Impact, Outward ) );
	Body->SetAngularVelocity( ComputeInitialAngularVelocity( Index ) );
	const FVector LocalOutward = SpawnTransform.InverseTransformVectorNoScale( Outward ).GetAbs();
	const FVector HalfExtent = Panels[Index].HalfExtentCm;
	const double EdgeDistance = FVector::DotProduct( LocalOutward, HalfExtent );
	const FVector ImpactFacingEdge = SpawnTransform.GetLocation() - Outward * EdgeDistance;
	Body->AddImpulseAtLocation( Outward * ( 8000.0 * Impact.Tier ), ImpactFacingEdge, true );
	Body->WakeBody();

	DetachedActors[Index] = Fragment;
	DetachedBuoyancies[Index] = Buoyancy;
	FirstImmersedSimTimes[Index] = -1.0;
	ActivationSimTimes[Index] = Subsystem ? Subsystem->GetSimTimeSeconds() : 0.0;
	FragmentBuoyancyScales[Index] = 1.0f;
	Detached[Index] = true;
	AttachedVisual->SetVisibility( false, true );
	return true;
}

void UPharaonHullArmorComponent::ApplyLoosenedVisual( int32 Index )
{
	if ( !Panels.IsValidIndex( Index ) || !AttachedVisuals.IsValidIndex( Index ) || !AttachedVisuals[Index] )
	{
		return;
	}
	const double Tilt = ( Index & 1 ) == 0 ? 2.5 : -2.5;
	FTransform Loosened = Panels[Index].LocalTransform;
	Loosened.AddToTranslation( GetPanelOutward( Panels[Index].Face ) * 4.0 );
	Loosened.ConcatenateRotation( FRotator( Tilt, 0.0, -Tilt ).Quaternion() );
	AttachedVisuals[Index]->SetRelativeTransform( Loosened );
}

int32 UPharaonHullArmorComponent::GetAttachedPanelCount() const
{
	return AttachedVisuals.Num() - GetDetachedPanelCount();
}

int32 UPharaonHullArmorComponent::GetDetachedPanelCount() const
{
	int32 Count = 0;
	for ( const bool bDetached : Detached )
	{
		Count += bDetached ? 1 : 0;
	}
	return Count;
}

int32 UPharaonHullArmorComponent::GetActiveFragmentCount() const
{
	int32 Count = 0;
	for ( const ABox3DBodyActor* Fragment : DetachedActors )
	{
		Count += IsValid( Fragment ) ? 1 : 0;
	}
	return Count;
}

UStaticMeshComponent* UPharaonHullArmorComponent::GetAttachedVisual( int32 Index ) const
{
	return AttachedVisuals.IsValidIndex( Index ) && ( !Detached.IsValidIndex( Index ) || !Detached[Index] )
			   ? AttachedVisuals[Index].Get()
			   : nullptr;
}

ABox3DBodyActor* UPharaonHullArmorComponent::GetDetachedPanelActor( int32 Index ) const
{
	ABox3DBodyActor* Fragment = DetachedActors.IsValidIndex( Index ) ? DetachedActors[Index].Get() : nullptr;
	return IsValid( Fragment ) ? Fragment : nullptr;
}

void UPharaonHullArmorComponent::HandlePostStep( UBox3DWorldSubsystem& World, int64 )
{
	const double SimTime = World.GetSimTimeSeconds();
	for ( int32 Index = 0; Index < DetachedActors.Num(); ++Index )
	{
		ABox3DBodyActor* Fragment = DetachedActors[Index];
		UBox3DBuoyancyComponent* Buoyancy = DetachedBuoyancies.IsValidIndex( Index ) ? DetachedBuoyancies[Index].Get() : nullptr;
		if ( !Fragment )
		{
			continue;
		}
		UBox3DBodyComponent* FragmentBody = IsValid( Fragment ) ? Fragment->GetBodyComponent() : nullptr;
		if ( !FragmentBody || !FragmentBody->HasValidBody() || !Buoyancy || !Panels.IsValidIndex( Index ) )
		{
			ReclaimFragment( Index );
			continue;
		}

		const FVector Location = FragmentBody->GetCurrentFixedStepTransform().GetLocation();
		const double SurfaceZ = Buoyancy->GetWaterSurfaceZ( Location, float( SimTime ) );
		if ( FirstImmersedSimTimes[Index] < 0.0 && Location.Z - Panels[Index].HalfExtentCm.Z <= SurfaceZ )
		{
			FirstImmersedSimTimes[Index] = SimTime;
		}
		FragmentBuoyancyScales[Index] = EvaluateWaterloggedBuoyancyScale(
			FirstImmersedSimTimes[Index], SimTime, WaterlogDelaySeconds, WaterlogDurationSeconds, FounderedBuoyancyScale );

		const bool bExpired = ActivationSimTimes[Index] >= 0.0 &&
							  SimTime - ActivationSimTimes[Index] >= FMath::Max( 0.01f, MaxFragmentLifetimeSeconds );
		const bool bTooDeep = Location.Z < SurfaceZ - FMath::Max( 1.0f, CleanupDepthCm );
		if ( bExpired || bTooDeep )
		{
			ReclaimFragment( Index );
		}
	}
}

void UPharaonHullArmorComponent::ReclaimFragment( int32 Index )
{
	if ( !DetachedActors.IsValidIndex( Index ) )
	{
		return;
	}
	if ( DetachedBuoyancies.IsValidIndex( Index ) && DetachedBuoyancies[Index] )
	{
		DetachedBuoyancies[Index]->SampleVolumeScale = nullptr;
	}
	if ( DetachedActors[Index] )
	{
		DetachedActors[Index]->Destroy();
	}
	DetachedActors[Index] = nullptr;
	if ( DetachedBuoyancies.IsValidIndex( Index ) )
	{
		DetachedBuoyancies[Index] = nullptr;
	}
	if ( FirstImmersedSimTimes.IsValidIndex( Index ) )
	{
		FirstImmersedSimTimes[Index] = -1.0;
	}
	if ( ActivationSimTimes.IsValidIndex( Index ) )
	{
		ActivationSimTimes[Index] = -1.0;
	}
	if ( FragmentBuoyancyScales.IsValidIndex( Index ) )
	{
		FragmentBuoyancyScales[Index] = 1.0f;
	}
}

void UPharaonHullArmorComponent::EndPlay( const EEndPlayReason::Type EndPlayReason )
{
	if ( Subsystem && PostStepHandle.IsValid() )
	{
		Subsystem->OnPostStep.Remove( PostStepHandle );
		PostStepHandle.Reset();
	}
	for ( int32 Index = 0; Index < DetachedActors.Num(); ++Index )
	{
		ReclaimFragment( Index );
	}
	DetachedActors.Reset();
	DetachedBuoyancies.Reset();
	FirstImmersedSimTimes.Reset();
	ActivationSimTimes.Reset();
	FragmentBuoyancyScales.Reset();
	Subsystem = nullptr;
	ArmorOwner = nullptr;
	Super::EndPlay( EndPlayReason );
}

TArray<FPharaonArmorPanelDefinition> UPharaonHullArmorComponent::BuildPanelLayout( FVector HullHalfExtentCm )
{
	HullHalfExtentCm = HullHalfExtentCm.GetAbs();

	TArray<FPharaonArmorPanelDefinition> Layout;
	Layout.Reserve( 24 );

	const FVector SideHalfExtent( HullHalfExtentCm.X * PanelFill / 4.0, PanelThicknessCm, HullHalfExtentCm.Z * PanelFill / 2.0 );
	for ( EPharaonArmorFace Face : { EPharaonArmorFace::Port, EPharaonArmorFace::Starboard } )
	{
		const double Y = Face == EPharaonArmorFace::Port ? -HullHalfExtentCm.Y : HullHalfExtentCm.Y;
		for ( int32 Column = 0; Column < 4; ++Column )
		{
			const double X = -HullHalfExtentCm.X + ( Column + 0.5 ) * HullHalfExtentCm.X / 2.0;
			for ( int32 Row = 0; Row < 2; ++Row )
			{
				const bool bUpper = Row == 1;
				const double Z = ( bUpper ? 0.5 : -0.5 ) * HullHalfExtentCm.Z;
				AddPanel( Layout, Face, bUpper, FVector( X, Y, Z ), SideHalfExtent );
			}
		}
	}

	const FVector EndHalfExtent( PanelThicknessCm, HullHalfExtentCm.Y * PanelFill / 2.0, HullHalfExtentCm.Z * PanelFill / 2.0 );
	for ( EPharaonArmorFace Face : { EPharaonArmorFace::Bow, EPharaonArmorFace::Stern } )
	{
		const double X = Face == EPharaonArmorFace::Bow ? HullHalfExtentCm.X : -HullHalfExtentCm.X;
		for ( int32 Column = 0; Column < 2; ++Column )
		{
			const double Y = ( Column == 0 ? -0.5 : 0.5 ) * HullHalfExtentCm.Y;
			for ( int32 Row = 0; Row < 2; ++Row )
			{
				const bool bUpper = Row == 1;
				const double Z = ( bUpper ? 0.5 : -0.5 ) * HullHalfExtentCm.Z;
				AddPanel( Layout, Face, bUpper, FVector( X, Y, Z ), EndHalfExtent );
			}
		}
	}

	return Layout;
}

TArray<int32> UPharaonHullArmorComponent::SelectNearestPanels( const TArray<FPharaonArmorPanelDefinition>& Layout,
															   const TArray<int32>& Health, const FVector& LocalImpact,
															   int32 MaxCount )
{
	TArray<int32> Candidates;
	const int32 CandidateCount = FMath::Min( Layout.Num(), Health.Num() );
	Candidates.Reserve( CandidateCount );
	for ( int32 LayoutIndex = 0; LayoutIndex < CandidateCount; ++LayoutIndex )
	{
		if ( Health[LayoutIndex] > 0 )
		{
			Candidates.Add( LayoutIndex );
		}
	}

	Candidates.Sort( [&Layout, &LocalImpact]( int32 A, int32 B ) {
		const double DistanceA = FVector::DistSquared( Layout[A].LocalTransform.GetLocation(), LocalImpact );
		const double DistanceB = FVector::DistSquared( Layout[B].LocalTransform.GetLocation(), LocalImpact );
		if ( DistanceA != DistanceB )
		{
			return DistanceA < DistanceB;
		}
		return Layout[A].Index < Layout[B].Index;
	} );

	Candidates.SetNum( FMath::Min( Candidates.Num(), FMath::Clamp( MaxCount, 0, 3 ) ) );
	return Candidates;
}
