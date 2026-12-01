// Flash to Bang - HUD built in C++.

#include "UI/FTBHUDWidget.h"
#include "FlashtoBang.h"
#include "UI/FTBHUDStyle.h"
#include "Components/FTBArtilleryComponent.h"
#include "Components/FTBRadioTraceComponent.h"
#include "Core/FTBInterfaces.h"
#include "Core/FTBRoundConfig.h"
#include "Core/FTBWorld.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "FactoryKit/FactoryKitStyle.h"
#include "FactoryKit/FactoryFlowSubsystem.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Engine/Texture2D.h"
#include "Camera/PlayerCameraManager.h"
#include "Fonts/CompositeFont.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

#define LOCTEXT_NAMESPACE "FlashtoBang"

namespace
{
	TSet<FName> GPromptsShown;

	FLinearColor A(const FLinearColor& C, float Alpha) { return FLinearColor(C.R, C.G, C.B, C.A * Alpha); }

	void SetSize(UImage* Img, const FVector2D& Size)
	{
		if (!Img) { return; }
		FSlateBrush B = Img->GetBrush();
		B.ImageSize = Size;
		Img->SetBrush(B);
	}

	template <typename SlotT>
	SlotT* Pad(SlotT* Slot, const FMargin& M) { if (Slot) { Slot->SetPadding(M); } return Slot; }

	FText Clock(float Seconds)
	{
		const int32 S = FMath::Max(0, FMath::CeilToInt(Seconds));
		return FText::FromString(FString::Printf(TEXT("%02d:%02d"), S / 60, S % 60));
	}

	FText Metres(float M)
	{
		FNumberFormattingOptions O;
		O.MaximumFractionalDigits = 0;
		return FText::Format(LOCTEXT("MetresFmt", "{0} m"), FText::AsNumber(FMath::RoundToInt(M), &O));
	}
}

IFTBWorldQuery* UFTBHUDWidget::Query() const { return FTB::Query(this); }

IFTBObserver* UFTBHUDWidget::Observer() const
{
	const APlayerController* PC = GetOwningPlayer();
	return (PC && PC->GetPawn()) ? Cast<IFTBObserver>(PC->GetPawn()) : nullptr;
}

// ---------------------------------------------------------------------------------------------
// Factories
// ---------------------------------------------------------------------------------------------

void UFTBHUDWidget::EnsureFonts(const FSlateFontInfo& Fallback)
{
	if (bFontsBuilt) { return; }
	bFontsBuilt = true;
	const UFont* Roboto = Cast<UFont>(Fallback.FontObject);
	const FCompositeFont* RobotoComposite = Roboto ? Roboto->GetCompositeFont() : nullptr;
	auto Build = [this, RobotoComposite](const TSoftObjectPtr<UFontFace>& Ref) -> TSharedPtr<FCompositeFont>
	{
		UFontFace* Face = Ref.LoadSynchronous();
		if (!Face) { return nullptr; }
		Faces.Add(Face);
		TSharedPtr<FCompositeFont> C = MakeShared<FCompositeFont>();
		FTypefaceEntry& E = C->DefaultTypeface.Fonts.Add_GetRef(FTypefaceEntry(TEXT("Regular")));
		E.Font = FFontData(Face);
		if (RobotoComposite) { C->FallbackTypeface.Typeface = RobotoComposite->DefaultTypeface; }
		return C;
	};
	LightFont = Build(Style->RegularFace);
	MediumFont = Build(Style->BoldFace);
}

UTextBlock* UFTBHUDWidget::Txt(const FText& Text, int32 Size, const FLinearColor& Colour, EFTBHudFont Font, int32 Tracking)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetText(Text);
	FSlateFontInfo F = T->GetFont();
	EnsureFonts(F);
	const TSharedPtr<FCompositeFont>& C = Font == EFTBHudFont::Light ? LightFont : MediumFont;
	if (C.IsValid()) { F = FSlateFontInfo(C, Size, TEXT("Regular")); }
	F.Size = Size;
	F.LetterSpacing = Tracking;
	F.OutlineSettings.OutlineSize = Style->OutlineSize;
	F.OutlineSettings.OutlineColor = Style->OutlineColour;
	T->SetFont(F);
	T->SetColorAndOpacity(FSlateColor(Colour));
	T->SetShadowOffset(Style->ShadowOffset);
	T->SetShadowColorAndOpacity(Style->ShadowColour);
	return T;
}

UImage* UFTBHUDWidget::Blk(const FLinearColor& Colour, const FVector2D& Size)
{
	UImage* I = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	FSlateBrush B;
	B.DrawAs = ESlateBrushDrawType::Box;
	B.ImageSize = Size;
	I->SetBrush(B);
	I->SetColorAndOpacity(Colour);
	I->SetVisibility(ESlateVisibility::HitTestInvisible);
	return I;
}

UCanvasPanelSlot* UFTBHUDWidget::Place(UWidget* W, const FAnchors& Anchors, const FVector2D& Alignment, const FVector2D& Position)
{
	UCanvasPanelSlot* S = Root->AddChildToCanvas(W);
	if (S)
	{
		S->SetAnchors(Anchors);
		S->SetAlignment(Alignment);
		S->SetPosition(Position);
		S->SetAutoSize(true);
	}
	return S;
}

void UFTBHUDWidget::AddFade(int32 Edge, float Extent, const FLinearColor& Colour, int32 Slices, TArray<TObjectPtr<UImage>>* Out)
{
	// Nested slices (each from the edge to depth (i+1)/N): smooth falloff, no seams (Shift Supervisor AddFade).
	const int32 N = FMath::Max(1, Slices);
	const float SliceAlpha = 1.0f - FMath::Pow(1.0f - FMath::Clamp(Colour.A, 0.0f, 0.99f), 1.0f / N);
	for (int32 i = 0; i < N; ++i)
	{
		UImage* Slice = Blk(FLinearColor(Colour.R, Colour.G, Colour.B, SliceAlpha), FVector2D(4.0f));
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Slice);
		const float D = Extent * (i + 1) / N;
		switch (Edge)
		{
		case 0: S->SetAnchors(FAnchors(0, 0, 1, 0)); S->SetOffsets(FMargin(0, 0, 0, D)); break;
		case 1: S->SetAnchors(FAnchors(0, 1, 1, 1)); S->SetOffsets(FMargin(0, -D, 0, D)); break;
		case 2: S->SetAnchors(FAnchors(0, 0, 0, 1)); S->SetOffsets(FMargin(0, 0, D, 0)); break;
		case 3: S->SetAnchors(FAnchors(1, 0, 1, 1)); S->SetOffsets(FMargin(-D, 0, D, 0)); break;
		case 5: S->SetAnchors(FAnchors(0, 0.5f, 1, 0.5f)); S->SetOffsets(FMargin(0, Style->PromptBandCentre - D * 0.5f, 0, D)); break;
		default: S->SetAnchors(FAnchors(0, 0.3f, 1, 0.3f)); S->SetOffsets(FMargin(0, -D * 0.5f, 0, D)); break;
		}
		if (Out) { Out->Add(Slice); }
	}
}

UWidget* UFTBHUDWidget::Panel(UWidget* Content)
{
	// Themed (user, 2026-11-16: "theme based but it shouldn't take a lot of area"): a small olive-drab steel plate
	// hugging its content. Without the texture, only the padding is kept (the 2026-11-09 boxless look).
	if (UTexture2D* Plate = Style->PlateTexture.LoadSynchronous())
	{
		UBorder* B = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		B->SetBrush(FactoryKitStyle::BoxBrush(Plate, Style->PlateMargin));
		B->SetPadding(Style->PanelPadding);
		B->SetContent(Content);
		B->SetVisibility(ESlateVisibility::HitTestInvisible);
		return B;
	}
	UOverlay* O = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	if (UOverlaySlot* S = O->AddChildToOverlay(Content)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); S->SetPadding(Style->PanelPadding); }
	O->SetVisibility(ESlateVisibility::HitTestInvisible);
	return O;
}

UFTBHUDWidget::FTag UFTBHUDWidget::MakeTag(const FLinearColor& RuleColour)
{
	FTag T;
	T.Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	T.Text = Txt(FText::GetEmpty(), Style->LabelSize, Style->Text, EFTBHudFont::Medium, 220);
	if (UVerticalBoxSlot* S = T.Box->AddChildToVerticalBox(T.Text)) { S->SetHorizontalAlignment(HAlign_Center); }
	T.Rule = Blk(RuleColour, FVector2D(30.0f, 3.0f));
	if (UVerticalBoxSlot* S = Pad(T.Box->AddChildToVerticalBox(T.Rule), FMargin(0, 3, 0, 0))) { S->SetHorizontalAlignment(HAlign_Center); }
	// Leader stem: grows when the declutter pass pushes this tag above a neighbour, so it still points at its spot.
	T.Stem = Blk(A(RuleColour, 0.75f), FVector2D(2.0f, 0.0f));
	if (UVerticalBoxSlot* S = T.Box->AddChildToVerticalBox(T.Stem)) { S->SetHorizontalAlignment(HAlign_Center); }
	T.Box->SetVisibility(ESlateVisibility::HitTestInvisible);
	T.Box->SetRenderOpacity(0.0f);
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(T.Box))
	{
		S->SetAlignment(FVector2D(0.5f, 1.0f));
		S->SetAutoSize(true);
	}
	TagWidgets.Add(T.Box);
	return T;
}

// ---------------------------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------------------------

TSharedRef<SWidget> UFTBHUDWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
	}
	return Super::RebuildWidget();
}

