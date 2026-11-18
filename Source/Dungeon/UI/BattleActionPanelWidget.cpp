#include "UI/BattleActionPanelWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Input/BattleSelectionComponent.h"
#include "Battle/BattleSubsystem.h"
#include "UI/UIUtils.h"
#include "Units/HeroUnit.h"

void UBattleActionPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = Canvas;
	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>();
	Panel->SetBrushColor(FLinearColor(.08f, .08f, .08f, .96f));
	Panel->SetPadding(FMargin(12.f));
	UCanvasPanelSlot* Position = Canvas->AddChildToCanvas(Panel);
	Position->SetAnchors(FAnchors(1.f, .5f));
	Position->SetAlignment(FVector2D(1.f, .5f));
	Position->SetPosition(FVector2D(-24.f, 0.f));
	Position->SetAutoSize(true);
	UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>();
	Panel->SetContent(Box);
	auto Button = [&](UVerticalBox* Parent, const FText& Label, const FName Name)
	{
		UButton* Result = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>();
		Text->SetText(Label); Text->SetMargin(FMargin(8.f));
		Result->SetContent(Text); Parent->AddChildToVerticalBox(Result);
		return Result;
	};
	InteractButton = Button(Box, NSLOCTEXT("BattleActions", "Interact", "Взаимодействовать"), TEXT("InteractButton"));
	EvacuateButton = Button(Box, NSLOCTEXT("BattleActions", "Evacuate", "Эвакуироваться"), TEXT("EvacuateButton"));
	InteractButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::Interact);
	EvacuateButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::Evacuate);
	ConfirmationBox = WidgetTree->ConstructWidget<UVerticalBox>();
	Box->AddChildToVerticalBox(ConfirmationBox);
	ConfirmationText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ConfirmationText"));
	ConfirmationText->SetWrapTextAt(360.f);
	ConfirmationText->SetMargin(FMargin(8.f));
	ConfirmationBox->AddChildToVerticalBox(ConfirmationText);
	Button(ConfirmationBox, NSLOCTEXT("BattleActions", "Accept", "Подтвердить эвакуацию"), TEXT("AcceptButton"))->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::Accept);
	Button(ConfirmationBox, NSLOCTEXT("BattleActions", "Cancel", "Отмена"), TEXT("CancelButton"))->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::Cancel);
}

void UBattleActionPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	Selection = DungeonUI::GetSelection(*this); Battle = DungeonUI::GetBattle(*this);
	if (Selection.IsValid()) { Selection->OnSelectionChanged.AddDynamic(this, &UBattleActionPanelWidget::SelectionChanged); }
	if (Battle.IsValid()) { Battle->OnIntentsChanged.AddDynamic(this, &UBattleActionPanelWidget::Refresh); }
	Refresh();
}

void UBattleActionPanelWidget::NativeDestruct()
{
	if (Selection.IsValid()) { Selection->OnSelectionChanged.RemoveDynamic(this, &UBattleActionPanelWidget::SelectionChanged); }
	if (Battle.IsValid()) { Battle->OnIntentsChanged.RemoveDynamic(this, &UBattleActionPanelWidget::Refresh); }
	Super::NativeDestruct();
}

void UBattleActionPanelWidget::SelectionChanged(ESelectionState State, AHeroUnit* Hero, int32 AbilityIndex) { Refresh(); }
void UBattleActionPanelWidget::Interact() { if (Selection.IsValid()) { Selection->BeginInteraction(); } }
void UBattleActionPanelWidget::Evacuate() { if (Selection.IsValid()) { Selection->BeginEvacuation(); } }
void UBattleActionPanelWidget::Accept() { if (Selection.IsValid()) { Selection->ConfirmEvacuation(true); } }
void UBattleActionPanelWidget::Cancel() { if (Selection.IsValid()) { Selection->ConfirmEvacuation(false); } }

void UBattleActionPanelWidget::Refresh()
{
	if (!Selection.IsValid() || !Battle.IsValid() || !Battle->IsPlayerTurn() || Selection->GetSelectedHero() == nullptr)
	{
		SetVisibility(ESlateVisibility::Collapsed); return;
	}
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	const bool bConfirm = Selection->GetState() == ESelectionState::ConfirmEvacuation;
	InteractButton->SetIsEnabled(!bConfirm && Selection->CanBeginInteraction());
	EvacuateButton->SetIsEnabled(!bConfirm && Selection->CanBeginEvacuation());
	ConfirmationBox->SetVisibility(bConfirm ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (!bConfirm) { return; }
	const FEvacuationConfirmation& Pending = Selection->GetPendingEvacuation();
	TArray<FString> Names;
	for (const AHeroUnit* Hero : Battle->GetHeroes())
	{
		if (Pending.RemainingHeroIds.Contains(Hero->HeroId)) { Names.Add(Hero->GetDisplayName().ToString()); }
	}
	ConfirmationText->SetText(FText::Format(NSLOCTEXT("BattleActions", "Warning", "Направление: {0}\nОстанутся на поле: {1} ({2})\nОсновная награда: {3}"),
		Pending.Direction == EEvacuationDirection::Forward ? NSLOCTEXT("BattleActions", "Forward", "вперёд") : NSLOCTEXT("BattleActions", "Entrance", "ко входу"),
		FText::AsNumber(Names.Num()), FText::FromString(FString::Join(Names, TEXT(", "))),
		Pending.bRetainsMainReward ? NSLOCTEXT("BattleActions", "Retained", "сохраняется") : NSLOCTEXT("BattleActions", "Lost", "не будет получена")));
}
