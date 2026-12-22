#include "UI/BattleActionPanelWidget.h"
#include "Audio/DungeonAudioSubsystem.h"
#include "UI/DungeonControls.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "UI/BattleLayout.h"
#include "Components/WrapBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Abilities/AbilityRules.h"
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
	const auto Style = BattleLayout::Style(*this);
	ActionBox = WidgetTree->ConstructWidget<UHorizontalBox>();
	BattleLayout::Place(*Canvas, ActionBox, {.68, 1}, {0, -10})->SetAlignment({.5, 1});
	auto* Box = WidgetTree->ConstructWidget<UVerticalBox>();
	auto* Width = WidgetTree->ConstructWidget<USizeBox>();
	Width->SetWidthOverride(222);
	Width->SetContent(Box);
	OptionsPanel = BattleLayout::Frame(*WidgetTree, Width, FMargin(12));
	BattleLayout::Place(*Canvas, OptionsPanel, {1, .5}, {-10, -55});
	ResourceText = WidgetTree->ConstructWidget<UTextBlock>();
	ResourceText->SetWrapTextAt(218);
	ResourceText->SetFont(Style.Body);
	ResourceText->SetColorAndOpacity(Style.Text);
	Box->AddChildToVerticalBox(ResourceText);
	auto Button = [&](UPanelWidget* Parent, const FText& Label, const FName Name)
	{
		UButton* Result = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>();
		Text->SetText(Label);
		Text->SetFont(Style.Body);
		Text->SetJustification(ETextJustify::Center);
		Text->SetColorAndOpacity(FSlateColor::UseForeground());
		Text->SetWrapTextAt(Parent == Box ? 176 : 206);
		Result->SetStyle(Name == TEXT("AcceptButton") ? Style.Primary : Style.Standard);
		Result->SetContent(Text);
		if (Parent == ActionBox)
		{
			auto* Host = WidgetTree->ConstructWidget<UDungeonButtonHost>();
			Host->SetContent(Result);
			Host->AttachButton(Result, false, true);
			ActionBox->AddChildToHorizontalBox(Host)->SetPadding(FMargin(5, 0));
		}
		else Parent->AddChild(Result);
		return Result;
	};
	InteractButton = Button(ActionBox, NSLOCTEXT("BattleActions", "Interact", "Взаимодействовать\n1 действие"), TEXT("InteractButton"));
	EvacuateButton = Button(ActionBox, NSLOCTEXT("BattleActions", "Evacuate", "Эвакуироваться\n1 действие"), TEXT("EvacuateButton"));
	InteractButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::Interact);
	EvacuateButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::Evacuate);
	AbilityModeButton = Button(Box, FText::GetEmpty(), TEXT("AbilityModeButton"));
	AbilityModeText = Cast<UTextBlock>(AbilityModeButton->GetContent());
	AbilityModeButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::ToggleAbilityMode);
	PushDistanceButton = Button(Box, FText::GetEmpty(), TEXT("PushDistanceButton"));
	PushDistanceText = Cast<UTextBlock>(PushDistanceButton->GetContent());
	PushDistanceButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::TogglePushDistance);
	DashStopButton = Button(Box, FText::GetEmpty(), TEXT("DashStopButton"));
	DashStopButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::ToggleDashStop);
	TileChoices = WidgetTree->ConstructWidget<UWrapBox>();
	TileChoices->SetExplicitWrapSize(true);
	TileChoices->SetWrapSize(222);
	Box->AddChild(TileChoices);
	ClearFollowUpButton = Button(Box, FText::FromString(TEXT("Без отхода после убийства")), TEXT("ClearFollowUpButton"));
	ClearFollowUpButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::ClearFollowUp);
	ConfirmAbilityButton = Button(Box, FText::FromString(TEXT("Применить к выбранной цели")), TEXT("ConfirmAbilityButton"));
	ConfirmAbilityButton->OnClicked.AddDynamic(this, &UBattleActionPanelWidget::ConfirmAbility);
	ConfirmationBox = WidgetTree->ConstructWidget<UVerticalBox>();
	ConfirmationPanel = WidgetTree->ConstructWidget<UBorder>();
	ConfirmationPanel->SetBrush(Style.Surface);
	ConfirmationPanel->SetPadding(FMargin(16.f)); ConfirmationPanel->SetContent(ConfirmationBox);
	UCanvasPanelSlot* ConfirmPosition = Canvas->AddChildToCanvas(ConfirmationPanel);
	ConfirmPosition->SetAnchors(FAnchors(.5f)); ConfirmPosition->SetAlignment(FVector2D(.5f)); ConfirmPosition->SetAutoSize(true);
	ConfirmationText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ConfirmationText"));
	ConfirmationText->SetColorAndOpacity(Style.Text);
	ConfirmationText->SetFont(Style.Body);
	ConfirmationText->SetWrapTextAt(380.f);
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
	if (Battle.IsValid())
	{
		Battle->OnUnitChanged.AddDynamic(this, &UBattleActionPanelWidget::UnitChanged);
		Battle->OnPhaseChanged.AddDynamic(this, &UBattleActionPanelWidget::PhaseChanged);
		Battle->OnScenarioChanged.AddDynamic(this, &UBattleActionPanelWidget::Refresh);
	}
	Refresh();
}

