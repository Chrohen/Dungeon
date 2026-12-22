#include "UI/BattleResultWidget.h"
#include "Audio/DungeonAudioSubsystem.h"
#include "UI/HeroProgressionWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Battle/BattleSubsystem.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Data/FloorDefinition.h"
#include "Data/UnitDefinition.h"
#include "Data/ScenarioDefinition.h"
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
#include "UI/DungeonUITheme.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/HorizontalBoxSlot.h"

void UBattleResultWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	const auto Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	// A scrolling result accommodates every survivor/loss on all three outcomes.
	WidgetTree = NewObject<UWidgetTree>(this, TEXT("NativeResultTree"));
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(); WidgetTree->RootWidget = Canvas;
	UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(); Dim->SetBrushColor(FLinearColor(0, 0, 0, .65f));
	UCanvasPanelSlot* Full = Canvas->AddChildToCanvas(Dim); Full->SetAnchors(FAnchors(0, 0, 1, 1)); Full->SetOffsets(FMargin(0));
	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(); Panel->SetBrush(Theme.Surface); Panel->SetPadding(Theme.PanelPadding);
	UCanvasPanelSlot* Center = Canvas->AddChildToCanvas(Panel); Center->SetAnchors(FAnchors(.5f)); Center->SetAlignment(FVector2D(.5f)); Center->SetAutoSize(true);
	UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(); Panel->SetContent(Box);
	TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
	TitleText->SetFont(Theme.Heading);
	TitleText->SetWrapTextAt(800.f); TitleText->SetMargin(FMargin(0, 0, 0, 16.f)); Box->AddChildToVerticalBox(TitleText);
	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(); Size->SetWidthOverride(820.f); Size->SetHeightOverride(440.f); Box->AddChildToVerticalBox(Size);
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(); Size->SetContent(Scroll);
	Portraits = WidgetTree->ConstructWidget<UHorizontalBox>();
	Scroll->AddChild(Portraits);
	RewardsText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RewardsText"));
	RewardsText->SetWrapTextAt(780.f);
	RewardsText->SetFont(Theme.Body);
	RewardsText->SetColorAndOpacity(Theme.Text);
	RewardsText->SetMargin(FMargin(0, Theme.Gap));
	Scroll->AddChild(RewardsText);
	UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>(); Box->AddChildToVerticalBox(Buttons);
	auto AddButton = [&](TObjectPtr<UButton>& Button, TObjectPtr<UTextBlock>& Text, const TCHAR* Name)
	{
		Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		Text = WidgetTree->ConstructWidget<UTextBlock>();
		Text->SetFont(Theme.Body);
		Text->SetColorAndOpacity(FSlateColor::UseForeground());
		Text->SetMargin(FMargin(0, 8));
		Button->SetStyle(Theme.Standard);
		Button->SetContent(Text);
		Buttons->AddChildToHorizontalBox(Button)->SetPadding(FMargin(0, Theme.Gap, Theme.Gap, 0));
	};
	AddButton(PrimaryButton, PrimaryText, TEXT("PrimaryButton")); AddButton(SecondaryButton, SecondaryText, TEXT("SecondaryButton"));

	TObjectPtr<UTextBlock> ProgressionText;
	AddButton(ProgressionButton, ProgressionText, TEXT("ProgressionButton"));
	ProgressionText->SetText(FText::FromString(TEXT("Развитие и оснащение")));
	ProgressionButton->OnClicked.AddDynamic(this, &UBattleResultWidget::OpenProgression);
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