void UFTBHUDWidget::BuildTree()
{
	Style = StyleAsset.LoadSynchronous();
	if (!Style)
	{
		Style = NewObject<UFTBHUDStyle>(this);
	}
	Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	BuildScrims();
	BuildDamage();
	BuildCentre();
	FixTag = MakeTag(Style->Accent);
	LeadTag = MakeTag(Style->Accent);
	BridgeTag = MakeTag(Style->Danger);
	SpottedTag = MakeTag(Style->Danger);
	for (int32 i = 0; i < 3; ++i) { PostTags.Add(MakeTag(Style->TextDim)); }
	for (int32 i = 0; i < 5; ++i) { WreckTags.Add(MakeTag(A(Style->TextDim, 0.6f))); }
	BuildTopLeft();
	BuildTopRight();
	BuildBottomRight();
	BuildLegend();
	BuildBanner();
	BuildEndScreen();
}

void UFTBHUDWidget::BuildScrims()
{
	UTexture2D* Mask = Style->BinocularMask.LoadSynchronous();
	BinocularImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	if (Mask) { BinocularImage->SetBrushFromTexture(Mask, false); }
	BinocularImage->SetColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.92f));
	BinocularImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	BinocularImage->SetRenderOpacity(0.0f);
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(BinocularImage)) { S->SetAnchors(FAnchors(0, 0, 1, 1)); S->SetOffsets(FMargin(0)); }

	FadeImage = Blk(FLinearColor(0.0f, 0.0f, 0.0f, 1.0f), FVector2D(8.0f));
	FadeImage->SetRenderOpacity(0.0f);
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(FadeImage)) { S->SetAnchors(FAnchors(0, 0, 1, 1)); S->SetOffsets(FMargin(0)); }

	AddFade(0, Style->TopScrim, Style->Scrim, 28, nullptr);
	AddFade(1, Style->BottomScrim, Style->Scrim, 28, nullptr);

	const FLinearColor V(0.85f, 0.08f, 0.06f, 0.75f);
	AddFade(2, 280.0f, V, 18, &VignetteImages);
	AddFade(3, 280.0f, V, 18, &VignetteImages);
	AddFade(0, 200.0f, V, 14, &VignetteImages);
	AddFade(1, 200.0f, V, 14, &VignetteImages);
	for (UImage* I : VignetteImages) { I->SetRenderOpacity(0.0f); }

	DimImage = Blk(FLinearColor(0.0f, 0.0f, 0.0f, Style->EndDimAlpha), FVector2D(8.0f));
	DimImage->SetRenderOpacity(0.0f);
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(DimImage)) { S->SetAnchors(FAnchors(0, 0, 1, 1)); S->SetOffsets(FMargin(0)); }
}

void UFTBHUDWidget::BuildCentre()
{
	// Reticle: four 2 px strokes around an open centre.
	const float Gap = 7.0f, Len = 11.0f;
	const FVector2D Offs[4] = { FVector2D(-(Gap + Len * 0.5f), 0), FVector2D(Gap + Len * 0.5f, 0), FVector2D(0, -(Gap + Len * 0.5f)), FVector2D(0, Gap + Len * 0.5f) };
	for (int32 i = 0; i < 4; ++i)
	{
		UImage* L = Blk(Style->Text, i < 2 ? FVector2D(Len, 2.0f) : FVector2D(2.0f, Len));
		Place(L, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), Offs[i]);
		ReticleLines.Add(L);
	}
	// Mil ticks (binoculars only): a hairline scale across the centre.
	for (int32 i = -6; i <= 6; ++i)
	{
		if (i == 0) { continue; }
		UImage* T = Blk(A(Style->Text, 0.7f), FVector2D(2.0f, (i % 3 == 0) ? 14.0f : 7.0f));
		Place(T, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.0f), FVector2D(i * 46.0f, 22.0f));
		T->SetRenderOpacity(0.0f);
		MilTicks.Add(T);
	}
	BearingText = Txt(FText::GetEmpty(), Style->LabelSize, Style->TextDim, EFTBHudFont::Medium, 200);
	Place(BearingText, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.0f), FVector2D(0.0f, 44.0f));
	// Soft dark band (gradient, no box) behind the centre prompt so it reads over bright fog.
	if (Style->PlateTexture.IsNull()) // the prompt's own plate replaces the band when themed
	{
		AddFade(5, Style->PromptBandHeight, FLinearColor(0.0f, 0.004f, 0.01f, 0.6f), 22, &PromptBand);
	}
	for (UImage* I : PromptBand) { I->SetRenderOpacity(0.0f); }
	PromptText = Txt(FText::GetEmpty(), Style->BodySize, Style->Text, EFTBHudFont::Light, 40);
	PromptText->SetJustification(ETextJustify::Center);
	PromptPanel = Panel(PromptText);
	PromptPanel->SetRenderOpacity(0.0f);
	Place(PromptPanel, FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.0f), FVector2D(0.0f, 92.0f));
}

void UFTBHUDWidget::BuildTopLeft()
{
	TopLeftBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	// Minimal HUD (user 2026-11-21: "make it more minimalistic"): each corner is one label over one value.
	ObjectiveLabel = Txt(LOCTEXT("ObjectiveLabel", "TANKS"), Style->LabelSize, Style->TextDim, EFTBHudFont::Medium, Style->LabelTracking);
	TopLeftBox->AddChildToVerticalBox(ObjectiveLabel);
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	KillsText = Txt(FText::AsNumber(0), Style->HeadlineSize, Style->Text, EFTBHudFont::Light);
	Row->AddChildToHorizontalBox(KillsText);
	KillsTotal = Txt(FText::FromString(TEXT(" / 4")), Style->BodySize, Style->TextDim, EFTBHudFont::Light);
	if (UHorizontalBoxSlot* S = Pad(Row->AddChildToHorizontalBox(KillsTotal), FMargin(4, 0, 0, 10))) { S->SetVerticalAlignment(VAlign_Bottom); }
	Pad(TopLeftBox->AddChildToVerticalBox(Row), FMargin(0, -4, 0, 2));
	// Progress line kept: it mirrors the health row in the top-right so the two clusters stay equal height.
	UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ProgressFill = Blk(Style->Accent, FVector2D(0.0f, 2.0f));
	ProgressRest = Blk(Style->Track, FVector2D(Style->ProgressWidth, 2.0f));
	Line->AddChildToHorizontalBox(ProgressFill);
	Line->AddChildToHorizontalBox(ProgressRest);
	// Equal height with the top-right plate: the line drops to the level of the health row (measured 2026-11-21: TL was
	// ~43 px shorter at 1080p).
	Pad(TopLeftBox->AddChildToVerticalBox(Line), FMargin(0, 40, 0, 0));
	UWidget* TL = Panel(TopLeftBox);
	CornerPanels.Add(TL);
	Place(TL, FAnchors(0, 0), FVector2D(0, 0), FVector2D(Style->Margin - Style->PanelPadding.Left, 22.0f));
	TL->SetRenderTransformPivot(FVector2D(0.0f, 0.0f)); TL->SetRenderScale(FVector2D(Style->CornerScale));
}

void UFTBHUDWidget::BuildTopRight()
{
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	EtaLabel = Txt(LOCTEXT("EtaLabel", "BRIDGE"), Style->LabelSize, Style->TextDim, EFTBHudFont::Medium, Style->LabelTracking);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(EtaLabel)) { S->SetHorizontalAlignment(HAlign_Right); }
	EtaText = Txt(FText::FromString(TEXT("01:30")), Style->HeadlineSize, Style->Text, EFTBHudFont::Light);
	if (UVerticalBoxSlot* S = Pad(Col->AddChildToVerticalBox(EtaText), FMargin(0, -4, 0, 0))) { S->SetHorizontalAlignment(HAlign_Right); }
	// Health: a labelled row of pips, one per hit the observer can take.
	HealthRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	HealthLabel = Txt(LOCTEXT("HealthLabel", "HEALTH"), Style->LabelSize, Style->TextDim, EFTBHudFont::Medium, Style->LabelTracking);
	if (UHorizontalBoxSlot* S = HealthRow->AddChildToHorizontalBox(HealthLabel)) { S->SetVerticalAlignment(VAlign_Center); }
	for (int32 i = 0; i < 5; ++i)
	{
		UImage* Pip = Blk(Style->Text, FVector2D(22.0f, 9.0f)); // was 30x12 (user 2026-11-21: "just resize HUD")
		if (UHorizontalBoxSlot* S = Pad(HealthRow->AddChildToHorizontalBox(Pip), FMargin(i == 0 ? 12.0f : 5.0f, 0, 0, 0))) { S->SetVerticalAlignment(VAlign_Center); }
		HealthPips.Add(Pip);
	}
	// Health bar stays (user 2026-11-21: "give a health bar"); a lasting red edge also marks a wounded observer.
	if (UVerticalBoxSlot* S = Pad(Col->AddChildToVerticalBox(HealthRow), FMargin(0, 2, 0, 0))) { S->SetHorizontalAlignment(HAlign_Right); }
	UWidget* TR = Panel(Col);
	CornerPanels.Add(TR);
	Place(TR, FAnchors(1, 0), FVector2D(1, 0), FVector2D(-(Style->Margin - Style->PanelPadding.Right), 22.0f));
	TR->SetRenderTransformPivot(FVector2D(1.0f, 0.0f)); TR->SetRenderScale(FVector2D(Style->CornerScale));
}

