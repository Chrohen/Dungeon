#include "UI/BattleResultWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Battle/BattleSubsystem.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Core/DungeonBattleGameMode.h"
#include "Engine/World.h"
#include "UI/UIUtils.h"

void UBattleResultWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// A scrolling result accommodates every survivor/loss on all three outcomes.
	WidgetTree = NewObject<UWidgetTree>(this, TEXT("NativeResultTree"));
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(); WidgetTree->RootWidget = Canvas;
	UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(); Dim->SetBrushColor(FLinearColor(0, 0, 0, .65f));
	UCanvasPanelSlot* Full = Canvas->AddChildToCanvas(Dim); Full->SetAnchors(FAnchors(0, 0, 1, 1)); Full->SetOffsets(FMargin(0));
	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(); Panel->SetBrushColor(FLinearColor(.07f, .07f, .07f, 1.f)); Panel->SetPadding(FMargin(24.f));
	UCanvasPanelSlot* Center = Canvas->AddChildToCanvas(Panel); Center->SetAnchors(FAnchors(.5f)); Center->SetAlignment(FVector2D(.5f)); Center->SetAutoSize(true);
	UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(); Panel->SetContent(Box);
	TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
	TitleText->SetWrapTextAt(640.f); TitleText->SetMargin(FMargin(0, 0, 0, 16.f)); Box->AddChildToVerticalBox(TitleText);
	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(); Size->SetWidthOverride(660.f); Size->SetHeightOverride(360.f); Box->AddChildToVerticalBox(Size);
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(); Size->SetContent(Scroll);
	RewardsText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RewardsText"));
	RewardsText->SetWrapTextAt(630.f); FSlateFontInfo Font = RewardsText->GetFont(); Font.Size = 16; RewardsText->SetFont(Font); Scroll->AddChild(RewardsText);
	UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>(); Box->AddChildToVerticalBox(Buttons);
	auto AddButton = [&](TObjectPtr<UButton>& Button, TObjectPtr<UTextBlock>& Text, const TCHAR* Name)
	{
		Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		Text = WidgetTree->ConstructWidget<UTextBlock>(); Text->SetMargin(FMargin(12.f)); Button->SetContent(Text); Buttons->AddChildToHorizontalBox(Button);
	};
	AddButton(PrimaryButton, PrimaryText, TEXT("PrimaryButton")); AddButton(SecondaryButton, SecondaryText, TEXT("SecondaryButton"));

	PrimaryButton->OnClicked.AddUniqueDynamic(this, &UBattleResultWidget::OnPrimaryClicked);
	SecondaryButton->OnClicked.AddUniqueDynamic(this, &UBattleResultWidget::OnSecondaryClicked);
	Hide();
}

void UBattleResultWidget::ShowResult(EBattleResult Result)
{
	if (const UBattleSubsystem* Battle = DungeonUI::GetBattle(*this))
	{
		if (const FFloorResult* Snapshot = Battle->GetFloorResult(); Snapshot != nullptr && Snapshot->GetOutcome() == Result)
		{
			ShowFloorResult(*Snapshot, Battle->GetFloorPhase(), Battle->GetFloorTransitionRequest());
			return;
		}
	}
	FrozenResult = FFloorResult();
	TransitionRequest = EFloorTransitionRequest::None;
	switch (Result)
	{
	case EBattleResult::Victory:
		ShowScreen(EBattleResultScreen::Rewards);
		break;
	case EBattleResult::Defeat:
		ShowScreen(EBattleResultScreen::Defeat);
		break;
	case EBattleResult::Retreat:
		ShowScreen(EBattleResultScreen::Retreat);
		break;
	default:
		Hide();
		break;
	}
}

void UBattleResultWidget::Hide()
{
	FrozenResult = FFloorResult();
	TransitionRequest = EFloorTransitionRequest::None;
	ShowScreen(EBattleResultScreen::None);
}