void UBattleActionPanelWidget::NativeDestruct()
{
	if (Selection.IsValid()) { Selection->OnSelectionChanged.RemoveDynamic(this, &UBattleActionPanelWidget::SelectionChanged); }
	if (Battle.IsValid()) { Battle->OnIntentsChanged.RemoveDynamic(this, &UBattleActionPanelWidget::Refresh); }
	if (Battle.IsValid())
	{
		Battle->OnUnitChanged.RemoveDynamic(this, &UBattleActionPanelWidget::UnitChanged);
		Battle->OnPhaseChanged.RemoveDynamic(this, &UBattleActionPanelWidget::PhaseChanged);
		Battle->OnScenarioChanged.RemoveDynamic(this, &UBattleActionPanelWidget::Refresh);
	}
	Battle.Reset(); Selection.Reset();
	Super::NativeDestruct();
}

void UBattleActionPanelWidget::SelectionChanged(ESelectionState State, AHeroUnit* Hero, int32 AbilityIndex) { Refresh(); }
void UBattleActionPanelWidget::Interact() { if (Selection.IsValid()) { Selection->BeginInteraction(); } }
void UBattleActionPanelWidget::Evacuate() { if (Selection.IsValid()) { Selection->BeginEvacuation(); } }
void UBattleActionPanelWidget::Accept() { if (Selection.IsValid()) { Selection->ConfirmEvacuation(true); } }
void UBattleActionPanelWidget::Cancel() { if (Selection.IsValid()) { Selection->ConfirmEvacuation(false); } }
void UBattleActionPanelWidget::UnitChanged(ADungeonUnit* Unit) { Refresh(); }
void UBattleActionPanelWidget::PhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase) { Refresh(); }

void UBattleActionPanelWidget::ToggleAbilityMode()
{
	if (!Selection.IsValid() || Selection->GetState() != ESelectionState::Aiming) { return; }
	const AHeroUnit* Hero = Selection->GetSelectedHero();
	const int32 Index = Selection->GetSelectedAbility();
	if (!Hero || !Hero->GetAbilities().IsValidIndex(Index)) { return; }
	const FAbilityUpgradeTraits& Traits = Hero->GetAbilities()[Index].Ability.Traits;
	FAbilityUseOptions Options = Selection->GetAbilityUseOptions();
	if (Traits.bChooseDamageOrPush) { Options.ModeId = Options.ModeId == TEXT("Push") ? TEXT("Damage") : TEXT("Push"); }
	else if (Traits.bChoosePushDirection) { Options.ModeId = Options.ModeId == TEXT("Pull") ? TEXT("Push") : TEXT("Pull"); }
	else { return; }
	const bool bApplied = Selection->SetAbilityUseOptions(Options);
	UDungeonAudioSubsystem::Play(this, bApplied ? EDungeonSound::UISelect : EDungeonSound::UIReject);
}

void UBattleActionPanelWidget::TogglePushDistance()
{
	if (!Selection.IsValid() || Selection->GetState() != ESelectionState::Aiming) { return; }
	FAbilityUseOptions Options = Selection->GetAbilityUseOptions();
	Options.PushDistance = Options.PushDistance == 2 ? 1 : 2;
	const bool bApplied = Selection->SetAbilityUseOptions(Options);
	UDungeonAudioSubsystem::Play(this, bApplied ? EDungeonSound::UISelect : EDungeonSound::UIReject);
}

