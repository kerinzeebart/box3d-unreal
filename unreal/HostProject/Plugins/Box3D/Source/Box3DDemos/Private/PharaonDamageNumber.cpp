// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonDamageNumber.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

APharaonDamageNumber::APharaonDamageNumber()
{
	PrimaryActorTick.bCanEverTick = true;
	// Cosmetic overlay: draw after gameplay/physics; no sim coupling.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	Text = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DamageText"));
	SetRootComponent(Text);
	Text->SetHorizontalAlignment(EHTA_Center);
	Text->SetVerticalAlignment(EVRTA_TextCenter);
	Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Text->SetGenerateOverlapEvents(false);
	Text->bReceivesDecals = false;
	Text->CastShadow = false;
	Text->SetText(FText::GetEmpty());
}

APharaonDamageNumber* APharaonDamageNumber::SpawnAtImpact(UWorld* World, const FVector& WorldPoint, int32 Tier, int32 DamageInt)
{
	if (!World)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APharaonDamageNumber* Number = World->SpawnActor<APharaonDamageNumber>(
		APharaonDamageNumber::StaticClass(), FTransform(FRotator::ZeroRotator, WorldPoint), Params);
	if (!Number || !Number->Text)
	{
		return nullptr;
	}

	// Lift the number above the raw impact so it clears the NS_Explosion smoke that
	// now bursts at the same point; it then rises RiseCm further over its life.
	const FVector SpawnPoint = WorldPoint + FVector(0.0, 0.0, double(Number->SpawnHeightOffsetCm));
	Number->SetActorLocation(SpawnPoint);
	Number->SpawnLocation = SpawnPoint;

	// Tier-scaled world text height; bigger hits read bigger.
	const int32 Idx = FMath::Clamp(Tier - 1, 0, 2);
	const float Height = FMath::Max(1.0f, float(Number->TierTextHeightsCm[Idx]));
	Number->Text->SetWorldSize(Height);
	// Warmer/redder for a bigger tier so a heavy hit reads at a glance.
	const FLinearColor TierColor = (Tier >= 3) ? FLinearColor(1.0f, 0.35f, 0.20f)
		: (Tier >= 2) ? FLinearColor(1.0f, 0.62f, 0.25f)
		: FLinearColor(1.0f, 0.85f, 0.4f);
	Number->Text->SetTextRenderColor(TierColor.ToFColor(true));
	Number->Text->SetText(FText::AsNumber(FMath::Max(0, DamageInt)));

	Number->FaceCamera();
	// Backstop lifetime in case Tick is starved; Tick destroys it first normally.
	Number->SetLifeSpan(Number->LifeSeconds + 0.5f);
	return Number;
}

void APharaonDamageNumber::FaceCamera()
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const APlayerController* PC = World->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager)
	{
		return; // headless / no local camera: leave as spawned (cosmetic)
	}
	// Billboard the number at the camera: point the text's readable (+X) face
	// straight at the camera and keep it upright. FVector::Rotation() yields a
	// yaw/pitch-only rotator (roll = 0), so the glyphs always read head-on and never
	// mirror or tilt regardless of view angle — the old MakeFromX(-ToCam) faced the
	// text AWAY from the camera with an arbitrary roll, which mirrored/skewed it.
	const FVector ToCam = PC->PlayerCameraManager->GetCameraLocation() - GetActorLocation();
	if (ToCam.IsNearlyZero())
	{
		return;
	}
	SetActorRotation(ToCam.Rotation());
}

void APharaonDamageNumber::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Age += DeltaSeconds;
	const float Life = FMath::Max(LifeSeconds, KINDA_SMALL_NUMBER);
	const float T = FMath::Clamp(Age / Life, 0.0f, 1.0f);

	// Rise over life; fade opacity out via the text alpha in the last stretch.
	SetActorLocation(SpawnLocation + FVector(0.0, 0.0, double(RiseCm) * T));

	// Pop-in punch: ease the text scale from small up to full as it appears, so a
	// hit reads with a satisfying snap. Cosmetic only (engine wall-clock).
	if (PopInSeconds > KINDA_SMALL_NUMBER)
	{
		const float PopT = FMath::Clamp(Age / PopInSeconds, 0.0f, 1.0f);
		SetActorScale3D(FVector(FMath::InterpEaseOut(0.55f, 1.0f, PopT, 2.0f)));
	}

	if (Text)
	{
		FColor C = Text->TextRenderColor;
		C.A = uint8(FMath::Clamp(255.0f * (1.0f - T), 0.0f, 255.0f));
		Text->SetTextRenderColor(C);
	}

	FaceCamera();

	if (Age >= Life)
	{
		Destroy();
	}
}