void UBattleResultWidget::ShowFloorResult(const FFloorResult& Result, EFloorPhase Phase, EFloorTransitionRequest Request)
{
	FrozenResult = Result; TransitionRequest = Request;
	if (!Result.IsFinalized()) { Hide(); return; }
	if (Phase == EFloorPhase::Transition && Result.GetOutcome() == EBattleResult::Victory) { ShowScreen(EBattleResultScreen::Transition); }
	else if (Result.GetOutcome() == EBattleResult::Victory) { ShowScreen(EBattleResultScreen::Rewards); }
	else { ShowScreen(Result.GetOutcome() == EBattleResult::Retreat ? EBattleResultScreen::Retreat : EBattleResultScreen::Defeat); }
}

FText UBattleResultWidget::MakeFloorSummary(const FFloorResult& Result)
{
	TArray<FString> Lines;
	Lines.Add(FText::Format(NSLOCTEXT("BattleResult", "Objective", "Задача: {0}"), Result.GetScenario().MainObjective).ToString());
	if (Result.GetFailureReason() == EFloorFailureReason::ProtectedObjectDestroyed)
	{
		Lines.Add(NSLOCTEXT("BattleResult", "ObjectDestroyed", "Защищаемый объект разрушен").ToString());
	}
	Lines.Add(FText::Format(NSLOCTEXT("BattleResult", "Losses", "Эвакуированы: {0}. Погибшие: {1}."),
		FText::AsNumber(Result.GetEvacuatedHeroIds().Num()), FText::AsNumber(Result.GetFallenHeroIds().Num())).ToString());
	for (const FFloorHeroResult& Hero : Result.GetHeroes())
	{
		Lines.Add(FText::Format(NSLOCTEXT("BattleResult", "HeroHP", "{0}: {1}/{2} HP — {3}"), Hero.Name, FText::AsNumber(Hero.Health), FText::AsNumber(Hero.MaxHealth),
			Hero.Presence == EHeroBattlePresence::Dead ? NSLOCTEXT("BattleResult", "Dead", "погиб") : NSLOCTEXT("BattleResult", "Evacuated", "эвакуирован")).ToString());
	}
	Lines.Add(FText::Format(NSLOCTEXT("BattleResult", "FloorXP", "Опыт этажа: {0}"), FText::AsNumber(Result.GetExperienceSixths() / 6)).ToString());
	Lines.Add(Result.IsMainRewardEligible()
		? FText::Format(NSLOCTEXT("BattleResult", "MainGold", "Основная награда: {0} золота"), FText::AsNumber(Result.GetMainRewardGold())).ToString()
		: NSLOCTEXT("BattleResult", "NoMainReward", "Основная награда не получена").ToString());
	if (Result.GetCache().bOpened)
	{
		Lines.Add(Result.IsCacheRetained() ? NSLOCTEXT("BattleResult", "CacheSaved", "Добыча тайника сохранена").ToString()
			: NSLOCTEXT("BattleResult", "CacheLost", "Добыча тайника потеряна").ToString());
	}
	return FText::FromString(FString::Join(Lines, TEXT("\n")));
}