void UFTBHUDWidget::BuildBottomRight()
{
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	WatchText = Txt(FText::FromString(TEXT("0.00 s")), Style->HeadlineSize, Style->TextDim, EFTBHudFont::Light);
	WatchText->SetJustification(ETextJustify::Right);
	if (UVerticalBoxSlot* S = Col->AddChildToVerticalBox(WatchText)) { S->SetHorizontalAlignment(HAlign_Fill); }
	RangeText = Txt(FText::GetEmpty(), Style->BodySize, Style->TextDim, EFTBHudFont::Light, 40);
	RangeText->SetJustification(ETextJustify::Right);
	if (UVerticalBoxSlot* S = Pad(Col->AddChildToVerticalBox(RangeText), FMargin(0, -6, 0, 14))) { S->SetHorizontalAlignment(HAlign_Fill); }

	UOverlay* Chip = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	ChipPlate = Blk(FLinearColor::Transparent, FVector2D(40.0f, 26.0f)); // spacer only: no plate is drawn
	FWidgetTransform Shear;
	Shear.Shear = FVector2D(Style->ChipShear, 0.0f);
	ChipPlate->SetRenderTransform(Shear);
	if (UOverlaySlot* S = Chip->AddChildToOverlay(ChipPlate)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }
	ChipText = Txt(FText::GetEmpty(), Style->LabelSize, Style->Text, EFTBHudFont::Medium, 150);
	ChipText->SetJustification(ETextJustify::Right);
	if (UOverlaySlot* S = Chip->AddChildToOverlay(ChipText)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Center); S->SetPadding(FMargin(0, 3)); }
	BatteryText = Txt(FText::GetEmpty(), Style->LabelSize, Style->TextDim, EFTBHudFont::Medium, Style->LabelTracking);
	// Minimal HUD (user 2026-11-21): no third corner cluster. The stopwatch is a small transient plate at bottom centre
	// (the kit key flash is off in play, so the slot is free), shown only while timing and for a moment after a fix.
	// The post chip and battery line are gone: TRACED and "Battery reloading" already arrive as banner / prompt, and the
	// fix range sits on the fix tag in the world.
	WatchText->SetJustification(ETextJustify::Center);
	RangeText->SetJustification(ETextJustify::Center);
	Chip->SetVisibility(ESlateVisibility::Collapsed);
	USizeBox* Fixed = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Fixed->SetMinDesiredWidth(Style->BottomRightMinWidth * 0.6f);
	Fixed->SetContent(Col);
	WatchPanel = Panel(Fixed);
	WatchPanel->SetRenderOpacity(0.0f);
	Place(WatchPanel, FAnchors(0.5f, 1.0f), FVector2D(0.5f, 1.0f), FVector2D(0.0f, -28.0f));
	WatchPanel->SetRenderTransformPivot(FVector2D(0.5f, 1.0f)); WatchPanel->SetRenderScale(FVector2D(Style->CornerScale));
}

void UFTBHUDWidget::BuildLegend()
{
	struct FRowDef { FName Id; FText Key; FText Label; };
	const TArray<FRowDef> Rows = {
		{ FTB::KeyWatch, LOCTEXT("KeySpace", "SPACE"), LOCTEXT("LegWatch", "Time the flash") },
		{ FTB::KeyFire, LOCTEXT("KeyLMB", "LMB"), LOCTEXT("LegFire", "Call fire") },
		{ FTB::KeyBinoculars, LOCTEXT("KeyRMB", "RMB"), LOCTEXT("LegBino", "Binoculars") },
		{ FTB::KeyPost, LOCTEXT("KeyPosts", "1  2  3"), LOCTEXT("LegPost", "Change post") },
	};
	LegendBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	for (const FRowDef& R : Rows)
	{
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		USizeBox* KeyCol = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		KeyCol->SetWidthOverride(Style->LegendKeyWidth);
		UTextBlock* Key = Txt(R.Key, Style->LabelSize, Style->Text, EFTBHudFont::Medium, 160);
		KeyCol->SetContent(Key);
		if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(KeyCol)) { S->SetVerticalAlignment(VAlign_Center); }
		UTextBlock* Label = Txt(R.Label, Style->BodySize, Style->TextDim, EFTBHudFont::Light, 20);
		if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(Label)) { S->SetVerticalAlignment(VAlign_Center); }
		Pad(LegendBox->AddChildToVerticalBox(Line), FMargin(0, 1));
		Legend.Add({ R.Id, Key, Label, 0.0f });
	}
	UWidget* BL = Panel(LegendBox);
	CornerPanels.Add(BL);
	Place(BL, FAnchors(0, 1), FVector2D(0, 1), FVector2D(Style->Margin - Style->PanelPadding.Left, -28.0f));
	// Controls live on the start screen only (design guide C7 / 2.5.16); in play the kit's key flash and the centre
	// prompt name the next key. Kept built (pulses stay harmless) but not shown, so the HUD stays small.
	BL->SetVisibility(ESlateVisibility::Collapsed);
}

void UFTBHUDWidget::BuildBanner()
{
	AddFade(4, 230.0f, FLinearColor(0.0f, 0.004f, 0.01f, 0.55f), 26, &BannerBand);
	BannerBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	BannerTitle = Txt(FText::GetEmpty(), Style->HeadlineSize, Style->Text, EFTBHudFont::Medium, 300);
	BannerTitle->SetJustification(ETextJustify::Center);
	BannerRule = Blk(Style->Accent, FVector2D(56.0f, 2.0f));
	BannerSub = Txt(FText::GetEmpty(), Style->BodySize, Style->Text, EFTBHudFont::Light, 30);
	BannerSub->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* S = BannerBox->AddChildToVerticalBox(BannerTitle)) { S->SetHorizontalAlignment(HAlign_Center); }
	if (UVerticalBoxSlot* S = Pad(BannerBox->AddChildToVerticalBox(BannerRule), FMargin(0, 6, 0, 10))) { S->SetHorizontalAlignment(HAlign_Center); }
	if (UVerticalBoxSlot* S = BannerBox->AddChildToVerticalBox(BannerSub)) { S->SetHorizontalAlignment(HAlign_Center); }
	BannerBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	Place(BannerBox, FAnchors(0.5f, 0.3f), FVector2D(0.5f, 0.5f), FVector2D::ZeroVector);
}

void UFTBHUDWidget::BuildDamage()
{
	// Full-screen red hurt flash (above the scene, under the corner plates built later).
	HurtFlash = Blk(FLinearColor(0.75f, 0.04f, 0.02f, 0.38f), FVector2D(8.0f));
	HurtFlash->SetRenderOpacity(0.0f);
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(HurtFlash)) { S->SetAnchors(FAnchors(0, 0, 1, 1)); S->SetOffsets(FMargin(0)); }

	// Edge arrow toward the tank that fired at you: a chevron of two strokes, rotated to point at it.
	ShooterArrow = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	ShooterArrow->SetVisibility(ESlateVisibility::HitTestInvisible);
	const float Len = 44.0f, Thick = 9.0f, Angle = 38.0f;
	const float Dy = 0.5f * Len * FMath::Sin(FMath::DegreesToRadians(Angle));
	for (int32 Layer = 0; Layer < 2; ++Layer)
	{
		for (int32 i = 0; i < 2; ++i)
		{
			// Dark under-stroke first, so the arrow reads on bright sky and on dark ground.
			const bool bShadow = Layer == 0;
			UImage* Bar = Blk(bShadow ? FLinearColor(0.0f, 0.0f, 0.0f, 0.55f) : Style->Danger, bShadow ? FVector2D(Len + 6.0f, Thick + 6.0f) : FVector2D(Len, Thick));
			if (UOverlaySlot* S = ShooterArrow->AddChildToOverlay(Bar)) { S->SetHorizontalAlignment(HAlign_Center); S->SetVerticalAlignment(VAlign_Center); }
			FWidgetTransform T;
			T.Translation = FVector2D(0.0f, i == 0 ? -Dy : Dy);
			T.Angle = i == 0 ? Angle : -Angle;
			Bar->SetRenderTransform(T);
		}
	}
	ShooterArrow->SetRenderOpacity(0.0f);
	ShooterArrow->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	if (UCanvasPanelSlot* S = Root->AddChildToCanvas(ShooterArrow))
	{
		S->SetAnchors(FAnchors(0, 0));
		S->SetAlignment(FVector2D(0.5f, 0.5f));
		S->SetAutoSize(true);
	}
}

