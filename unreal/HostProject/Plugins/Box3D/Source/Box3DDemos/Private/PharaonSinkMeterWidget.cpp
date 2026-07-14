// Copyright 2026 kerinzeebart. All Rights Reserved.

#include "PharaonSinkMeterWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Styling/CoreStyle.h"

TSharedRef<SWidget> UPharaonSinkMeterWidget::RebuildWidget()
{
	BuildWidgetTree();
	return Super::RebuildWidget();
}

void UPharaonSinkMeterWidget::BuildWidgetTree()
{
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return; // no tree (bare NewObject in a test) or already built
	}

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SinkMeterRoot"));
	WidgetTree->RootWidget = Col;

	Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SinkLabel"));
	Label->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 12));
	Label->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.42f, 0.28f, 1.0f)));
	Label->SetJustification(ETextJustify::Center);
	Label->SetText(FText::GetEmpty());
	Col->AddChildToVerticalBox(Label);

	Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("SinkBar"));
	Bar->SetPercent(0.0f);
	{
		USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(160.0f);
		Box->SetHeightOverride(10.0f);
		Box->AddChild(Bar);
		Col->AddChildToVerticalBox(Box);
	}
}

void UPharaonSinkMeterWidget::SetFill(float Fill01)
{
	const float F = FMath::Clamp(Fill01, 0.0f, 1.0f);
	if (Bar)
	{
		Bar->SetPercent(F);
		// Amber when she first takes water, deepening to blood-red at the waterline.
		const FLinearColor Tint = FMath::Lerp(
			FLinearColor(0.96f, 0.66f, 0.20f, 1.0f), FLinearColor(0.90f, 0.12f, 0.10f, 1.0f), F);
		Bar->SetFillColorAndOpacity(Tint);
	}
	if (Label)
	{
		Label->SetText(FText::FromString(FormatSinkLabel(F)));
	}
}

FString UPharaonSinkMeterWidget::FormatSinkLabel(float Fill01)
{
	const float F = FMath::Clamp(Fill01, 0.0f, 1.0f);
	if (F <= 0.02f)
	{
		return FString();
	}
	if (F >= 1.0f)
	{
		return TEXT("FOUNDERING");
	}
	return FString::Printf(TEXT("SINKING %d%%"), FMath::RoundToInt(F * 100.0f));
}