FText UBattleResultWidget::MakeFloorSummary(const FFloorResult& Result, const UExpeditionSubsystem* Expedition)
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
		if (Result.IsCommitted() && Hero.Presence != EHeroBattlePresence::Dead)
		{
			const FHeroRecord* Current = Expedition ? Expedition->FindHero(Hero.HeroId) : nullptr;
			const int64 XP = Hero.GainedExperienceSixths;
			const FString Exact = XP % 6 == 0 ? FString::Printf(TEXT("%lld"), XP / 6)
				: FString::Printf(TEXT("%lld + %lld/6"), XP / 6, XP % 6);
			Lines.Add(FText::Format(NSLOCTEXT("BattleResult", "HeroProgression", "Получено XP: {0}. Уровень {1}; свободных очков: {2}; слотов: {3}."), FText::FromString(Exact), FText::AsNumber(Hero.Level), FText::AsNumber(Current ? Current->UnspentPoints : Hero.UnspentPoints), FText::AsNumber(Hero.OpenAbilitySlots)).ToString());
		}
	}
	Lines.Add(FText::Format(NSLOCTEXT("BattleResult", "FloorXP", "Опыт этажа: {0}"), FText::AsNumber(Result.GetExperienceSixths() / 6)).ToString());
	Lines.Add(Result.IsMainRewardEligible()
		? FText::Format(NSLOCTEXT("BattleResult", "MainGold", "Основная награда: {0} золота"), FText::AsNumber(Result.GetMainRewardGold())).ToString()
		: NSLOCTEXT("BattleResult", "NoMainReward", "Основная награда не получена").ToString());
	Lines.Add(FText::Format(NSLOCTEXT("BattleResult", "CacheAmount", "Дополнительная награда (тайник): {0} золота"), FText::AsNumber(Result.IsCacheRetained() ? 30 : 0)).ToString());
	if (Result.GetCache().bOpened)
	{
		Lines.Add(Result.IsCacheRetained() ? NSLOCTEXT("BattleResult", "CacheSaved", "Добыча тайника сохранена").ToString()
			: NSLOCTEXT("BattleResult", "CacheLost", "Добыча тайника потеряна").ToString());
	}
	return FText::FromString(FString::Join(Lines, TEXT("\n")));
}

