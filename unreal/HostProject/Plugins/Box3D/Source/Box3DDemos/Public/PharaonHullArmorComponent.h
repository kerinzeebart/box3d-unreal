// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "PharaonHullArmorComponent.generated.h"

class APharaonEnemyShip;
class ABox3DBodyActor;
class UBox3DBuoyancyComponent;
class UBox3DWorldSubsystem;
class UStaticMesh;
class UStaticMeshComponent;

UENUM()
enum class EPharaonArmorFace : uint8
{
	Port,
	Starboard,
	Bow,
	Stern
};

USTRUCT()
struct FPharaonArmorPanelDefinition
{
	GENERATED_BODY()

	int32 Index = INDEX_NONE;
	EPharaonArmorFace Face = EPharaonArmorFace::Port;
	bool bUpper = false;
	FTransform LocalTransform = FTransform::Identity;
	FVector HalfExtentCm = FVector( 100.0, 12.0, 100.0 );
};

/** World-space launch input retained while one panel is activated transactionally. */
struct FPharaonArmorImpact
{
	FVector WorldImpact = FVector::ZeroVector;
	FVector ImpactNormal = FVector::UpVector;
	FVector ProjectileVelocityCmS = FVector::ZeroVector;
	FVector ShipVelocityCmS = FVector::ZeroVector;
	int32 Tier = 1;
};

/** Deterministic panel layout and damage rules for a modular enemy hull. */
UCLASS( ClassGroup = ( Pharaon ), meta = ( BlueprintSpawnableComponent ) )
class BOX3DDEMOS_API UPharaonHullArmorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPharaonHullArmorComponent();

	static TArray<FPharaonArmorPanelDefinition> BuildPanelLayout( FVector HullHalfExtentCm );
	static TArray<int32> SelectNearestPanels( const TArray<FPharaonArmorPanelDefinition>& Layout, const TArray<int32>& Health,
											  const FVector& LocalImpact, int32 MaxCount );
	static int32 GetDamageForTier( int32 Tier )
	{
		return Tier >= 3 ? 2 : 1;
	}
	static bool ApplyPanelDamage( int32& InOutHealth, int32 Damage )
	{
		InOutHealth = FMath::Max( 0, InOutHealth - FMath::Max( 0, Damage ) );
		return InOutHealth == 0;
	}
	static bool HasFinitePositiveBounds( FVector BoundsHalfExtent );
	static FVector ComputeWorldOutward( EPharaonArmorFace Face, const FTransform& BodyWorldTransform );
	static FVector ComputeLaunchVelocity( const FPharaonArmorImpact& Impact, const FVector& WorldOutward );
	static FVector ComputeInitialAngularVelocity( int32 PanelIndex );
	static float EvaluateWaterloggedBuoyancyScale( double FirstImmersedSimTime, double SimTimeSeconds, float DelaySeconds,
												   float DurationSeconds, float FounderedScale );

	bool InitializeArmor( APharaonEnemyShip* InOwner );
	int32 ApplyCannonImpact( const FVector& WorldImpact, const FVector& ImpactNormal, int32 Tier,
							 const FVector& ProjectileVelocityCmS, const FVector& ShipVelocityCmS );
	int32 FindNearestPanel( const FVector& LocalImpact, bool bUpper ) const;
	int32 GetAttachedPanelCount() const;
	int32 GetDetachedPanelCount() const;
	int32 GetActiveFragmentCount() const;
	UStaticMeshComponent* GetAttachedVisual( int32 Index ) const;
	ABox3DBodyActor* GetDetachedPanelActor( int32 Index ) const;

	UPROPERTY( EditAnywhere, Category = "Pharaon|Armor" )
	TSoftObjectPtr<UStaticMesh> PanelMesh;

	UPROPERTY( EditAnywhere, Category = "Pharaon|Armor|Waterlogging", meta = ( ClampMin = "0" ) )
	float WaterlogDelaySeconds = 3.0f;

	UPROPERTY( EditAnywhere, Category = "Pharaon|Armor|Waterlogging", meta = ( ClampMin = "0.01" ) )
	float WaterlogDurationSeconds = 18.0f;

	UPROPERTY( EditAnywhere, Category = "Pharaon|Armor|Waterlogging", meta = ( ClampMin = "0", ClampMax = "1" ) )
	float FounderedBuoyancyScale = 0.15f;

	UPROPERTY( EditAnywhere, Category = "Pharaon|Armor|Cleanup", meta = ( ClampMin = "1" ) )
	float MaxFragmentLifetimeSeconds = 40.0f;

	UPROPERTY( EditAnywhere, Category = "Pharaon|Armor|Cleanup", meta = ( ClampMin = "1" ) )
	float CleanupDepthCm = 700.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay( const EEndPlayReason::Type EndPlayReason ) override;

private:
	bool TryDetachPanel( int32 Index, const FPharaonArmorImpact& Impact, const FTransform& OwnerBodyPose );
	void ApplyLoosenedVisual( int32 Index );
	void HandlePostStep( UBox3DWorldSubsystem& World, int64 StepIndex );
	void ReclaimFragment( int32 Index );

	UPROPERTY( Transient )
	TArray<TObjectPtr<UStaticMeshComponent>> AttachedVisuals;

	UPROPERTY( Transient )
	TArray<TObjectPtr<ABox3DBodyActor>> DetachedActors;

	UPROPERTY( Transient )
	TArray<TObjectPtr<UBox3DBuoyancyComponent>> DetachedBuoyancies;

	UPROPERTY( Transient )
	TObjectPtr<APharaonEnemyShip> ArmorOwner;

	UPROPERTY( Transient )
	TObjectPtr<UBox3DWorldSubsystem> Subsystem;

	TArray<FPharaonArmorPanelDefinition> Panels;
	TArray<int32> PanelHealth;
	TArray<bool> Detached;
	TArray<double> FirstImmersedSimTimes;
	TArray<double> ActivationSimTimes;
	TArray<float> FragmentBuoyancyScales;
	FDelegateHandle PostStepHandle;
};