void UFTBHUDWidget::BuildEndScreen()
{
	// The end report is a field message on paper (2.5.16): a rubber-stamp headline, the story line, shell icons as the
	// rating, the log stats, and an olive canvas tag for the restart key. Ink text carries no drop shadow.
	auto Ink = [](UTextBlock* T, const FLinearColor& C) { T->SetColorAndOpacity(FSlateColor(C)); T->SetShadowColorAndOpacity(FLinearColor::Transparent); return T; };
	EndBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	EndHeader = Ink(Txt(LOCTEXT("EndHeader", "FIELD MESSAGE   ·   OBSERVER TO BATTERY"), Style->LabelSize, Style->InkDim, EFTBHudFont::Medium, Style->LabelTracking), Style->InkDim);
	EndTitle = Ink(Txt(FText::GetEmpty(), Style->HeadlineSize, Style->Stamp, EFTBHudFont::Medium, 360), Style->Stamp);
	EndTitle->SetRenderTransform(FWidgetTransform(FVector2D::ZeroVector, FVector2D(1.0f), FVector2D::ZeroVector, Style->StampAngle));
	EndReason = Ink(Txt(FText::GetEmpty(), Style->BodySize, Style->Ink, EFTBHudFont::Light, 20), Style->Ink);
	EndStats = Ink(Txt(FText::GetEmpty(), Style->LabelSize, Style->InkDim, EFTBHudFont::Medium, Style->LabelTracking), Style->InkDim);
	UHorizontalBox* Rating = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTexture2D* ShellTex = Style->ShellIconTexture.LoadSynchronous();
	for (int32 K = 0; K < 3; ++K)
	{
		UImage* I = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		FSlateBrush B;
		if (ShellTex) { B.SetResourceObject(ShellTex); }
		B.ImageSize = Style->ShellIconSize;
		I->SetBrush(B);
		I->SetColorAndOpacity(Style->ShellEmpty);
		Pad(Rating->AddChildToHorizontalBox(I), FMargin(7.0f, 0.0f));
		RatingIcons.Add(I);
	}
	EndPrompt = Txt(LOCTEXT("EndPrompt", "R    Back to the posts"), Style->BodySize, Style->Text, EFTBHudFont::Medium, 80);
	UWidget* PromptHolder = EndPrompt;
	if (UTexture2D* TagTex = Style->TagTexture.LoadSynchronous())
	{
		UBorder* Tag = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Tag->SetBrush(FactoryKitStyle::BoxBrush(TagTex, Style->TagMargin));
		Tag->SetPadding(Style->TagPadding);
		Tag->SetContent(EndPrompt);
		PromptHolder = Tag;
	}
	const TPair<UWidget*, FMargin> Parts[] = {
		{ EndHeader.Get(), FMargin(0, 0, 0, 18) }, { EndTitle.Get(), FMargin(0) }, { EndReason.Get(), FMargin(0, 12, 0, 18) },
		{ Rating, FMargin(0, 0, 0, 16) }, { EndStats.Get(), FMargin(0, 0, 0, 26) }, { PromptHolder, FMargin(0) } };
	for (const TPair<UWidget*, FMargin>& P : Parts)
	{
		if (UVerticalBoxSlot* S = EndBox->AddChildToVerticalBox(P.Key)) { S->SetHorizontalAlignment(HAlign_Center); S->SetPadding(P.Value); }
	}
	UWidget* Card = EndBox;
	if (UTexture2D* PaperTex = Style->PaperTexture.LoadSynchronous())
	{
		UBorder* Paper = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Paper->SetBrush(FactoryKitStyle::BoxBrush(PaperTex, Style->PaperMargin));
		Paper->SetPadding(Style->PaperPadding);
		Paper->SetContent(EndBox);
		Card = Paper;
	}
	else
	{
		EndHeader->SetColorAndOpacity(FSlateColor(Style->TextDim));
		EndReason->SetColorAndOpacity(FSlateColor(Style->Text));
		EndStats->SetColorAndOpacity(FSlateColor(Style->TextDim));
	}
	EndCard = Card;
	EndCard->SetVisibility(ESlateVisibility::HitTestInvisible);
	EndCard->SetRenderOpacity(0.0f);
	Place(EndCard, FAnchors(0.5f, 0.47f), FVector2D(0.5f, 0.5f), FVector2D::ZeroVector);
}

// ---------------------------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------------------------

void UFTBHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (bBound) { return; }
	UFTBEventHub* Hub = FTB::Hub(this);
	if (!Hub) { return; }
	Hub->OnStateChanged.AddDynamic(this, &UFTBHUDWidget::HandleState);
	Hub->OnCountdown.AddDynamic(this, &UFTBHUDWidget::HandleCountdown);
	Hub->OnFlash.AddDynamic(this, &UFTBHUDWidget::HandleFlash);
	Hub->OnBoom.AddDynamic(this, &UFTBHUDWidget::HandleBoom);
	Hub->OnWatch.AddDynamic(this, &UFTBHUDWidget::HandleWatch);
	Hub->OnFixPlotted.AddDynamic(this, &UFTBHUDWidget::HandleFix);
	Hub->OnShellCalled.AddDynamic(this, &UFTBHUDWidget::HandleShellCalled);
	Hub->OnShellImpact.AddDynamic(this, &UFTBHUDWidget::HandleImpact);
	Hub->OnTankKilled.AddDynamic(this, &UFTBHUDWidget::HandleKill);
	Hub->OnPostTraced.AddDynamic(this, &UFTBHUDWidget::HandleTraced);
	Hub->OnPostChanged.AddDynamic(this, &UFTBHUDWidget::HandlePost);
	Hub->OnInput.AddDynamic(this, &UFTBHUDWidget::HandleInput);
	Hub->OnPrompt.AddDynamic(this, &UFTBHUDWidget::HandlePrompt);
	Hub->OnVignette.AddDynamic(this, &UFTBHUDWidget::HandleVignette);
	Hub->OnCounterBatteryFired.AddDynamic(this, &UFTBHUDWidget::HandleCounterBatteryFired);
	Hub->OnObserverHit.AddDynamic(this, &UFTBHUDWidget::HandleObserverHit);
	bBound = true;
}

void UFTBHUDWidget::NativeDestruct()
{
	if (UFTBEventHub* Hub = FTB::Hub(this))
	{
		Hub->OnStateChanged.RemoveAll(this); Hub->OnCountdown.RemoveAll(this); Hub->OnFlash.RemoveAll(this); Hub->OnBoom.RemoveAll(this);
		Hub->OnWatch.RemoveAll(this); Hub->OnFixPlotted.RemoveAll(this); Hub->OnShellCalled.RemoveAll(this); Hub->OnShellImpact.RemoveAll(this);
		Hub->OnTankKilled.RemoveAll(this); Hub->OnPostTraced.RemoveAll(this); Hub->OnPostChanged.RemoveAll(this); Hub->OnInput.RemoveAll(this);
		Hub->OnPrompt.RemoveAll(this); Hub->OnVignette.RemoveAll(this);
		Hub->OnCounterBatteryFired.RemoveAll(this); Hub->OnObserverHit.RemoveAll(this);
	}
	bBound = false;
	Super::NativeDestruct();
}

void UFTBHUDWidget::ShowBanner(const FText& Title, const FText& Sub, const FLinearColor& Colour, float Seconds)
{
	BannerTitle->SetText(Title);
	BannerTitle->SetColorAndOpacity(FSlateColor(Style->Text));
	BannerRule->SetColorAndOpacity(Colour);
	BannerSub->SetText(Sub);
	BannerTime = 0.0f;
	BannerDuration = Seconds;
}

void UFTBHUDWidget::ShowPrompt(const FText& Text, float Seconds, bool bOnceKey, FName OnceId)
{
	if (bOnceKey)
	{
		if (GPromptsShown.Contains(OnceId)) { return; }
		GPromptsShown.Add(OnceId);
	}
	// Prompts yield to an active banner (no overlap).
	PromptText->SetText(Text);
	PromptTime = 0.0f;
	PromptDuration = Seconds;
}

void UFTBHUDWidget::HandleState(EFTBState NewState, EFTBState OldState)
{
	StateAge = 0.0f;
	if (NewState == EFTBState::Active)
	{
		ShowBanner(LOCTEXT("Go", "GO"), FText::GetEmpty(), Style->Accent, 0.9f);
	}
	if (NewState == EFTBState::Victory || NewState == EFTBState::Defeat)
	{
		BannerDuration = 0.0f;
		PromptDuration = 0.0f;
		const IFTBWorldQuery* Q = Query();
		const bool bWin = NewState == EFTBState::Victory;
		EndTitle->SetText(bWin ? LOCTEXT("WinTitle", "COLUMN STOPPED") : (Q && Q->FTB_GetDefeatReason() == EFTBDefeatReason::PostHit ? LOCTEXT("PostTitle", "POST HIT") : LOCTEXT("BridgeTitle", "THEY CROSSED")));
		const bool bPaper = !Style->PaperTexture.IsNull();
		EndTitle->SetColorAndOpacity(FSlateColor(bPaper ? (bWin ? Style->StampWin : Style->Stamp) : (bWin ? Style->Text : Style->Danger)));
		// Rating in shells: a clean win with no wasted calls earns three; a defeat earns one per pair of tanks stopped.
		int32 Shells = 1;
		if (Q)
		{
			const int32 Wasted = FMath::Max(0, Q->FTB_GetCalls() - Q->FTB_GetKills());
			Shells = bWin ? (Wasted == 0 ? 3 : (Wasted <= 2 ? 2 : 1)) : FMath::Clamp(Q->FTB_GetKills() / 2, 0, 2);
		}
		for (int32 K = 0; K < RatingIcons.Num(); ++K)
		{
			RatingIcons[K]->SetColorAndOpacity(K < Shells ? Style->Brass : Style->ShellEmpty);
		}
		FText Reason = LOCTEXT("WinReason", "The bridge holds. The town is safe.");
		if (!bWin)
		{
			Reason = (Q && Q->FTB_GetDefeatReason() == EFTBDefeatReason::PostHit)
				? LOCTEXT("PostReason", "They traced your radio and their shells found you. Move after two calls.")
				: LOCTEXT("BridgeReason", "A tank reached the bridge. Lead the shells further ahead.");
		}
		EndReason->SetText(Reason);
		if (Q)
		{
			// Every stat is labelled and reads the same source as the HUD (reviewer 2026-11-21: "the final stat card time
			// says 1:13, but the hud bridge time says 0:38"): the card showed unlabelled elapsed play time next to the HUD's
			// bridge countdown. The time stat is now the bridge clock itself, frozen at the end.
			const float Best = Q->FTB_GetBestFixErrorM();
			const bool bCrossed = !bWin && Q->FTB_GetDefeatReason() != EFTBDefeatReason::PostHit;
			const float Shown = EtaShown >= 0.0f ? EtaShown : Q->FTB_GetBridgeEta(); // the HUD clock's last in-play value
			const FText Bridge = Clock(bCrossed ? 0.0f : Shown);
			EndStats->SetText(FText::Format(LOCTEXT("EndStats", "{0} / {1} TANKS    {2} CALLS    BRIDGE {3}    BEST FIX {4}"),
				FText::AsNumber(Q->FTB_GetKills()), FText::AsNumber(Q->FTB_GetKillsToWin()), FText::AsNumber(Q->FTB_GetCalls()),
				Bridge, Best >= 0.0f ? FText::Format(LOCTEXT("FixOff", "{0} OFF"), Metres(Best)) : LOCTEXT("NoFix", "NONE")));
			UE_LOG(LogFTB, Log, TEXT("[FTB] End card: %s | HUD bridge %s (true ETA %.1f s), kills %d/%d, calls %d, best fix err %.1f m"),
				*EndStats->GetText().ToString(), *Clock(bCrossed ? 0.0f : Shown).ToString(), Q->FTB_GetBridgeEta(), Q->FTB_GetKills(), Q->FTB_GetKillsToWin(), Q->FTB_GetCalls(), Best);
		}
	}
}

