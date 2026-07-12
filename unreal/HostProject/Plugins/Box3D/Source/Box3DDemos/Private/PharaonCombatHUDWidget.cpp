// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonCombatHUDWidget.h"

#include "PharaonResourceComponent.h"
#include "PharaonShipPawn.h"

#include "Box3DFloodingComponent.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Styling/CoreStyle.h"
#include "UObject/UObjectThreadContext.h"

UPharaonCombatHUDWidget::UPharaonCombatHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

// The programmatic tree is assembled in RebuildWidget (before Super builds the
// Slate widget from WidgetTree->RootWidget), NOT NativeConstruct: NativeConstruct
// runs after the Slate tree has already been built, so a tree assembled there
// would never appear on screen. Guarded so it runs once.
void UPharaonCombatHUDWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return; // no tree (bare NewObject in a test) or already built
	}

	const FSlateFontInfo BodyFont = FCoreStyle::GetDefaultFontStyle("Bold", 16);
	const FSlateFontInfo SmallFont = FCoreStyle::GetDefaultFontStyle("Regular", 13);

	auto MakeText = [&](const TCHAR* Name, const FSlateFontInfo& Font, const FLinearColor& Color) -> UTextBlock*
	{
		UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		T->SetFont(Font);
		T->SetColorAndOpacity(FSlateColor(Color));
		return T;
	};
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	WidgetTree->RootWidget = Canvas;

	const FLinearColor Amber(1.0f, 0.78f, 0.30f, 1.0f);
	const FLinearColor Red(0.86f, 0.24f, 0.20f, 1.0f);
	const FLinearColor Sea(0.30f, 0.62f, 0.85f, 1.0f);
	const FLinearColor White(0.92f, 0.92f, 0.92f, 1.0f);

	// --- Bottom-left: ammo + reload bars -------------------------------------
	{
		UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		AmmoText = MakeText(TEXT("AmmoText"), BodyFont, Amber);
		AmmoText->SetText(FText::FromString(TEXT("AMMO 0")));
		Col->AddChildToVerticalBox(AmmoText);

		PortReloadBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("PortReloadBar"));
		PortReloadBar->SetPercent(0.0f);
		SkinProgressBar(PortReloadBar, ReloadBarMaterial, Amber);
		{
			USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Box->SetWidthOverride(220.0f);
			Box->SetHeightOverride(7.0f);
			Box->AddChild(PortReloadBar);
			if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Box)) { S->SetPadding(FMargin(0, 3, 0, 0)); }
		}
		StarboardReloadBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("StarboardReloadBar"));
		StarboardReloadBar->SetPercent(0.0f);
		SkinProgressBar(StarboardReloadBar, ReloadBarMaterial, Amber);
		{
			USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Box->SetWidthOverride(220.0f);
			Box->SetHeightOverride(7.0f);
			Box->AddChild(StarboardReloadBar);
			if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Box)) { S->SetPadding(FMargin(0, 3, 0, 0)); }
		}

		if (UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Col))
		{
			Slot->SetAnchors(FAnchors(0.0f, 1.0f));
			Slot->SetAlignment(FVector2D(0.0f, 1.0f));
			Slot->SetAutoSize(true);
			Slot->SetPosition(FVector2D(28.0f, -28.0f));
		}
	}

	// --- Bottom-right: hull + flood bars -------------------------------------
	{
		UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		HullText = MakeText(TEXT("HullText"), BodyFont, Red);
		HullText->SetText(FText::FromString(TEXT("HULL")));
		Col->AddChildToVerticalBox(HullText);

		HullBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("HullBar"));
		HullBar->SetPercent(1.0f);
		SkinProgressBar(HullBar, ReloadBarMaterial, Red);
		{
			USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Box->SetWidthOverride(220.0f);
			Box->SetHeightOverride(9.0f);
			Box->AddChild(HullBar);
			if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Box)) { S->SetPadding(FMargin(0, 3, 0, 6)); }
		}

		FloodText = MakeText(TEXT("FloodText"), SmallFont, Sea);
		FloodText->SetText(FText::FromString(TEXT("FLOOD 0 L")));
		Col->AddChildToVerticalBox(FloodText);

		FloodBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("FloodBar"));
		FloodBar->SetPercent(0.0f);
		SkinProgressBar(FloodBar, FloodBarMaterial, Sea);
		{
			USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Box->SetWidthOverride(220.0f);
			Box->SetHeightOverride(9.0f);
			Box->AddChild(FloodBar);
			if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(Box)) { S->SetPadding(FMargin(0, 3, 0, 0)); }
		}

		if (UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Col))
		{
			Slot->SetAnchors(FAnchors(1.0f, 1.0f));
			Slot->SetAlignment(FVector2D(1.0f, 1.0f));
			Slot->SetAutoSize(true);
			Slot->SetPosition(FVector2D(-28.0f, -28.0f));
		}
	}

	// --- Top-centre: speed ---------------------------------------------------
	{
		SpeedText = MakeText(TEXT("SpeedText"), BodyFont, White);
		SpeedText->SetText(FText::FromString(TEXT("0 kn")));
		SpeedText->SetJustification(ETextJustify::Center);
		if (UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(SpeedText))
		{
			Slot->SetAnchors(FAnchors(0.5f, 0.0f));
			Slot->SetAlignment(FVector2D(0.5f, 0.0f));
			Slot->SetAutoSize(true);
			Slot->SetPosition(FVector2D(0.0f, 24.0f));
		}
	}

	// --- Top-right: event feed (4 lines) -------------------------------------
	{
		UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		FeedLineWidgets.Reset();
		for (int32 i = 0; i < MaxFeedLines; ++i)
		{
			UTextBlock* Line = MakeText(*FString::Printf(TEXT("FeedLine%d"), i), SmallFont, White);
			Line->SetJustification(ETextJustify::Right);
			Line->SetText(FText::GetEmpty());
			Col->AddChildToVerticalBox(Line);
			FeedLineWidgets.Add(Line);
		}
		if (UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Col))
		{
			Slot->SetAnchors(FAnchors(1.0f, 0.0f));
			Slot->SetAlignment(FVector2D(1.0f, 0.0f));
			Slot->SetAutoSize(true);
			Slot->SetPosition(FVector2D(-28.0f, 24.0f));
		}
	}
}