void UBattleActionPanelWidget::Refresh()
{
	if (!Selection.IsValid() || !Battle.IsValid() || !Battle->IsPlayerTurn() || Selection->GetSelectedHero() == nullptr)
	{
		SetVisibility(ESlateVisibility::Collapsed); return;
	}
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	const AHeroUnit* Hero = Selection->GetSelectedHero();
	const int32 AbilityIndex = Selection->GetSelectedAbility();
	const FResolvedAbility* Ability = Selection->GetState() == ESelectionState::Aiming && Hero->GetAbilities().IsValidIndex(AbilityIndex)
		? &Hero->GetAbilities()[AbilityIndex].Ability : nullptr;
	const bool bChooseMode = Ability && (Ability->Traits.bChooseDamageOrPush || Ability->Traits.bChoosePushDirection);
	AbilityModeButton->SetVisibility(bChooseMode ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	const FAbilityUseOptions& Options = Selection->GetAbilityUseOptions();
	if (bChooseMode)
	{
		const bool bDamage = Ability->Traits.bChooseDamageOrPush && Options.ModeId != TEXT("Push");
		const FString ModeLabel = bDamage ? TEXT("Урон") : (Options.ModeId == TEXT("Pull") ? TEXT("Притягивание") : TEXT("Толчок"));
		AbilityModeText->SetText(FText::FromString(FString::Printf(TEXT("Режим: %s (сменить)"), *ModeLabel)));
	}
	PushDistanceButton->SetVisibility(Ability && Ability->Traits.bChoosePushDistance ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	PushDistanceText->SetText(FText::FromString(FString::Printf(TEXT("Смещение: %d кл. (сменить)"), Options.PushDistance == 2 ? 2 : 1)));
	DashStopButton->SetVisibility(Ability && Ability->Traits.bChooseDashStop ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	Cast<UTextBlock>(DashStopButton->GetContent())->SetText(FText::FromString(FString::Printf(TEXT("Остановиться за %d кл. до цели (сменить)"), Options.DashStopDistance)));
	const bool LockedTarget = Ability && Selection->HasAbilityTarget();
	ConfirmAbilityButton->SetVisibility(LockedTarget ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	ConfirmAbilityButton->SetIsEnabled(Selection->CanConfirmAbilityTarget());
	if (Ability)
	{
		auto ModeOption = Options;
		if (Ability->Traits.bChooseDamageOrPush) { ModeOption.ModeId = Options.ModeId == TEXT("Push") ? TEXT("Damage") : TEXT("Push"); }
		else { ModeOption.ModeId = Options.ModeId == TEXT("Pull") ? TEXT("Push") : TEXT("Pull"); }
		AbilityModeButton->SetIsEnabled(bChooseMode && Selection->CanSetAbilityUseOptions(ModeOption));
		auto DistanceOption = Options; DistanceOption.PushDistance = Options.PushDistance == 2 ? 1 : 2;
		PushDistanceButton->SetIsEnabled(Selection->CanSetAbilityUseOptions(DistanceOption));
		bool CanChangeStop = false;
		for (int32 Stop = 0; Stop <= 2; ++Stop)
		{
			auto StopOption = Options; StopOption.DashStopDistance = Stop;
			CanChangeStop |= Stop != Options.DashStopDistance && Selection->CanSetAbilityUseOptions(StopOption);
		}
		DashStopButton->SetIsEnabled(CanChangeStop);
	}
	ClearFollowUpButton->SetVisibility(LockedTarget && Ability->Traits.bFollowUpOnKill ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	TileChoices->ClearChildren();
	if (LockedTarget)
	{
		const auto Theme = BattleLayout::Style(*this);
		auto TileStyle = Theme.Standard;
		TileStyle.SetNormalPadding(FMargin(3)).SetPressedPadding(FMargin(3));
		auto AddTile = [&](FIntPoint Tile, bool FollowUp)
		{
			auto* B = WidgetTree->ConstructWidget<UAbilityTileChoiceButton>(); B->Panel = this; B->Tile = Tile; B->bFollowUp = FollowUp;
			auto* T = WidgetTree->ConstructWidget<UTextBlock>(); T->SetMargin(FMargin(4));
			T->SetFont(Theme.Caption);
			B->SetStyle(TileStyle);
			bool Selected = FollowUp ? Options.bHasFollowUpTile && Options.FollowUpTile == Tile : !Options.bSelectAreaSubset;
			if (!FollowUp && Options.bSelectAreaSubset)
			{
				FAbilityCast Cast; auto Base = Options; Base.bSelectAreaSubset = false; Base.SelectedAreaOffsets.Reset(); Base.bHasFollowUpTile = false; Base.FollowUpTile = FIntPoint::ZeroValue;
				if (FAbilityRules::MakeCast(Battle->MakeSimState(), Hero->UnitId, *Ability, Selection->GetAbilityTarget(), Cast, Base))
				{
					const auto Inverse = Cast.Direction == EGridDirection::Up ? EGridDirection::Down : Cast.Direction == EGridDirection::Down ? EGridDirection::Up : Cast.Direction;
					Selected = Options.SelectedAreaOffsets.Contains(FAbilityRules::RotateOffset(Tile - Cast.TargetPoint, Inverse));
				}
			}
			T->SetText(FText::FromString(FString::Printf(TEXT("[%s] %s %d,%d"), Selected ? TEXT("+") : TEXT(" "), FollowUp ? TEXT("Отход") : TEXT("Зона"), Tile.X, Tile.Y)));
			B->SetContent(T); TileChoices->AddChild(B); B->OnClicked.AddDynamic(B, &UAbilityTileChoiceButton::Choose);
		};
		for (FIntPoint Tile : Selection->GetAbilityChoiceTiles(false)) { AddTile(Tile, false); }
		for (FIntPoint Tile : Selection->GetAbilityChoiceTiles(true)) { AddTile(Tile, true); }
	}
	FString Mode;
	switch (Selection->GetState())
	{
	case ESelectionState::Interacting: Mode = TEXT("ПКМ по соседней печати или тайнику."); break;
	case ESelectionState::Evacuating: Mode = TEXT("ПКМ по зоне под героем."); break;
	case ESelectionState::Aiming:
		Mode = LockedTarget ? TEXT("Цель выбрана. Проверьте параметры.") : TEXT("ПКМ по цели — выбрать или применить способность.");
		break;
	case ESelectionState::ConfirmEvacuation: Mode = TEXT("Подтвердите направление или отмените выбор."); break;
	default: Mode = Hero->CanMove() ? TEXT("ПКМ по клетке — перемещение.") : TEXT("Перемещение потрачено."); break;
	}
	ResourceText->SetText(FText::FromString(Mode + TEXT("\nEsc — отмена")));
	const bool bConfirm = Selection->GetState() == ESelectionState::ConfirmEvacuation;
	auto Action = [bConfirm](UButton* Button, const FString& Details, EBattleActionResult Check)
	{
		Button->SetIsEnabled(!bConfirm && Check == EBattleActionResult::Success);
		CastChecked<UDungeonButtonHost>(Button->GetParent())->SetHint({Details, FDungeonHint::Explain(Check)});
	};
	Action(InteractButton, TEXT("1 общее действие • активировать соседнюю печать или открыть тайник"), Selection->CheckInteraction());
	Action(EvacuateButton, TEXT("1 общее действие • покинуть поле из зоны эвакуации"), Selection->CheckEvacuation());
	ConfirmationPanel->SetVisibility(bConfirm ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	OptionsPanel->SetVisibility(bConfirm ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	ActionBox->SetVisibility(bConfirm ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (!bConfirm) { return; }
	const FEvacuationConfirmation& Pending = Selection->GetPendingEvacuation();
	TArray<FString> Names;
	for (const AHeroUnit* RemainingHero : Battle->GetHeroes())
	{
		if (Pending.RemainingHeroIds.Contains(RemainingHero->HeroId)) { Names.Add(RemainingHero->GetDisplayName().ToString()); }
	}
	ConfirmationText->SetText(FText::Format(NSLOCTEXT("BattleActions", "Warning", "Выход {0} за 1 действие.\nНаправление закрепится для всего отряда.\nОстанутся на поле: {1} ({2})\nОсновная награда: {3}"),
		Pending.Direction == EEvacuationDirection::Forward ? NSLOCTEXT("BattleActions", "Forward", "вперёд") : NSLOCTEXT("BattleActions", "Entrance", "ко входу"),
		FText::AsNumber(Names.Num()), FText::FromString(FString::Join(Names, TEXT(", "))),
		Pending.bRetainsMainReward ? NSLOCTEXT("BattleActions", "Retained", "сохраняется") : NSLOCTEXT("BattleActions", "Lost", "не будет получена")));
}

void UAbilityTileChoiceButton::Choose() { if (Panel && GetIsEnabled()) { Panel->ChooseTile(Tile, bFollowUp); } }
void UBattleActionPanelWidget::ChooseTile(FIntPoint Tile, bool bFollowUp)
{
 if (Selection.IsValid())
 {
  const bool bApplied = Selection->ChooseAbilityTile(Tile, bFollowUp);
  UDungeonAudioSubsystem::Play(this, bApplied ? EDungeonSound::UISelect : EDungeonSound::UIReject);
 }
}
void UBattleActionPanelWidget::ToggleDashStop()
{
 if (!Selection.IsValid() || Selection->GetState() != ESelectionState::Aiming) { return; }
 auto Options = Selection->GetAbilityUseOptions();
 for (int32 Attempt = 1; Attempt <= 2; ++Attempt)
 {
  auto Candidate = Options; Candidate.DashStopDistance = (Options.DashStopDistance + Attempt) % 3;
  if (Selection->SetAbilityUseOptions(Candidate))
  {
   UDungeonAudioSubsystem::Play(this, EDungeonSound::UISelect);
   return;
  }
 }
 UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
}
void UBattleActionPanelWidget::ConfirmAbility() { if (Selection.IsValid()) { Selection->ConfirmAbilityTarget(); } }
void UBattleActionPanelWidget::ClearFollowUp()
{
 if (!Selection.IsValid()) { return; }
 auto Options = Selection->GetAbilityUseOptions(); Options.bHasFollowUpTile = false; Options.FollowUpTile = FIntPoint::ZeroValue;
 const bool bApplied = Selection->SetAbilityUseOptions(Options);
 UDungeonAudioSubsystem::Play(this, bApplied ? EDungeonSound::UICancel : EDungeonSound::UIReject);
}