void UFTBHUDWidget::HandleCountdown(int32 SecondsLeft) {}

void UFTBHUDWidget::HandleFlash(const FFTBFlashEvent& Flash)
{
	const IFTBWorldQuery* Q = Query();
	if (!Q || Q->FTB_GetState() != EFTBState::Active || !Flash.bVisible) { return; }
	LastVisibleFlash = FTB::Now(this);
	if (!bWatchRunning)
	{
		ShowPrompt(LOCTEXT("PromptFlash", "Flash   ·   SPACE starts the watch"), Style->PromptSeconds, true, TEXT("FirstFlash"));
	}
}

void UFTBHUDWidget::HandleBoom(const FFTBFlashEvent& Flash)
{
	const IFTBWorldQuery* Q = Query();
	if (Q && Q->FTB_GetState() == EFTBState::Active && !Flash.bVisible && !bWatchRunning)
	{
		ShowPrompt(LOCTEXT("PromptSmoke", "Boom with no flash   ·   smoke is hiding it"), Style->PromptSeconds, true, TEXT("Smoke"));
	}
}

void UFTBHUDWidget::HandleWatch(bool bRunning, float Delay, float Range)
{
	bWatchRunning = bRunning;
	WatchFlashAlpha = 1.0f;
	if (bRunning) { WatchStartTime = FTB::Now(this); }
	if (bRunning)
	{
		ShowPrompt(LOCTEXT("PromptBoom", "Wait for the boom   ·   SPACE stops it"), Style->PromptSeconds, true, TEXT("WaitBoom"));
	}
	else if (Range > 0.0f)
	{
		LastDelay = Delay;
		LastRange = Range;
		WatchHold = 2.6f; // the result stays readable a moment, then the plate leaves
	}
}

void UFTBHUDWidget::HandleFix(const FFTBFix& Fix)
{
	LastFix = Fix;
	if (Fix.bOnRoad)
	{
		ShowPrompt(LOCTEXT("PromptLead", "Put the cross on the LEAD ring   ·   click to call fire"), Style->PromptSeconds + 0.6f, true, TEXT("FirstFix"));
	}
	else
	{
		ShowPrompt(LOCTEXT("PromptOffRoad", "Fix is off the road   ·   time the next flash"), Style->PromptSeconds, true, TEXT("OffRoad"));
	}
	if (const IFTBWorldQuery* Q = Query())
	{
		TArray<FVector> Wrecks;
		Q->FTB_GetWrecks(Wrecks);
		for (const FVector& W : Wrecks)
		{
			if (FVector::Dist2D(W, Fix.Location) < 6000.0f)
			{
				ShowPrompt(LOCTEXT("PromptCookOff", "That flash was a burning wreck   ·   it is already dead"), Style->PromptSeconds, true, TEXT("CookOffFix"));
				break;
			}
		}
	}
}

void UFTBHUDWidget::HandleShellCalled(const FFTBShell& Shell)
{
	// The fix and its LEAD were used by this call; only the shell's own ring and countdown stay.
	LastFix.bValid = false;
	// The "put the cross on the LEAD ring" hint is done: let it fade now.
	PromptDuration = FMath::Min(PromptDuration, PromptTime + 0.3f);
	FShellTag* Free = nullptr;
	for (FShellTag& T : ShellTags) { if (!T.bUsed) { Free = &T; break; } }
	if (!Free)
	{
		Free = &ShellTags.AddDefaulted_GetRef();
		Free->Tag = MakeTag(Style->Accent);
	}
	Free->Id = Shell.Id;
	Free->Target = Shell.Target;
	Free->ImpactTime = Shell.ImpactTime;
	Free->bUsed = true;
}

void UFTBHUDWidget::HandleImpact(FVector Location, bool bKill)
{
	for (FShellTag& T : ShellTags)
	{
		if (T.bUsed && FTB::Now(this) >= T.ImpactTime - 0.05f)
		{
			T.bUsed = false;
			T.Tag.Box->SetRenderOpacity(0.0f);
		}
	}
}

void UFTBHUDWidget::HandleKill(FVector Location, int32 Kills)
{
	KillPop = 1.0f;
	FPopup* Free = nullptr;
	for (FPopup& P : Popups) { if (!P.bUsed) { Free = &P; break; } }
	if (!Free)
	{
		Free = &Popups.AddDefaulted_GetRef();
		Free->Tag = MakeTag(Style->Accent);
	}
	Free->Location = Location + FVector(0, 0, 900);
	Free->Age = 0.0f;
	Free->bUsed = true;
	Free->Tag.Text->SetText(LOCTEXT("PlusOne", "+1"));
	const IFTBWorldQuery* Q = Query();
	const int32 Left = Q ? Q->FTB_GetKillsToWin() - Kills : 0;
	if (Left > 0)
	{
		KillBannerBase = Left == 1 ? LOCTEXT("OneMore", "One more") : FText::Format(LOCTEXT("NMore", "{0} more"), FText::AsNumber(Left));
		KillBannerAt = FTB::Now(this);
		ShowBanner(LOCTEXT("TankDown", "TANK DOWN"), KillBannerBase, Style->Accent, Style->EventBannerSeconds);
	}
}

void UFTBHUDWidget::HandleTraced(int32 PostIndex, float Trace, bool bTraced)
{
	ShowBanner(LOCTEXT("Traced", "TRACED"), LOCTEXT("TracedSub", "They heard your radio   ·   move   1  2  3"), Style->Danger, 2.2f);
	PostTagsUntil = FTB::Now(this) + 6.0f;
}

void UFTBHUDWidget::HandlePost(int32 PostIndex, bool bRunning)
{
	PostTagsUntil = FTB::Now(this) + (bRunning ? 8.0f : 1.5f);
}

void UFTBHUDWidget::HandleInput(FName KeyId, bool bSimulated)
{
	SinceInput = 0.0f;
	for (FLegendRow& R : Legend)
	{
		if (R.Id == KeyId) { R.Lit = 1.0f; }
	}
}

void UFTBHUDWidget::HandlePrompt(FName PromptId)
{
	const float Now = FTB::Now(this);
	if (Now - LastPromptRepeat < 1.2f) { return; }
	LastPromptRepeat = Now;
	if (PromptId == FTB::PromptCantTimeRunning) { ShowPrompt(LOCTEXT("PromptRunning", "Not while running"), 1.4f, false, NAME_None); }
	else if (PromptId == FTB::PromptReloading) { ShowPrompt(LOCTEXT("PromptReload", "Battery reloading"), 1.4f, false, NAME_None); }
	else if (PromptId == FTB::PromptNoTarget) { ShowPrompt(LOCTEXT("PromptNoTarget", "Aim at the ground"), 1.4f, false, NAME_None); }
	else if (PromptId == FTB::PromptTooShort) { ShowPrompt(LOCTEXT("PromptShort", "Too quick   ·   wait for the boom"), 1.6f, false, NAME_None); }
}

void UFTBHUDWidget::HandleVignette(float Strength, FLinearColor Colour)
{
	Vignette = FMath::Max(Vignette, Strength);
}

void UFTBHUDWidget::HandleCounterBatteryFired(AActor* InShooter, FVector Impact, bool bLethal)
{
	if (!InShooter) { return; }
	Shooter = InShooter;
	const IFTBWorldQuery* Q = Query();
	const float Flight = Q && Q->FTB_GetConfig() ? Q->FTB_GetConfig()->CounterBatteryFlightSeconds : 3.2f;
	SpottedUntil = FMath::Max(SpottedUntil, FTB::Now(this) + Flight + 2.5f);
}

void UFTBHUDWidget::HandleObserverHit(int32 Health, int32 MaxHealth, FVector Impact, AActor* InShooter)
{
	HurtAlpha = 1.0f;
	HealthHit = 1.0f;
	Vignette = 1.0f;
	if (InShooter)
	{
		Shooter = InShooter;
		SpottedUntil = FMath::Max(SpottedUntil, FTB::Now(this) + 3.0f);
	}
	if (Health > 0)
	{
		ShowBanner(LOCTEXT("HitTitle", "HIT"), Health == 1 ? LOCTEXT("HitLast", "One more and the post is lost   ·   move") : LOCTEXT("HitSub", "Shrapnel   ·   get off this post"), Style->Danger, 2.0f);
	}
}

// ---------------------------------------------------------------------------------------------
// Per frame
// ---------------------------------------------------------------------------------------------

void UFTBHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!bBound) { NativeConstruct(); }
	// FactoryKit: the start screen and fly-in own the screen; the HUD waits (opacity, so it keeps ticking).
	const UFactoryFlowSubsystem* Flow = UFactoryFlowSubsystem::Get(this);
	const bool bFlowOpening = Flow && (Flow->GetState() == EFactoryFlowState::Menu || Flow->GetState() == EFactoryFlowState::Intro);
	SetRenderOpacity(bFlowOpening ? 0.0f : 1.0f);
	if (bFlowOpening)
	{
		StateAge = 0.0f;
		return;
	}
	StateAge += InDeltaTime;
	SinceInput += InDeltaTime;
	UpdateReadouts(InDeltaTime);
	UpdateBanner(InDeltaTime);
	UpdateTags(InDeltaTime);
	UpdateFeedback(InDeltaTime);
}

