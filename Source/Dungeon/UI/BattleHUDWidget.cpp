#include "UI/BattleHUDWidget.h"
#include "Audio/DungeonAudioSubsystem.h"
#include "UI/BattleLayout.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "UI/DungeonTooltip.h"
#include "Battle/BattleSubsystem.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Input/BattleSelectionComponent.h"
#include "UI/BattleResultWidget.h"
#include "UI/BattleActionPanelWidget.h"
#include "UI/BattleScenarioWidget.h"
#include "UI/HeroPanelWidget.h"
#include "UI/SquadPanelWidget.h"
#include "UI/UIUtils.h"
#include "UI/UnitTooltipWidget.h"
#include "Units/DungeonUnit.h"
#include "Units/HeroUnit.h"
#include "TimerManager.h"
#include "Engine/World.h"

void UBattleHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	auto* Canvas = CastChecked<UCanvasPanel>(WidgetTree->RootWidget);
	const auto Style = BattleLayout::Style(*this);
	auto* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (UTextBlock* Label : { PhaseText.Get(), TurnText.Get(), WaveText.Get() })
	{
		Label->RemoveFromParent();
		Label->SetFont(Style.Body);
		Label->SetColorAndOpacity(Label == PhaseText ? Style.Accent : Style.Text);
		auto* Cell = Header->AddChildToHorizontalBox(Label);
		Cell->SetVerticalAlignment(VAlign_Center);
		Cell->SetPadding(FMargin(20, 0));
	}
	CommandFeedback = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CommandFeedback"));
	CommandFeedback->SetFont(Style.Body);
	CommandFeedback->SetColorAndOpacity(Style.MonsterHP);
	CommandFeedback->SetWrapTextAt(300.f);
	CommandFeedback->SetVisibility(ESlateVisibility::Collapsed);
	Header->AddChildToHorizontalBox(CommandFeedback)->SetPadding(FMargin(12, 0));
	BattleLayout::Place(*Canvas, BattleLayout::Frame(*WidgetTree, Header, FMargin(16, 6)), {.5, 0}, {0, 0});
	BattleLayout::Place(*Canvas, SquadPanel, {0, .5}, {12, -54});
	BattleLayout::Place(*Canvas, HeroPanel, {0, 1}, {12, -6});

	EndTurnButton->RemoveFromParent();
	auto* End = WidgetTree->ConstructWidget<UDungeonButtonHost>();
	End->SetContent(EndTurnButton);
	End->AttachButton(EndTurnButton, true);
	End->SetDetails(TEXT("Завершить ход отряда"));
	auto* Caption = WidgetTree->ConstructWidget<UTextBlock>();
	Caption->SetText(NSLOCTEXT("BattleHUD", "EndTurn", "Завершить ход"));
	Caption->SetFont(Style.Heading);
	Caption->SetColorAndOpacity(FSlateColor::UseForeground());
	EndTurnButton->SetContent(Caption);
	BattleLayout::Place(*Canvas, End, {1, 1}, {-12, -12});

	ScenarioPanel = CreateWidget<UBattleScenarioWidget>(this);
	ActionPanel = CreateWidget<UBattleActionPanelWidget>(this);
	for (UUserWidget* Panel : { static_cast<UUserWidget*>(ScenarioPanel.Get()), static_cast<UUserWidget*>(ActionPanel.Get()) })
	{
		auto* Layer = Canvas->AddChildToCanvas(Panel);
		Layer->SetAnchors(FAnchors(0, 0, 1, 1));
		Layer->SetOffsets(FMargin(0));
	}
}

void UBattleHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	UBattleSubsystem* Battle = DungeonUI::GetBattle(*this);
	if (Battle == nullptr)
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("UBattleHUDWidget::NativeConstruct: UBattleSubsystem is not available."));
		return;
	}

	BoundBattle = Battle;
	EndTurnButton->OnClicked.AddUniqueDynamic(this, &UBattleHUDWidget::OnEndTurnClicked);
	Battle->OnBattleStarted.AddDynamic(this, &UBattleHUDWidget::OnBattleStarted);
	Battle->OnPhaseChanged.AddDynamic(this, &UBattleHUDWidget::OnPhaseChanged);
	Battle->OnTurnStarted.AddDynamic(this, &UBattleHUDWidget::OnTurnStarted);
	Battle->OnWaveChanged.AddDynamic(this, &UBattleHUDWidget::OnWaveChanged);
	Battle->OnBattleEnded.AddDynamic(this, &UBattleHUDWidget::OnBattleEnded);

	UBattleSelectionComponent* Selection = DungeonUI::GetSelection(*this);
	if (Selection != nullptr)
	{
		BoundSelection = Selection;
		Selection->OnSelectionChanged.AddDynamic(this, &UBattleHUDWidget::OnSelectionChanged);
		Selection->OnHoveredUnitChanged.AddDynamic(this, &UBattleHUDWidget::OnHoveredUnitChanged);
		Selection->OnGridCommandResult.AddUObject(this, &UBattleHUDWidget::OnGridCommandResult);
	}
	else
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("UBattleHUDWidget::NativeConstruct: the owning player is not ABattlePlayerController, panels and tooltip are not updated by the selection."));
	}

	// Бой мог начаться раньше, чем создан HUD
	UpdatePhase(Battle->GetCurrentPhase());
	UpdateTurn(Battle->GetTurnNumber());
	UpdateWave(Battle->GetCurrentWave(), Battle->GetTotalWaves());
	UnitTooltip->SetUnit(nullptr);
	ResultWindow->ShowResult(Battle->GetResult());
	HeroPanel->SetHero(Selection != nullptr ? Selection->GetSelectedHero() : nullptr);
}

void UBattleHUDWidget::NativeDestruct()
{
	ClearCommandFeedback();
	if (UBattleSubsystem* Battle = BoundBattle.Get())
	{
		Battle->OnBattleStarted.RemoveDynamic(this, &UBattleHUDWidget::OnBattleStarted);
		Battle->OnPhaseChanged.RemoveDynamic(this, &UBattleHUDWidget::OnPhaseChanged);
		Battle->OnTurnStarted.RemoveDynamic(this, &UBattleHUDWidget::OnTurnStarted);
		Battle->OnWaveChanged.RemoveDynamic(this, &UBattleHUDWidget::OnWaveChanged);
		Battle->OnBattleEnded.RemoveDynamic(this, &UBattleHUDWidget::OnBattleEnded);
	}
	if (UBattleSelectionComponent* Selection = BoundSelection.Get())
	{
		Selection->OnSelectionChanged.RemoveDynamic(this, &UBattleHUDWidget::OnSelectionChanged);
		Selection->OnHoveredUnitChanged.RemoveDynamic(this, &UBattleHUDWidget::OnHoveredUnitChanged);
		Selection->OnGridCommandResult.RemoveAll(this);
	}
	BoundBattle.Reset();
	BoundSelection.Reset();

	if (EndTurnButton != nullptr)
	{
		EndTurnButton->OnClicked.RemoveDynamic(this, &UBattleHUDWidget::OnEndTurnClicked);
	}

	Super::NativeDestruct();
}

void UBattleHUDWidget::OnEndTurnClicked()
{
	if (UBattleSubsystem* Battle = BoundBattle.Get())
	{
		if (!Battle->IsPlayerTurn())
		{
			UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
			return;
		}
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIConfirm);
		Battle->EndPlayerTurn();
	}
}

void UBattleHUDWidget::ClearCommandFeedback()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(CommandFeedbackTimer);
	if (CommandFeedback) CommandFeedback->SetVisibility(ESlateVisibility::Collapsed);
}

void UBattleHUDWidget::OnGridCommandResult(EBattleActionResult Result)
{
	ClearCommandFeedback();
	if (Result == EBattleActionResult::Success || !CommandFeedback) return;
	FString Reason;
	switch (Result)
	{
	case EBattleActionResult::InvalidTarget: Reason = TEXT("Недоступная цель"); break;
	case EBattleActionResult::AlreadyMoved: Reason = TEXT("Перемещение уже потрачено"); break;
	case EBattleActionResult::Unreachable: Reason = TEXT("До клетки не добраться"); break;
	case EBattleActionResult::Occupied: Reason = TEXT("Клетка занята"); break;
	case EBattleActionResult::OutOfGrid: Reason = TEXT("Клетка за пределами поля"); break;
	case EBattleActionResult::InvalidAbility: Reason = TEXT("Способность недоступна"); break;
	case EBattleActionResult::InvalidUseOptions: Reason = TEXT("Недопустимые параметры способности"); break;
	default: Reason = FDungeonHint::Explain(Result); break;
	}
	CommandFeedback->SetText(FText::FromString(Reason));
	CommandFeedback->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CommandFeedbackTimer, this, &UBattleHUDWidget::ClearCommandFeedback, 2.f, false);
	}
}

