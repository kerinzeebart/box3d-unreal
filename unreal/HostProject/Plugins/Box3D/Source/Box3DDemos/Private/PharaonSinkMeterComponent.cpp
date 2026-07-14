// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonSinkMeterComponent.h"

#include "PharaonCombatHUDWidget.h"
#include "PharaonShipPawn.h"
#include "PharaonSinkMeterWidget.h"

#include "Box3DFloodingComponent.h"

UPharaonSinkMeterComponent::UPharaonSinkMeterComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	// Screen-space so the bar always faces the camera, is pixel-crisp, and needs no
	// per-frame billboarding. Hidden until the owning ship starts taking water.
	SetWidgetSpace(EWidgetSpace::Screen);
	SetDrawSize(FVector2D(180.0f, 34.0f));
	SetWidgetClass(UPharaonSinkMeterWidget::StaticClass());
	SetVisibility(false);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	bReceivesDecals = false;
}

void UPharaonSinkMeterComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const APharaonShipPawn* Ship = Cast<APharaonShipPawn>(GetOwner());
	const UBox3DFloodingComponent* FloodingComp = Ship ? Ship->Flooding : nullptr;
	if (!FloodingComp)
	{
		if (IsVisible())
		{
			SetVisibility(false);
		}
		return;
	}

	const float Fill = UPharaonCombatHUDWidget::ComputeFloodFill(
		FloodingComp->GetTotalFloodedLiters(), FloodingComp->GetTotalCapacityLiters());

	if (Fill <= HideBelowFill)
	{
		if (IsVisible())
		{
			SetVisibility(false);
		}
		return;
	}

	if (!IsVisible())
	{
		SetVisibility(true);
	}
	if (UPharaonSinkMeterWidget* MeterWidget = Cast<UPharaonSinkMeterWidget>(GetUserWidgetObject()))
	{
		MeterWidget->SetFill(Fill);
	}
}