void UFTBHUDWidget::UpdateReadouts(float Dt)
{
	const IFTBWorldQuery* Q = Query();
	IFTBObserver* O = Observer();
	if (!Q) { return; }
	const EFTBState State = Q->FTB_GetState();
	const bool bEnd = State == EFTBState::Victory || State == EFTBState::Defeat;
	const float Corner = bEnd ? FMath::Max(0.0f, 1.0f - StateAge / Style->FadeSeconds) : 1.0f;

	// Kills.
	const int32 Kills = Q->FTB_GetKills();
	const int32 Need = FMath::Max(1, Q->FTB_GetKillsToWin());
	KillsText->SetText(FText::AsNumber(Kills));
	KillsText->SetRenderScale(FVector2D(1.0f + 0.14f * KillPop));
	KillsTotal->SetText(FText::FromString(FString::Printf(TEXT(" / %d"), Need)));
	const float Frac = FMath::Clamp(static_cast<float>(Kills) / Need, 0.0f, 1.0f);
	SetSize(ProgressFill, FVector2D(Style->ProgressWidth * Frac, 2.0f));
	SetSize(ProgressRest, FVector2D(Style->ProgressWidth * (1.0f - Frac), 2.0f));
	for (UWidget* P : CornerPanels) { P->SetRenderOpacity(Corner); }

	// Bridge ETA: calm until the last 15 s.
	// The clock is the lead live tank's time to the bridge, so killing the lead tank pushes it back (user 2026-11-22: "you
	// can't match up the timings?" - 00:55 jumped to 01:14 on the winning kill). In play a jump is named on the kill
	// banner ("+19 s to the bridge") and the clock flashes; at the end the clock freezes at its last in-play value.
	const float TrueEta = Q->FTB_GetBridgeEta();
	if (State == EFTBState::Active)
	{
		if (EtaShown >= 0.0f && TrueEta > EtaShown + 2.0f)
		{
			EtaGainPop = 1.0f;
			UE_LOG(LogFTB, Log, TEXT("[FTB] Bridge clock pushed back %s -> %s (lead tank down)"), *Clock(EtaShown).ToString(), *Clock(TrueEta).ToString());
			if (KillBannerAt > 0.0f && FTB::Now(this) - KillBannerAt < 1.0f)
			{
				BannerSub->SetText(FText::Format(LOCTEXT("KillGain", "{0}   ·   +{1} s to the bridge"), KillBannerBase, FText::AsNumber(FMath::RoundToInt(TrueEta - EtaShown))));
			}
		}
		EtaShown = TrueEta;
	}
	else if (!bEnd)
	{
		EtaShown = TrueEta;
	}
	EtaGainPop = FMath::Max(0.0f, EtaGainPop - Dt * 1.2f);
	const float Eta = EtaShown >= 0.0f ? EtaShown : TrueEta;
	EtaText->SetText(Clock(Eta));
	const bool bUrgent = State == EFTBState::Active && Eta <= 15.0f;
	EtaText->SetColorAndOpacity(FSlateColor(FMath::Lerp(bUrgent ? Style->Danger : Style->Text, Style->Accent, EtaGainPop)));
	EtaText->SetRenderTransformPivot(FVector2D(1.0f, 0.5f));
	EtaText->SetRenderScale(FVector2D(1.0f + 0.12f * EtaGainPop));

	// Health pips: full ones in text colour, lost ones as empty track; the pip just lost flashes, the row jolts.
	HealthHit = FMath::Max(0.0f, HealthHit - Dt * 1.2f);
	const int32 MaxHp = FMath::Clamp(Q->FTB_GetMaxHealth(), 1, HealthPips.Num());
	const int32 Hp = FMath::Clamp(Q->FTB_GetHealth(), 0, MaxHp);
	const float LowPulse = (Hp == 1 && State == EFTBState::Active) ? 0.5f + 0.5f * FMath::Sin(StateAge * 6.0f) : 0.0f;
	for (int32 i = 0; i < HealthPips.Num(); ++i)
	{
		UImage* Pip = HealthPips[i];
		Pip->SetVisibility(i < MaxHp ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		const bool bFull = i < Hp;
		const bool bJustLost = !bFull && HealthHit > 0.0f;
		FLinearColor C = bFull ? FMath::Lerp(Style->Text, Style->Accent, LowPulse) : Style->Track;
		if (bJustLost) { C = FMath::Lerp(Style->Track, Style->Accent, HealthHit); }
		Pip->SetColorAndOpacity(C);
		Pip->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		Pip->SetRenderScale(FVector2D(1.0f + (bJustLost ? 0.35f * HealthHit : 0.0f)));
	}
	const float Jolt = HealthHit * HealthHit * 7.0f;
	HealthRow->SetRenderTranslation(FVector2D(FMath::Sin(StateAge * 70.0f) * Jolt, 0.0f));
	HealthLabel->SetColorAndOpacity(FSlateColor(FMath::Lerp(Style->TextDim, Style->Text, FMath::Max(HealthHit, LowPulse))));

	// Stopwatch + range.
	WatchFlashAlpha = FMath::Max(0.0f, WatchFlashAlpha - Dt * 4.0f);
	const APawn* Pawn = GetOwningPlayer() ? GetOwningPlayer()->GetPawn() : nullptr;
	float Running = 0.0f;
	if (O && O->Obs_IsWatchRunning())
	{
		Running = FTB::Now(this) - WatchStartTime;
		WatchText->SetText(FText::FromString(FString::Printf(TEXT("%.2f s"), Running)));
		WatchText->SetColorAndOpacity(FSlateColor(Style->Accent));
		const IFTBWorldQuery* QQ = Query();
		const float Speed = QQ && QQ->FTB_GetConfig() ? QQ->FTB_GetConfig()->SpeedOfSoundMps : 343.0f;
		RangeText->SetText(Metres(Running * Speed));
		RangeText->SetColorAndOpacity(FSlateColor(Style->Text));
	}
	else
	{
		WatchText->SetText(FText::FromString(FString::Printf(TEXT("%.2f s"), LastDelay)));
		WatchText->SetColorAndOpacity(FSlateColor(LastRange > 0.0f ? FMath::Lerp(Style->Text, Style->Accent, WatchFlashAlpha) : Style->TextDim));
		RangeText->SetText(LastRange > 0.0f ? Metres(LastRange) : LOCTEXT("NoRange", "time a flash"));
		RangeText->SetColorAndOpacity(FSlateColor(Style->TextDim));
	}
	WatchText->SetRenderScale(FVector2D(1.0f + 0.06f * WatchFlashAlpha));
	// Transient stopwatch plate: in while timing and for WatchHold after the stop.
	WatchHold = FMath::Max(0.0f, WatchHold - Dt);
	// Hidden while running between posts (2026-11-22 take: the last reading hung on screen through the run).
	const bool bWatchShown = !bEnd && State == EFTBState::Active && !(O && O->Obs_IsRunning()) && ((O && O->Obs_IsWatchRunning()) || WatchHold > 0.0f);
	WatchAlpha = FMath::FInterpConstantTo(WatchAlpha, bWatchShown ? 1.0f : 0.0f, Dt, 1.0f / FMath::Max(Style->FadeSeconds, 0.05f));
	WatchPanel->SetRenderOpacity(WatchAlpha);
	WatchPanel->SetRenderTranslation(FVector2D(0.0f, 12.0f * FMath::Square(1.0f - WatchAlpha)));

	// Post chip: name + calls left; red when traced.
	const UFTBRadioTraceComponent* Trace = Pawn ? Pawn->FindComponentByClass<UFTBRadioTraceComponent>() : nullptr;
	const UFTBArtilleryComponent* Art = Pawn ? Pawn->FindComponentByClass<UFTBArtilleryComponent>() : nullptr;
	if (O)
	{
		const int32 Post = O->Obs_GetPost();
		const FText Name = Q->FTB_GetPostName(Post);
		const bool bTraced = Trace && Trace->IsTraced(Post);
		FText Status;
		if (O->Obs_IsRunning()) { Status = LOCTEXT("Moving", "MOVING"); }
		else if (bTraced) { Status = LOCTEXT("TracedChip", "TRACED"); }
		else if (Trace)
		{
			const int32 Left = Trace->GetCallsLeft(Post);
			Status = Left <= 1 ? LOCTEXT("OneCall", "1 CALL LEFT") : FText::Format(LOCTEXT("NCalls", "{0} CALLS LEFT"), FText::AsNumber(Left));
		}
		ChipText->SetText(FText::Format(LOCTEXT("ChipFmt", "{0}   ·   {1}"), Name, Status));
		const bool bWarn = bTraced || (Trace && Trace->GetCallsLeft(Post) <= 1 && !O->Obs_IsRunning());
		// Text only, no plate: red when traced, warm red when one call is left.
		ChipText->SetColorAndOpacity(FSlateColor(bTraced ? Style->Danger : (bWarn ? FMath::Lerp(Style->Text, Style->Danger, 0.55f) : Style->Text)));
	}
	if (Art)
	{
		const float Reload = Art->GetReloadRemaining();
		BatteryText->SetText(Art->NumInFlight() >= Art->MaxInFlight ? LOCTEXT("BattFull", "2 SHELLS UP") :
			(Reload > 0.0f ? LOCTEXT("BattReload", "BATTERY RELOADING") : LOCTEXT("BattReady", "BATTERY READY")));
	}

	// Legend: quiet, dims after a while, rows light on input.
	const float LegendAlpha = SinceInput > Style->LegendDimAfter ? 0.5f : 1.0f;
	LegendBox->SetRenderOpacity(Corner * FMath::FInterpTo(LegendBox->GetRenderOpacity() / FMath::Max(Corner, 0.01f), LegendAlpha, Dt, 4.0f));
	for (FLegendRow& R : Legend)
	{
		R.Lit = FMath::Max(0.0f, R.Lit - Dt / FMath::Max(Style->KeyHighlightSeconds, 0.05f));
		R.Key->SetColorAndOpacity(FSlateColor(FMath::Lerp(Style->Text, Style->Accent, R.Lit)));
		R.Label->SetColorAndOpacity(FSlateColor(FMath::Lerp(Style->TextDim, Style->Text, R.Lit)));
	}

	// Reticle, bearing, binocular overlay.
	const float Zoom = O ? O->Obs_GetZoomAlpha() : 0.0f;
	const float Ret = bEnd ? 0.0f : 1.0f;
	for (UImage* L : ReticleLines) { L->SetRenderOpacity(Ret * (O && O->Obs_IsRunning() ? 0.25f : 0.85f)); }
	for (UImage* T : MilTicks) { T->SetRenderOpacity(Ret * Zoom); }
	BinocularImage->SetRenderOpacity(Zoom);
	if (O)
	{
		const float Bearing = FRotator::ClampAxis(90.0f - O->Obs_GetView().Yaw);
		BearingText->SetText(FText::FromString(FString::Printf(TEXT("%03d°"), FMath::RoundToInt(Bearing) % 360)));
	}
	BearingText->SetRenderOpacity(0.0f); // minimal HUD: the bare bearing number is gone (it named nothing the player uses)
	KillPop = FMath::Max(0.0f, KillPop - Dt * 3.0f);
}

void UFTBHUDWidget::UpdateBanner(float Dt)
{
	const IFTBWorldQuery* Q = Query();
	if (!Q) { return; }
	float Opacity = 0.0f;
	float Slide = 0.0f;
	float Scale = 1.0f;
	switch (Q->FTB_GetState())
	{
	case EFTBState::Ready:
	{
		const float Remaining = Q->FTB_GetCountdownRemaining();
		BannerSub->SetText(FText::Format(LOCTEXT("ObjectiveSub", "Knock out {0} tanks before they cross the bridge"), FText::AsNumber(Q->FTB_GetKillsToWin())));
		BannerRule->SetColorAndOpacity(Style->Accent);
		if (Remaining > 3.0f)
		{
			BannerTitle->SetText(LOCTEXT("ObjectiveTitle", "STOP THE COLUMN"));
			BannerTitle->SetColorAndOpacity(FSlateColor(Style->Text));
			Slide = 16.0f * FMath::Square(FMath::Max(0.0f, 1.0f - StateAge / Style->FadeSeconds));
		}
		else
		{
			const float FracPart = Remaining - FMath::FloorToFloat(Remaining);
			BannerTitle->SetText(FText::AsNumber(FMath::Max(1, FMath::CeilToInt(Remaining))));
			BannerTitle->SetColorAndOpacity(FSlateColor(Style->Accent));
			Scale = 1.3f + 0.35f * FracPart * FracPart * FracPart;
		}
		Opacity = FMath::Clamp(StateAge / Style->FadeSeconds, 0.0f, 1.0f);
		break;
	}
	case EFTBState::Active:
		if (BannerTime < BannerDuration)
		{
			BannerTime += Dt;
			Opacity = FMath::Clamp(BannerTime / 0.15f, 0.0f, 1.0f) * FMath::Clamp((BannerDuration - BannerTime) / 0.25f, 0.0f, 1.0f);
			Slide = 14.0f * FMath::Square(FMath::Max(0.0f, 1.0f - BannerTime / Style->FadeSeconds));
		}
		break;
	default:
		break;
	}
	BannerTitle->SetRenderScale(FVector2D(Scale));
	BannerBox->SetRenderOpacity(Opacity);
	BannerBox->SetRenderTranslation(FVector2D(0.0f, Slide));
	for (UImage* S : BannerBand) { S->SetRenderOpacity(Opacity); }

	// Prompt: hidden while a banner is up, then fades in/out.
	float PromptAlpha = 0.0f;
	if (PromptTime < PromptDuration)
	{
		PromptTime += Dt;
		PromptAlpha = FMath::Clamp(PromptTime / Style->FadeSeconds, 0.0f, 1.0f) * FMath::Clamp((PromptDuration - PromptTime) / 0.3f, 0.0f, 1.0f);
	}
	if (Opacity > 0.05f) { PromptAlpha = 0.0f; }
	PromptPanel->SetRenderOpacity(PromptAlpha);
	for (UImage* I : PromptBand) { I->SetRenderOpacity(PromptAlpha); }

	// End screen.
	const bool bEnd = Q->FTB_GetState() == EFTBState::Victory || Q->FTB_GetState() == EFTBState::Defeat;
	const float EndAlpha = bEnd ? FMath::Clamp((StateAge - 0.3f) / 0.35f, 0.0f, 1.0f) : 0.0f;
	EndCard->SetRenderOpacity(EndAlpha);
	EndCard->SetRenderTranslation(FVector2D(0.0f, 18.0f * (1.0f - EndAlpha) * (1.0f - EndAlpha)));
	EndPrompt->SetRenderOpacity(0.65f + 0.35f * FMath::Abs(FMath::Sin(StateAge * 2.0f)));
	DimImage->SetRenderOpacity(bEnd ? FMath::Clamp(StateAge / 0.4f, 0.0f, 1.0f) : 0.0f);
}

bool UFTBHUDWidget::PinTag(const FTag& Tag, const FVector& World, float Opacity, float RaisePx, int32 InPriority, float ScaleMul)
{
	APlayerController* PC = GetOwningPlayer();
	FVector2D Screen;
	if (!PC || Opacity <= 0.01f || !UGameplayStatics::ProjectWorldToScreen(PC, World, Screen, false))
	{
		Tag.Box->SetRenderOpacity(0.0f);
		return false;
	}
	const float ViewportScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), KINDA_SMALL_NUMBER);
	// Far labels shrink a little and lose a little opacity, but stay crisp HUD text (never fogged).
	float DistM = 0.0f;
	if (PC->PlayerCameraManager)
	{
		DistM = FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), World) * 0.01f;
	}
	const float Far = FMath::Clamp(DistM / FMath::Max(Style->TagFarDistanceM, 1.0f), 0.0f, 1.0f);
	FPendingTag P;
	P.Tag = &Tag;
	P.Screen = Screen / ViewportScale - FVector2D(0.0f, 10.0f + RaisePx);
	// Keep labels inside the screen margin (a tag at the edge was cut off: "DGE" for BRIDGE).
	const FVector2D View = UWidgetLayoutLibrary::GetViewportSize(this) / ViewportScale;
	// Off-screen spots get no label (clamping them stacked labels on the edge).
	if (P.Screen.X < 0.0f || P.Screen.X > View.X)
	{
		Tag.Box->SetRenderOpacity(0.0f);
		return false;
	}
	P.Screen.X = FMath::Clamp(P.Screen.X, Style->TagEdgeMargin, FMath::Max(Style->TagEdgeMargin, View.X - Style->TagEdgeMargin));
	P.Opacity = Opacity * FMath::Lerp(1.0f, Style->TagFarOpacity, Far);
	P.Priority = InPriority;
	P.Scale = FMath::Lerp(1.0f, Style->TagFarScale, Far) * ScaleMul;
	PendingTags.Add(P);
	return true;
}