void UBattleHUDWidget::OnPhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase)
{
	ClearCommandFeedback();
	if (auto* Service = UDungeonTooltipService::Get(this)) Service->Cancel();
	UnitTooltip->SetUnit(nullptr);
	UpdatePhase(NewPhase);
}

void UBattleHUDWidget::OnTurnStarted(int32 TurnNumber)
{
	UpdateTurn(TurnNumber);
}

void UBattleHUDWidget::OnWaveChanged(int32 CurrentWave, int32 TotalWaves)
{
	UpdateWave(CurrentWave, TotalWaves);
}

void UBattleHUDWidget::OnBattleEnded(EBattleResult Result)
{
	ResultWindow->ShowResult(Result);
}

void UBattleHUDWidget::OnBattleStarted()
{
	ClearCommandFeedback();
	// Новый бой: окно скрыто, панели и подсказка очищены (герои придут по OnUnitSpawned)
	ResultWindow->Hide();
	SquadPanel->Clear();
	HeroPanel->SetHero(nullptr);
	UnitTooltip->SetUnit(nullptr);

	if (const UBattleSubsystem* Battle = BoundBattle.Get())
	{
		UpdateTurn(Battle->GetTurnNumber());
		UpdateWave(Battle->GetCurrentWave(), Battle->GetTotalWaves());
	}
}

void UBattleHUDWidget::OnSelectionChanged(ESelectionState State, AHeroUnit* Hero, int32 AbilityIndex)
{
	ClearCommandFeedback();
	if (auto* Service = UDungeonTooltipService::Get(this)) Service->Cancel();
	if (BoundSelection.IsValid()) OnHoveredUnitChanged(BoundSelection->GetHoverTarget().Unit.Get());
	if (BoundBattle.IsValid()) { UpdatePhase(BoundBattle->GetCurrentPhase()); }
	// Панели подписаны сами; здесь им передаётся выбранный герой, кнопки способностей ловят выбор способности сами
	HeroPanel->SetHero(Hero);
	SquadPanel->SetSelectedHero(Hero);
}

void UBattleHUDWidget::OnHoveredUnitChanged(ADungeonUnit* Unit)
{
	if (!Unit && BoundSelection.IsValid() && BoundSelection->GetHoverTarget().ObjectId != INDEX_NONE)
		UnitTooltip->SetObject(BoundSelection->GetHoverTarget().ObjectId);
	else UnitTooltip->SetUnit(Unit);
}

void UBattleHUDWidget::UpdatePhase(EBattlePhase Phase)
{
	EndTurnButton->SetIsEnabled(Phase == EBattlePhase::PlayerTurn && (!BoundSelection.IsValid() || BoundSelection->GetState() != ESelectionState::ConfirmEvacuation));

	FText Text;
	switch (Phase)
	{
	case EBattlePhase::PlayerTurn:
		Text = NSLOCTEXT("BattleHUD", "PlayerTurn", "Ваш ход");
		break;
	case EBattlePhase::Preparation:
		Text = NSLOCTEXT("BattleHUD", "Preparation", "Подготовка");
		break;
	case EBattlePhase::None:
	case EBattlePhase::Finished:
		break;
	default:
		Text = NSLOCTEXT("BattleHUD", "EnemyTurn", "Ход противника");
		break;
	}
	PhaseText->SetText(Text);
}

void UBattleHUDWidget::UpdateTurn(int32 TurnNumber)
{
	TurnText->SetText(FText::Format(NSLOCTEXT("BattleHUD", "Turn", "Ход {0}"), FText::AsNumber(TurnNumber)));
}

void UBattleHUDWidget::UpdateWave(int32 CurrentWave, int32 TotalWaves)
{
	WaveText->SetText(FText::Format(NSLOCTEXT("BattleHUD", "Wave", "Волна {0}/{1}"), FText::AsNumber(CurrentWave), FText::AsNumber(TotalWaves)));
}