void UBattleResultWidget::ShowScreen(EBattleResultScreen NewScreen)
{
	Screen = NewScreen;
	if (Screen == EBattleResultScreen::None)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	SetVisibility(ESlateVisibility::Visible);

	const bool bRewards = Screen == EBattleResultScreen::Rewards;
	const bool bTransition = Screen == EBattleResultScreen::Transition;

	// Заголовок есть на экранах Rewards и Defeat, список наград - только на Rewards
	TitleText->SetVisibility(bTransition ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	TitleText->SetText(bRewards ? NSLOCTEXT("BattleResult", "Rewards", "Этаж зачищен") : NSLOCTEXT("BattleResult", "Defeat", "Отряд погиб"));
	if (Screen == EBattleResultScreen::Retreat) { TitleText->SetText(NSLOCTEXT("BattleResult", "Retreat", "Отряд отступил")); }
	RewardsText->SetVisibility(bRewards ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	// //CURRENT-STAGE: список наград пуст
	RewardsText->SetText(NSLOCTEXT("BattleResult", "NoRewards", "Награды отсутствуют"));

	if (bRewards)
	{
		PrimaryText->SetText(NSLOCTEXT("BattleResult", "Next", "Далее"));
	}
	else if (bTransition)
	{
		PrimaryText->SetText(NSLOCTEXT("BattleResult", "NextFloor", "Следующий этаж"));
	}
	else
	{
		PrimaryText->SetText(NSLOCTEXT("BattleResult", "ReturnToTown", "Вернуться в город"));
	}

	SecondaryText->SetText(NSLOCTEXT("BattleResult", "ReturnToTown", "Вернуться в город"));
	SecondaryButton->SetVisibility(bTransition ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	PrimaryButton->SetIsEnabled(TransitionRequest == EFloorTransitionRequest::None);
	SecondaryButton->SetIsEnabled(TransitionRequest == EFloorTransitionRequest::None);
	if (FrozenResult.IsFinalized())
	{
		if (bRewards) { TitleText->SetText(NSLOCTEXT("BattleResult", "EvacuatedVictory", "Задача выполнена — отряд вышел")); }
		TitleText->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (bTransition) { TitleText->SetText(NSLOCTEXT("BattleResult", "PrototypeTransition", "Итоги этажа • прототип")); }
		RewardsText->SetVisibility(ESlateVisibility::HitTestInvisible);
		RewardsText->SetText(FText::Format(NSLOCTEXT("BattleResult", "PrototypeSummary", "{0}\n\nПереходы экспедиции и город пока не подключены. HP и награды показаны по итогам боя; распределение XP и зачисление добычи ещё не выполнены."), MakeFloorSummary(FrozenResult)));
		PrimaryButton->SetIsEnabled(bRewards);
		SecondaryButton->SetIsEnabled(false);
		PrimaryButton->SetToolTipText(NSLOCTEXT("BattleResult", "UnavailableTravel", "Продолжение экспедиции требует системы экспедиции и применения итогов."));
	}
	else
	{
		if (!bRewards) { PrimaryText->SetText(NSLOCTEXT("BattleResult", "LegacyRestart", "Повторить бой (прототип)")); }
		SecondaryText->SetText(NSLOCTEXT("BattleResult", "LegacyRestart", "Повторить бой (прототип)"));
	}
}

void UBattleResultWidget::OnPrimaryClicked()
{
	if (FrozenResult.IsFinalized())
	{
		UBattleSubsystem* Battle = DungeonUI::GetBattle(*this);
		if (Battle == nullptr || Battle->GetFloorInstanceId() != FrozenResult.GetFloorInstanceId()) { return; }
		// A local review screen must not save a travel request without an expedition consumer.
		if (Screen == EBattleResultScreen::Rewards) { ShowScreen(EBattleResultScreen::Transition); }
		return;
	}
	switch (Screen)
	{
	case EBattleResultScreen::Rewards:
		ShowScreen(EBattleResultScreen::Transition);
		break;
	case EBattleResultScreen::Transition:
	case EBattleResultScreen::Defeat:
	case EBattleResultScreen::Retreat:
		RestartBattle();
		break;
	default:
		break;
	}
}

void UBattleResultWidget::OnSecondaryClicked()
{
	if (FrozenResult.IsFinalized())
	{
		return;
	}
	if (Screen == EBattleResultScreen::Transition)
	{
		RestartBattle();
	}
}

void UBattleResultWidget::RestartBattle()
{
	ADungeonBattleGameMode* GameMode = GetWorld() != nullptr ? GetWorld()->GetAuthGameMode<ADungeonBattleGameMode>() : nullptr;
	if (GameMode == nullptr)
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("UBattleResultWidget::RestartBattle: there is no ADungeonBattleGameMode, the button does nothing."));
		return;
	}
	GameMode->RestartBattle();
}