TSharedRef<SWidget> UPharaonCombatHUDWidget::RebuildWidget()
{
	BuildWidgetTree();
	return Super::RebuildWidget();
}

void UPharaonCombatHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	PollGameplay();
	RefreshFeedWidgets();
}

void UPharaonCombatHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	PollGameplay();
	TickFeed(InDeltaTime); // engine time; cosmetic, no determinism constraint
}

void UPharaonCombatHUDWidget::PollGameplay()
{
	// Lazily (re)resolve the tracked ship each poll if the weak ref is stale — the HUD
	// may be created before the player pawn is possessed, or the pointer may go stale
	// after a respawn/possession. Falling back to the LOCAL player's actual pawn makes
	// the display work regardless of possession/mission-begin order (brief §5).
	APharaonShipPawn* Ship = TrackedShip.Get();
	if (!Ship)
	{
		if (APawn* Pawn = GetOwningPlayerPawn())
		{
			Ship = Cast<APharaonShipPawn>(Pawn);
			if (Ship)
			{
				TrackedShip = Ship;
			}
		}
	}
	if (!Ship)
	{
		return;
	}

	Ammo = Ship->Resources ? Ship->Resources->GetAmmo() : 0;
	PortReloadFill = ComputeReloadFill(Ship->GetReloadRemaining(-1), Ship->BroadsideReloadSeconds);
	StarboardReloadFill = ComputeReloadFill(Ship->GetReloadRemaining(1), Ship->BroadsideReloadSeconds);
	HullFill = ComputeHullFill(Ship->GetHullDamage(), Ship->HullDamageThreshold);
	FloodLiters = Ship->Flooding ? Ship->Flooding->GetTotalFloodedLiters() : 0.0f;
	const float FloodCapacity = Ship->Flooding ? Ship->Flooding->GetTotalCapacityLiters() : 0.0f;
	FloodFill = ComputeFloodFill(FloodLiters, FloodCapacity);
	SpeedKnots = Ship->GetSpeedKnots();

	// Push to Slate only where the tree was built (skipped in headless tests).
	if (AmmoText) { AmmoText->SetText(FText::FromString(FString::Printf(TEXT("AMMO %d"), Ammo))); }
	if (PortReloadBar) { PortReloadBar->SetPercent(PortReloadFill); }
	if (StarboardReloadBar) { StarboardReloadBar->SetPercent(StarboardReloadFill); }
	if (HullBar) { HullBar->SetPercent(HullFill); }
	if (FloodText) { FloodText->SetText(FText::FromString(FString::Printf(TEXT("FLOOD %.0f L"), FloodLiters))); }
	if (FloodBar) { FloodBar->SetPercent(FloodFill); }
	if (SpeedText) { SpeedText->SetText(FText::FromString(FString::Printf(TEXT("%.0f kn"), SpeedKnots))); }
}

void UPharaonCombatHUDWidget::PushEventLine(const FString& Line)
{
	FHudEvent Event;
	Event.Text = Line;
	Event.Remaining = EventLifeSeconds;
	Events.Insert(Event, 0); // newest first
	if (Events.Num() > MaxFeedLines)
	{
		Events.SetNum(MaxFeedLines);
	}
	RefreshFeedWidgets();
}

void UPharaonCombatHUDWidget::TickFeed(float DeltaSeconds)
{
	bool bChanged = false;
	for (int32 i = Events.Num() - 1; i >= 0; --i)
	{
		Events[i].Remaining -= DeltaSeconds;
		if (Events[i].Remaining <= 0.0f)
		{
			Events.RemoveAt(i);
			bChanged = true;
		}
	}
	if (bChanged)
	{
		RefreshFeedWidgets();
	}
}

FString UPharaonCombatHUDWidget::GetFeedLine(int32 Index) const
{
	return Events.IsValidIndex(Index) ? Events[Index].Text : FString();
}