void UBattleResultWidget::ShowScreen(EBattleResultScreen NewScreen)
{
	if (NewScreen == EBattleResultScreen::None || TransitionRequest != EFloorTransitionRequest::None)
	{
		UHeroProgressionWidget::CloseForPlayer(GetOwningPlayer());
	}
	if (Screen != NewScreen && NewScreen != EBattleResultScreen::Transition)
	{
		CastChecked<UScrollBox>(RewardsText->GetParent())->ScrollToStart();
	}
	Screen = NewScreen;
	Portraits->ClearChildren();
	ProgressionButton->SetVisibility(FrozenResult.IsCommitted() && FrozenResult.IsMainRewardEligible() && TransitionRequest == EFloorTransitionRequest::None && Screen != EBattleResultScreen::None ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Screen == EBattleResultScreen::None)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	SetVisibility(ESlateVisibility::Visible);

	const bool bRewards = Screen == EBattleResultScreen::Rewards;
	const bool bTransition = Screen == EBattleResultScreen::Transition;

	const auto Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	TitleText->SetColorAndOpacity(Screen == EBattleResultScreen::Defeat ? Theme.MonsterHP :
		Screen == EBattleResultScreen::Retreat ? Theme.Area : Theme.Accent);
	PrimaryButton->SetVisibility(ESlateVisibility::Visible);
	PrimaryButton->SetStyle(Theme.Primary);
	SecondaryButton->SetStyle(Theme.Standard);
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
		if (FrozenResult.IsCommitted())
		{
			const UBattleSubsystem* Battle = DungeonUI::GetBattle(*this);
			const UExpeditionSubsystem* Expedition = Battle != nullptr ? Battle->GetExpedition() : nullptr;
			const bool bInTown = Expedition != nullptr && Expedition->GetExpedition().Phase == EExpeditionPhase::Town;
			FString Summary = MakeFloorSummary(FrozenResult, Expedition).ToString();
			if (Expedition != nullptr)
			{
				for (const FFloorHeroResult& Hero : FrozenResult.GetHeroes())
				{
					const FHeroRecord* Record = Expedition->FindHero(Hero.HeroId);
					const UUnitDefinition* Def = Record ? Record->Definition.LoadSynchronous() : nullptr;
					if (Def)
					{
						DungeonUI::AddPortrait(*WidgetTree, *Portraits, Def->Icon, 60.f, Hero.Presence == EHeroBattlePresence::Dead);
					}
				}
				const FExpeditionState& E = Expedition->GetExpedition();
				Summary += FText::Format(NSLOCTEXT("BattleResult", "ExpeditionResources", "\n\nЦель: {0}\nДобыча экспедиции: {1} золота. Золото города: {2}.\nРеликвия: {3}"),
					E.Goal, FText::AsNumber(E.LootGold), FText::AsNumber(Expedition->GetTownGold()),
					E.bGoalCompleted ? NSLOCTEXT("BattleResult", "Delivered", "доставлена; цель выполнена") : E.bHasRelic
						? FText::Format(NSLOCTEXT("BattleResult", "CarriedConfigured", "получена; доставьте в город (+{0} золота)"), FText::AsNumber(E.DeliveryRewardGold))
						: NSLOCTEXT("BattleResult", "Absent", "не получена")).ToString();
				if (FrozenResult.GetOutcome() == EBattleResult::Defeat)
				{
					int64 LostGold = int64(E.CacheRewardIds.Num()) * 30;
					for (const FFloorResult& Prior : E.Results) { if (Prior.IsMainRewardEligible()) { LostGold += Prior.GetMainRewardGold(); } }
					Summary += FText::Format(NSLOCTEXT("BattleResult", "ExpeditionLoss", "\nПотеряна добыча: {0} золота. Живых в резерве: {1}.\nВ городе при числе живых менее 3 найм бесплатный; максимум 2 найма за посещение."), FText::AsNumber(LostGold), FText::AsNumber(Expedition->GetReserveIds().Num())).ToString();
				}
				if (FrozenResult.IsMainRewardEligible())
				{
					if (const UFloorDefinition* Next = Expedition->GetNextFloor())
					{
						Summary += FText::Format(NSLOCTEXT("BattleResult", "NextPreview", "\nБлижайшая задача — этаж {0}: {1}. Основная награда: {2} золота.\nHP выживших переносится. При полной гибели добыча экспедиции теряется."),
							FText::AsNumber(E.Depth + 1), Next->Scenario != nullptr ? Next->Scenario->MainObjective : FText::GetEmpty(), FText::AsNumber(Next->MainRewardGold)).ToString();
						Summary += (Next->CacheConfig.bForcePlacement || Next->CacheConfig.Chance > 0)
							? TEXT("\nДополнительная награда: тайник — 30 золота, если найден и открыт.") : TEXT("\nДополнительная награда: тайника нет.");
					}
					else { Summary += TEXT("\nБлижайшая задача: вернуться в город и доставить добычу."); }
				}
				else if (FrozenResult.GetOutcome() == EBattleResult::Retreat)
				{
					Summary = NSLOCTEXT("BattleResult", "RetreatLoot", "Собранная добыча вернётся в город без основной награды этажа.\n\n").ToString() + Summary;
				}
				else { Summary += TEXT("\nБлижайшая задача: вернуться в город и собрать новый отряд."); }
			}
			RewardsText->SetText(FText::FromString(Summary));
			if (bTransition) { TitleText->SetText(NSLOCTEXT("BattleResult", "CommittedResult", "Итоги этажа")); }
			PrimaryButton->SetIsEnabled(!bInTown && TransitionRequest == EFloorTransitionRequest::None
				&& (!bTransition || (Expedition != nullptr && Expedition->GetNextFloor() != nullptr)));
			if (bTransition && Expedition && !Expedition->GetNextFloor())
			{
				PrimaryButton->SetVisibility(ESlateVisibility::Collapsed);
				SecondaryButton->SetStyle(Theme.Primary);
			}
			SecondaryButton->SetIsEnabled(!bInTown && TransitionRequest == EFloorTransitionRequest::None);
			PrimaryButton->SetToolTipText(FText::GetEmpty());
			if (bInTown) { TitleText->SetText(NSLOCTEXT("BattleResult", "InTown", "Отряд вернулся в город")); }
		}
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
		if (FrozenResult.IsCommitted())
		{
			if (Screen == EBattleResultScreen::Rewards)
			{
				const bool bAccepted = Battle->BeginFloorTransition();
				UDungeonAudioSubsystem::Play(this, bAccepted ? EDungeonSound::UIClick : EDungeonSound::UIReject);
				if (bAccepted) { ShowFloorResult(*Battle->GetFloorResult(), Battle->GetFloorPhase(), Battle->GetFloorTransitionRequest()); }
			}
			else
			{
				const EFloorTransitionRequest Destination = Screen == EBattleResultScreen::Transition ? EFloorTransitionRequest::Continue : EFloorTransitionRequest::ReturnToTown;
				const bool bAccepted = Battle->RequestFloorTransition(Destination);
				UDungeonAudioSubsystem::Play(this, bAccepted ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
				if (bAccepted && Destination == EFloorTransitionRequest::ReturnToTown)
				{ ShowFloorResult(*Battle->GetFloorResult(), Battle->GetFloorPhase(), Battle->GetFloorTransitionRequest()); }
			}
		}
		else if (Screen == EBattleResultScreen::Rewards)
		{
			ShowScreen(EBattleResultScreen::Transition);
			UDungeonAudioSubsystem::Play(this, EDungeonSound::UIClick);
		}
		return;
	}
	switch (Screen)
	{
	case EBattleResultScreen::Rewards:
		ShowScreen(EBattleResultScreen::Transition);
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIClick);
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
		UBattleSubsystem* Battle = DungeonUI::GetBattle(*this);
		const bool bAccepted = FrozenResult.IsCommitted() && Battle != nullptr && Battle->GetFloorInstanceId() == FrozenResult.GetFloorInstanceId()
			&& Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown);
		UDungeonAudioSubsystem::Play(this, bAccepted ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
		if (bAccepted)
		{ ShowFloorResult(*Battle->GetFloorResult(), Battle->GetFloorPhase(), Battle->GetFloorTransitionRequest()); }
		return;
	}
	if (Screen == EBattleResultScreen::Transition)
	{
		RestartBattle();
	}
}