void UFTBHUDWidget::ResolveTags()
{
	// Highest priority keeps its spot; others move up until they clear every placed label (or give up and fade).
	PendingTags.Sort([](const FPendingTag& A, const FPendingTag& B) { return A.Priority != B.Priority ? A.Priority > B.Priority : A.Screen.Y > B.Screen.Y; });
	TArray<FBox2D> Placed;
	const IFTBObserver* Obs = Observer();
	const float Fade = Obs ? 1.0f - Obs->Obs_GetFadeAlpha() : 1.0f;
	for (const FPendingTag& P : PendingTags)
	{
		const FString Str = P.Tag->Text->GetText().ToString();
		const float CharW = Style->LabelSize * 0.58f * (1.0f + Style->LabelTracking / 1000.0f);
		const float W = (FMath::Max(2, Str.Len()) * CharW + 12.0f) * P.Scale;
		const float H = (Style->LabelSize * 1.35f + 8.0f) * P.Scale;
		float Push = 0.0f;
		auto RectAt = [&](float Up) { const FVector2D Bottom(P.Screen.X, P.Screen.Y - Up); return FBox2D(Bottom - FVector2D(W * 0.5f, H), Bottom + FVector2D(W * 0.5f, 0.0f)); };
		bool bClear = false;
		for (int32 Iter = 0; Iter < 8; ++Iter)
		{
			const FBox2D R = RectAt(Push);
			float Need = 0.0f;
			for (const FBox2D& O : Placed)
			{
				if (R.Intersect(O))
				{
					Need = FMath::Max(Need, R.Max.Y - O.Min.Y + Style->TagGap);
				}
			}
			if (Need <= 0.0f) { bClear = true; break; }
			Push += Need;
			if (Push > Style->TagMaxPush) { break; }
		}
		Push = FMath::Min(Push, Style->TagMaxPush);
		Placed.Add(RectAt(Push));
		if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(P.Tag->Box->Slot))
		{
			S->SetPosition(P.Screen);
		}
		SetSize(P.Tag->Stem, FVector2D(2.0f, Push > 3.0f ? Push : 0.0f));
		P.Tag->Box->SetRenderScale(FVector2D(P.Scale));
		P.Tag->Box->SetRenderTransformPivot(FVector2D(0.5f, 1.0f));
		P.Tag->Box->SetRenderOpacity(P.Opacity * Fade * (bClear ? 1.0f : 0.45f));
	}
	PendingTags.Reset();
}

