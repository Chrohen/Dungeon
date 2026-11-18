#include "UI/BattleResultWidget.h"
#include "Battle/BattleSubsystem.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Core/DungeonBattleGameMode.h"
#include "Engine/World.h"
#include "UI/UIUtils.h"

void UBattleResultWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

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
		RewardsText->SetVisibility(bTransition ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		RewardsText->SetText(MakeFloorSummary(FrozenResult));
	}
}

void UBattleResultWidget::OnPrimaryClicked()
{
	if (FrozenResult.IsFinalized())
	{
		UBattleSubsystem* Battle = DungeonUI::GetBattle(*this);
		if (Battle == nullptr || Battle->GetFloorInstanceId() != FrozenResult.GetFloorInstanceId()) { return; }
		if (Screen == EBattleResultScreen::Rewards) { Battle->BeginFloorTransition(); }
		else { Battle->RequestFloorTransition(Screen == EBattleResultScreen::Transition ? EFloorTransitionRequest::Continue : EFloorTransitionRequest::ReturnToTown); }
		ShowFloorResult(FrozenResult, Battle->GetFloorPhase(), Battle->GetFloorTransitionRequest());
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
		if (UBattleSubsystem* Battle = DungeonUI::GetBattle(*this); Battle != nullptr && Battle->GetFloorInstanceId() == FrozenResult.GetFloorInstanceId() && Screen == EBattleResultScreen::Transition)
		{
			Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown);
			ShowFloorResult(FrozenResult, Battle->GetFloorPhase(), Battle->GetFloorTransitionRequest());
		}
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