void UBattleResultWidget::RestartBattle()
{
	const UBattleSubsystem* Battle = DungeonUI::GetBattle(*this);
	if (Battle && Battle->GetFloorInstanceId().IsValid()) { return; }
	ADungeonBattleGameMode* GameMode = GetWorld() != nullptr ? GetWorld()->GetAuthGameMode<ADungeonBattleGameMode>() : nullptr;
	if (GameMode == nullptr)
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("UBattleResultWidget::RestartBattle: there is no ADungeonBattleGameMode, the button does nothing."));
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
		return;
	}
	UDungeonAudioSubsystem::Play(this, EDungeonSound::UIConfirm);
	GameMode->RestartBattle();
}

void UBattleResultWidget::OpenProgression()
{
 const UBattleSubsystem* B = DungeonUI::GetBattle(*this);
 const UExpeditionSubsystem* E = B ? B->GetExpedition() : nullptr;
 if (E && E->GetExpedition().Phase == EExpeditionPhase::Result && FrozenResult.IsCommitted()
  && FrozenResult.IsMainRewardEligible() && TransitionRequest == EFloorTransitionRequest::None)
 {
	 UHeroProgressionWidget* Progression = UHeroProgressionWidget::Open(GetOwningPlayer(), {}, FSimpleDelegate::CreateWeakLambda(this, [this]()
	 {
		 ShowScreen(Screen);
		 ProgressionButton->SetUserFocus(GetOwningPlayer());
	 }));
	 UDungeonAudioSubsystem::Play(this, Progression ? EDungeonSound::UIClick : EDungeonSound::UIReject);
 }
}
