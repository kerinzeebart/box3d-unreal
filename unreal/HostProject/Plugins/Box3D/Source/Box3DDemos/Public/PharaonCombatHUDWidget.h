// Copyright 2026 kerinzeebart. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PharaonCombatHUDWidget.generated.h"

class APharaonShipPawn;
class UTextBlock;
class UProgressBar;
class UMaterialInterface;

/**
 * Operation Pharaon combat HUD — a minimal, edges-only heads-up display built
 * ENTIRELY in C++ (no Blueprint asset, no UMG designer): NativeConstruct assembles
 * the widget tree with WidgetTree->ConstructWidget and NativeTick polls the ship's
 * cheap BlueprintCallable getters. Layout:
 *   - bottom-left  : "AMMO n" + thin port/starboard reload bars
 *   - bottom-right : "HULL" integrity bar + "FLOOD n L" flooding bar
 *   - top-centre   : "n kn" speed
 *   - top-right    : a 4-line event feed (newest first, each auto-expires ~6 s)
 *
 * The HUD is COSMETIC: it only reads getters and runs on engine time. It never
 * touches the Box3D sim, so its event-feed expiry using engine delta carries no
 * determinism constraint.
 *
 * Progress-bar fills are skinned with UIMaterialLab materials via null-safe soft
 * paths; where that pack is absent (CI / the HostProject test env) the bars fall
 * back to plain tinted styles. All the display logic lives in pure static helpers
 * and plain-data methods (PollGameplay / the feed API), so it is unit-testable
 * without a viewport — the Slate widgets are only written when the tree was built.
 */
UCLASS()
class BOX3DDEMOS_API UPharaonCombatHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPharaonCombatHUDWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	/** Assemble the programmatic tree before Super builds the Slate widget from
	 *  WidgetTree->RootWidget (NativeConstruct is too late — Slate is built by then). */
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** The player's ship whose numbers this HUD shows. */
	void SetTrackedShip(APharaonShipPawn* InShip) { TrackedShip = InShip; }

	/** Read the tracked ship's cheap getters into the cached values and (when the
	 *  Slate tree exists) the on-screen widgets. Safe with no tree — writes only
	 *  the widgets it actually has. Called from NativeTick; tests call it directly. */
	void PollGameplay();

	// --- Event feed (newest at index 0) --------------------------------------

	/** Push a feed line to the top; keeps at most MaxFeedLines, each armed for
	 *  EventLifeSeconds. */
	void PushEventLine(const FString& Line);

	/** Age the feed by DeltaSeconds (engine time) and drop expired lines. */
	void TickFeed(float DeltaSeconds);

	/** Live (unexpired) feed line count. */
	int32 GetActiveEventCount() const { return Events.Num(); }

	/** Feed line at Index (0 = newest); empty string if out of range. */
	FString GetFeedLine(int32 Index) const;

	// --- Delegate handlers (bound by the game mode) --------------------------

	UFUNCTION()
	void HandleOwnHullBreached(FVector WorldPoint, int32 Tier, bool bBelowWaterline);
	UFUNCTION()
	void HandleEnemyHullBreached(FVector WorldPoint, int32 Tier, bool bBelowWaterline);
	UFUNCTION()
	void HandleOwnPartFractured(FName PartName);
	UFUNCTION()
	void HandleEnemyPartFractured(FName PartName);
	UFUNCTION()
	void HandleEnemySinking(bool bSinking);
	/** Own- or enemy-ship salvage drop: pushes the Reason label ("SALVAGE IN THE
	 *  WATER" / "CARGO OVERBOARD") straight to the feed. */
	UFUNCTION()
	void HandleSalvageDropped(FName Reason);

	// --- Cached display values (updated by PollGameplay; read by tests) -------

	int32 Ammo = 0;
	float PortReloadFill = 0.0f;
	float StarboardReloadFill = 0.0f;
	float HullFill = 1.0f;
	float FloodLiters = 0.0f;
	float FloodFill = 0.0f;
	float SpeedKnots = 0.0f;

	// --- Pure display helpers (unit-testable) --------------------------------

	/** Reload gauge fill: 1 = loaded, 0 = just fired. Clamped [0,1]; a non-positive
	 *  ReloadSeconds reads as fully loaded. */
	static float ComputeReloadFill(float ReloadRemaining, float ReloadSeconds);

	/** Hull integrity fill: 1 = pristine, 0 = at/over the loss threshold. */
	static float ComputeHullFill(float HullDamage, float HullDamageThreshold);

	/** Flood gauge fill against the sinking threshold (half of total capacity):
	 *  1.0 = at the 0.5-capacity waterline. 0 when capacity is unknown (0). */
	static float ComputeFloodFill(float FloodedLiters, float TotalCapacityLiters);

	/** "HULL BREACH T2 (below waterline)" / "ENEMY BREACH T3". */
	static FString FormatBreachLine(bool bEnemy, int32 Tier, bool bBelowWaterline);

	/** "LOST: Main Mast" / "ENEMY LOST: Anchor". */
	static FString FormatPartLostLine(bool bEnemy, FName PartName);

	// --- Skinning (soft, pack-gated) -----------------------------------------

	/** Segmented reload-bar fill material (UIMaterialLab). Absent => plain style. */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|HUD")
	TSoftObjectPtr<UMaterialInterface> ReloadBarMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(
		TEXT("/Game/UIMaterialLab/Widgets/ComponentMaterials/M_UI_ProgressBar_Segmented.M_UI_ProgressBar_Segmented")));

	/** Thematic liquid-fill flooding-bar material (UIMaterialLab). Absent => plain. */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|HUD")
	TSoftObjectPtr<UMaterialInterface> FloodBarMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(
		TEXT("/Game/UIMaterialLab/Widgets/ComponentMaterials/M_UI_Liquid_Fill.M_UI_Liquid_Fill")));

	/** Seconds a feed line stays before it expires (engine time; cosmetic). */
	UPROPERTY(EditDefaultsOnly, Category = "Pharaon|HUD", meta = (ClampMin = "0.1"))
	float EventLifeSeconds = 6.0f;

	/** Feed lines kept on screen. */
	static constexpr int32 MaxFeedLines = 4;

private:
	void BuildWidgetTree();
	static UMaterialInterface* LoadIfPresent(const TSoftObjectPtr<UMaterialInterface>& Soft);
	static void SkinProgressBar(UProgressBar* Bar, const TSoftObjectPtr<UMaterialInterface>& Soft,
		const FLinearColor& FallbackTint);
	void RefreshFeedWidgets();

	TWeakObjectPtr<APharaonShipPawn> TrackedShip;

	struct FHudEvent
	{
		FString Text;
		float Remaining = 0.0f;
	};
	TArray<FHudEvent> Events; // newest at [0]

	// Slate widgets — null when the tree was not built (headless tests).
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AmmoText;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> PortReloadBar;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> StarboardReloadBar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HullText;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> HullBar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FloodText;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> FloodBar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SpeedText;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> FeedLineWidgets;
};