void UPharaonCombatHUDWidget::RefreshFeedWidgets()
{
	for (int32 i = 0; i < FeedLineWidgets.Num(); ++i)
	{
		if (UTextBlock* Line = FeedLineWidgets[i])
		{
			Line->SetText(FText::FromString(GetFeedLine(i)));
		}
	}
}

// --- Delegate handlers ------------------------------------------------------

void UPharaonCombatHUDWidget::HandleOwnHullBreached(FVector /*WorldPoint*/, int32 Tier, bool bBelowWaterline)
{
	PushEventLine(FormatBreachLine(/*bEnemy*/ false, Tier, bBelowWaterline));
}

void UPharaonCombatHUDWidget::HandleEnemyHullBreached(FVector /*WorldPoint*/, int32 Tier, bool bBelowWaterline)
{
	PushEventLine(FormatBreachLine(/*bEnemy*/ true, Tier, bBelowWaterline));
}

void UPharaonCombatHUDWidget::HandleOwnPartFractured(FName PartName)
{
	PushEventLine(FormatPartLostLine(/*bEnemy*/ false, PartName));
}

void UPharaonCombatHUDWidget::HandleEnemyPartFractured(FName PartName)
{
	PushEventLine(FormatPartLostLine(/*bEnemy*/ true, PartName));
}

void UPharaonCombatHUDWidget::HandleEnemySinking(bool bSinking)
{
	if (bSinking)
	{
		PushEventLine(TEXT("ENEMY SHIP IS GOING DOWN"));
	}
}

void UPharaonCombatHUDWidget::HandleSalvageDropped(FName Reason)
{
	PushEventLine(Reason.ToString());
}

// --- Pure helpers -----------------------------------------------------------

float UPharaonCombatHUDWidget::ComputeReloadFill(float ReloadRemaining, float ReloadSeconds)
{
	if (ReloadSeconds <= 0.0f)
	{
		return 1.0f; // instant reload reads as always loaded
	}
	return FMath::Clamp(1.0f - ReloadRemaining / ReloadSeconds, 0.0f, 1.0f);
}

float UPharaonCombatHUDWidget::ComputeHullFill(float HullDamage, float HullDamageThreshold)
{
	if (HullDamageThreshold <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(1.0f - HullDamage / HullDamageThreshold, 0.0f, 1.0f);
}

float UPharaonCombatHUDWidget::ComputeFloodFill(float FloodedLiters, float TotalCapacityLiters)
{
	const float SinkThreshold = 0.5f * TotalCapacityLiters; // OnSinkingStateChanged crossing
	if (SinkThreshold <= 0.0f)
	{
		return 0.0f; // capacity not yet known
	}
	return FMath::Clamp(FloodedLiters / SinkThreshold, 0.0f, 1.0f);
}

FString UPharaonCombatHUDWidget::FormatBreachLine(bool bEnemy, int32 Tier, bool bBelowWaterline)
{
	FString Line = bEnemy
		? FString::Printf(TEXT("ENEMY BREACH T%d"), Tier)
		: FString::Printf(TEXT("HULL BREACH T%d"), Tier);
	if (bBelowWaterline)
	{
		Line += TEXT(" (below waterline)");
	}
	return Line;
}

FString UPharaonCombatHUDWidget::FormatPartLostLine(bool bEnemy, FName PartName)
{
	return bEnemy
		? FString::Printf(TEXT("ENEMY LOST: %s"), *PartName.ToString())
		: FString::Printf(TEXT("LOST: %s"), *PartName.ToString());
}

// --- Skinning ---------------------------------------------------------------

UMaterialInterface* UPharaonCombatHUDWidget::LoadIfPresent(const TSoftObjectPtr<UMaterialInterface>& Soft)
{
	if (Soft.IsNull())
	{
		return nullptr;
	}
	if (FUObjectThreadContext::Get().IsInConstructor > 0)
	{
		return nullptr; // never load /Game content from a CDO ctor
	}
	const FString PackageName = Soft.ToSoftObjectPath().GetLongPackageName();
	if (PackageName.IsEmpty() || !FPackageName::DoesPackageExist(PackageName))
	{
		return nullptr; // UIMaterialLab pack absent (CI): keep logs clean, use fallback
	}
	return Soft.LoadSynchronous();
}

void UPharaonCombatHUDWidget::SkinProgressBar(UProgressBar* Bar, const TSoftObjectPtr<UMaterialInterface>& Soft,
	const FLinearColor& FallbackTint)
{
	if (!Bar)
	{
		return;
	}
	if (UMaterialInterface* Mat = LoadIfPresent(Soft))
	{
		FProgressBarStyle Style = Bar->GetWidgetStyle();
		Style.FillImage.SetResourceObject(Mat);
		Style.FillImage.DrawAs = ESlateBrushDrawType::Image;
		Bar->SetWidgetStyle(Style);
		Bar->SetFillColorAndOpacity(FLinearColor::White);
	}
	else
	{
		// No lab pack: a plain tinted fill. Never a grey placeholder.
		Bar->SetFillColorAndOpacity(FallbackTint);
	}
}