void UFTBHUDWidget::UpdateTags(float Dt)
{
	const IFTBWorldQuery* Q = Query();
	IFTBObserver* O = Observer();
	if (!Q || !O) { return; }
	const float Now = FTB::Now(this);
	const bool bPlay = Q->FTB_GetState() == EFTBState::Active;
	const UFTBRoundConfig* Config = Q->FTB_GetConfig();

	// Fix + lead.
	const float FixAge = Now - LastFix.Time;
	const float FixAlpha = (bPlay && LastFix.bValid && FixAge < 9.0f) ? 1.0f - FMath::Square(FMath::Clamp((FixAge - 6.0f) / 3.0f, 0.0f, 1.0f)) : 0.0f;
	FixTag.Text->SetText(Metres(LastFix.RangeM));
	PinTag(FixTag, LastFix.Location + FVector(0, 0, 1500), FixAlpha * 0.95f, 0.0f, 80);
	if (LastFix.bOnRoad && Config)
	{
		const FVector Lead = Q->FTB_GetRoad().At(FTB::LeadS(LastFix, Now, Config->TankSpeedMps * 100.0f));
		LeadTag.Text->SetText(LOCTEXT("LeadTag", "LEAD"));
		PinTag(LeadTag, Lead + FVector(0, 0, 1500), FixAlpha, 0.0f, 90);
	}
	else
	{
		LeadTag.Box->SetRenderOpacity(0.0f);
	}

	// Shells in flight: seconds to impact over the ring.
	for (FShellTag& T : ShellTags)
	{
		if (!T.bUsed) { continue; }
		const float Left = T.ImpactTime - Now;
		// Minimal HUD: no bare countdown number over the ring (the ring itself marks the shell); the tag stays hidden.
		if (Left <= 0.0f || !bPlay) { T.bUsed = false; }
		T.Tag.Box->SetRenderOpacity(0.0f);
	}

	// The tank that fired at you: marked until its round has landed and a moment after.
	AActor* ShooterActor = Shooter.Get();
	if (bPlay && ShooterActor && Now < SpottedUntil)
	{
		SpottedTag.Text->SetText(LOCTEXT("SpottedTag", "SPOTTED YOU"));
		const float Pulse = 0.75f + 0.25f * FMath::Abs(FMath::Sin(Now * 5.0f));
		PinTag(SpottedTag, ShooterActor->GetActorLocation() + FVector(0, 0, 900), Pulse * FMath::Clamp((SpottedUntil - Now) / 0.6f, 0.0f, 1.0f), 0.0f, 110);
	}
	else
	{
		SpottedTag.Box->SetRenderOpacity(0.0f);
	}

	// Bridge: marked only in the last 30 s, fading in as the column closes (minimal HUD).
	BridgeTag.Text->SetText(LOCTEXT("BridgeTag", "BRIDGE"));
	const float Eta = Q->FTB_GetBridgeEta();
	PinTag(BridgeTag, Q->FTB_GetBridgeLocation() + FVector(0, 0, 900), bPlay ? FMath::Clamp((30.0f - Eta) / 5.0f, 0.0f, 1.0f) : 0.0f, 0.0f, 60);

	// Wrecks.
	TArray<FVector> Wrecks;
	Q->FTB_GetWrecks(Wrecks);
	for (int32 i = 0; i < WreckTags.Num(); ++i)
	{
		WreckTags[i].Text->SetText(LOCTEXT("WreckTag", "WRECK"));
		// Only the newest wreck is labelled (user, 2026-11-19: two WRECK tags stacked on each other); older wrecks keep
		// their smoke, which already marks them.
		// Minimal HUD (2026-11-21): no wreck labels at all; the burning smoke marks every wreck.
		WreckTags[i].Box->SetRenderOpacity(0.0f);
	}

	// Posts: shown while moving or right after being traced.
	const bool bPosts = bPlay && (Now < PostTagsUntil || O->Obs_IsRunning());
	for (int32 i = 0; i < PostTags.Num(); ++i)
	{
		if (i >= Q->FTB_GetPostCount()) { PostTags[i].Box->SetRenderOpacity(0.0f); continue; }
		PostTags[i].Text->SetText(FText::Format(LOCTEXT("PostTag", "{0}   {1}"), FText::AsNumber(i + 1), Q->FTB_GetPostName(i)));
		PinTag(PostTags[i], Q->FTB_GetPostEye(i) + FVector(0, 0, 600), (bPosts && i != O->Obs_GetPost()) ? 0.95f : 0.0f, 0.0f, 50);
	}

	// "+1" popups float up and fade.
	for (FPopup& P : Popups)
	{
		if (!P.bUsed) { continue; }
		P.Age += Dt;
		if (P.Age > 1.4f || !bPlay) { P.bUsed = false; P.Tag.Box->SetRenderOpacity(0.0f); continue; }
		const float E = 1.0f - FMath::Square(1.0f - FMath::Clamp(P.Age / 1.4f, 0.0f, 1.0f));
		PinTag(P.Tag, P.Location, 1.0f - FMath::Clamp((P.Age - 0.9f) / 0.5f, 0.0f, 1.0f), 40.0f * E, 95, 1.0f + 0.4f * (1.0f - E));
	}
	ResolveTags();
}

void UFTBHUDWidget::UpdateFeedback(float Dt)
{
	const IFTBWorldQuery* Q = Query();
	Vignette = FMath::Max(0.0f, Vignette - Dt * 1.6f);
	float V = Vignette;
	if (Q && Q->FTB_GetState() == EFTBState::Defeat)
	{
		V = FMath::Max(V, 0.3f + 0.2f * FMath::Abs(FMath::Sin(StateAge * 3.0f)));
	}
	// Last 15 seconds: a faint red edge breathes (escalation is the only time the HUD raises its voice).
	if (Q && Q->FTB_GetState() == EFTBState::Active && Q->FTB_GetBridgeEta() < 15.0f)
	{
		V = FMath::Max(V, 0.12f + 0.08f * FMath::Sin(StateAge * 4.0f));
	}
	// Wounded: a lasting red edge replaces the health pips (minimal HUD). One hit = faint, last hit = breathing.
	if (Q && Q->FTB_GetState() == EFTBState::Active)
	{
		const int32 MaxHp = FMath::Max(1, Q->FTB_GetMaxHealth());
		const int32 Hp = FMath::Clamp(Q->FTB_GetHealth(), 0, MaxHp);
		// Only the last hit point keeps a (faint, breathing) red edge; after an earlier hit the edge fades with the hit
		// flash (2026-11-22 take: a lasting edge tinted the whole second half of the film).
		if (Hp <= 1 && MaxHp > 1)
		{
			V = FMath::Max(V, 0.12f + 0.06f * FMath::Abs(FMath::Sin(StateAge * 3.0f)));
		}
	}
	for (UImage* I : VignetteImages) { I->SetRenderOpacity(V); }
	HurtAlpha = FMath::Max(0.0f, HurtAlpha - Dt * 2.2f);
	HurtFlash->SetRenderOpacity(HurtAlpha * HurtAlpha);
	UpdateShooterArrow(Dt);
	const IFTBObserver* Obs = Observer();
	FadeImage->SetRenderOpacity(Obs ? Obs->Obs_GetFadeAlpha() : 0.0f);
}

void UFTBHUDWidget::UpdateShooterArrow(float Dt)
{
	const IFTBWorldQuery* Q = Query();
	APlayerController* PC = GetOwningPlayer();
	AActor* ShooterActor = Shooter.Get();
	const float Now = FTB::Now(this);
	float Alpha = 0.0f;
	if (Q && PC && PC->PlayerCameraManager && ShooterActor && Q->FTB_GetState() == EFTBState::Active && Now < SpottedUntil)
	{
		const float ViewportScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), KINDA_SMALL_NUMBER);
		const FVector2D View = UWidgetLayoutLibrary::GetViewportSize(this) / ViewportScale;
		const FVector Target = ShooterActor->GetActorLocation() + FVector(0, 0, 300);
		FVector2D Screen;
		const bool bProjected = UGameplayStatics::ProjectWorldToScreen(PC, Target, Screen, false);
		const FVector2D Local = Screen / ViewportScale;
		const bool bOnScreen = bProjected && Local.X > 40.0f && Local.X < View.X - 40.0f && Local.Y > 40.0f && Local.Y < View.Y - 40.0f;
		if (!bOnScreen)
		{
			// Direction in camera space (right, down), so it also works when the tank is behind the view.
			const FVector Rel = PC->PlayerCameraManager->GetCameraRotation().UnrotateVector(Target - PC->PlayerCameraManager->GetCameraLocation());
			FVector2D Dir(Rel.Y, -Rel.Z * 0.6f);
			if (Dir.SizeSquared() < 1.0f) { Dir = FVector2D(0.0f, 1.0f); }
			Dir.Normalize();
			const FVector2D Half = View * 0.5f - FVector2D(110.0f, 120.0f);
			const float Reach = FMath::Min(Half.X / FMath::Max(FMath::Abs(Dir.X), 0.001f), Half.Y / FMath::Max(FMath::Abs(Dir.Y), 0.001f));
			if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(ShooterArrow->Slot))
			{
				S->SetPosition(View * 0.5f + Dir * Reach);
			}
			ShooterArrow->SetRenderTransformAngle(FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)));
			Alpha = (0.7f + 0.3f * FMath::Abs(FMath::Sin(Now * 6.0f))) * FMath::Clamp((SpottedUntil - Now) / 0.6f, 0.0f, 1.0f);
		}
	}
	ShooterArrow->SetRenderOpacity(Alpha);
}

#undef LOCTEXT_NAMESPACE
