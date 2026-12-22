#include "UI/ExpeditionFlowWidget.h"
#include "Audio/DungeonAudioSubsystem.h"
#include "UI/UIUtils.h"
#include "UI/DungeonControls.h"
#include "UI/HeroProgressionWidget.h"
#include "UI/AbilityButtonWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Battle/BattleSubsystem.h"
#include "Core/DungeonBattleGameMode.h"
#include "Data/AbilityDefinition.h"
#include "Data/ExpeditionDefinition.h"
#include "Data/FloorDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Data/UnitDefinition.h"
#include "Abilities/AbilityParams.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Progression/HeroProgressionRules.h"
#include "Town/TownRules.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Units/MonsterUnit.h"

namespace
{
	FString XP(int64 Sixths)
	{
		return Sixths % 6 == 0 ? FString::Printf(TEXT("%lld"), Sixths / 6)
			: FString::Printf(TEXT("%lld + %lld/6"), Sixths / 6, Sixths % 6);
	}
	FString Rewards(const UFloorDefinition* Floor)
	{
		if (!Floor) { return TEXT("Этаж недоступен"); }
		return FString::Printf(TEXT("Основная награда: %d золота (выход вперёд).\nДополнительная: %s"), Floor->MainRewardGold,
			(Floor->CacheConfig.bForcePlacement || Floor->CacheConfig.Chance > 0) ? TEXT("тайник — 30 золота, если найден и открыт") : TEXT("тайника нет"));
	}
}

void UExpeditionChoiceButton::Choose()
{
	if (OwnerPanel && GetIsEnabled()) { OwnerPanel->HandleAction(Action, HeroId, HireClass); }
}

void UExpeditionFlowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	WidgetTree = NewObject<UWidgetTree>(this);
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetPadding(FMargin(24)); Background->SetBrushColor(UDungeonUITheme::DarkFantasy().Background);
	WidgetTree->RootWidget = Background;
	Rows = WidgetTree->ConstructWidget<UVerticalBox>(); Background->SetContent(Rows);
	StartButton = WidgetTree->ConstructWidget<UExpeditionChoiceButton>(UExpeditionChoiceButton::StaticClass(), TEXT("FlowConfirmButton"));
	StartButton->OwnerPanel = this; StartButton->Action = EExpeditionUIAction::Depart;
	StartHost = WidgetTree->ConstructWidget<UDungeonButtonHost>();
	StartHost->SetContent(StartButton);
	StartHost->AttachButton(StartButton, true);
	StartHost->OnCommand.AddUniqueDynamic(StartButton, &UExpeditionChoiceButton::Choose);
}

UTextBlock* UExpeditionFlowWidget::Text(UPanelWidget* Parent, const FString& Value, bool bHeading)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>();
	T->SetText(FText::FromString(Value)); T->SetMargin(FMargin(4, 4));
	const float DPI = FMath::Max(.1f, UWidgetLayoutLibrary::GetViewportScale(this));
	const auto Theme = UDungeonUITheme::DarkFantasy(DPI);
	if (Cast<UButton>(Parent))
	{
		T->SetFont(Theme.Body);
		T->SetColorAndOpacity(FSlateColor::UseForeground());
	}
	else
	{
		T->SetFont(bHeading ? Theme.Heading : Theme.Body);
		T->SetColorAndOpacity(bHeading ? Theme.Accent : Theme.Text);
		// Reserve the frame, margins and scrollbar inside each of the three columns.
		const float Width = UWidgetLayoutLibrary::GetViewportSize(this).X / DPI - 48.f;
		T->SetWrapTextAt(FMath::Max(180.f, Parent == Rows ? Width - 12.f : Width / 3.f - 108.f));
	}
	Parent->AddChild(T);
	return T;
}

UVerticalBox* UExpeditionFlowWidget::Panel(UPanelWidget* Parent)
{
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	UBorder* Border = DungeonUI::MakePanel(*WidgetTree, Scroll, UWidgetLayoutLibrary::GetViewportScale(this));
	if (UHorizontalBox* Horizontal = Cast<UHorizontalBox>(Parent))
	{
		UHorizontalBoxSlot* LayoutSlot = Horizontal->AddChildToHorizontalBox(Border);
		LayoutSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); LayoutSlot->SetPadding(FMargin(5));
	}
	else
	{
		Parent->AddChild(Border);
		if (UVerticalBoxSlot* LayoutSlot = Cast<UVerticalBoxSlot>(Border->Slot)) { LayoutSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	}
	UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(); Scroll->AddChild(Box); return Box;
}

UExpeditionChoiceButton* UExpeditionFlowWidget::Button(UPanelWidget* Parent, const FString& Caption,
	EExpeditionUIAction Action, bool bEnabled, const FString& Reason, const UUnitDefinition* Portrait)
{
	UExpeditionChoiceButton* B = WidgetTree->ConstructWidget<UExpeditionChoiceButton>();
	B->OwnerPanel = this; B->Action = Action; B->SetIsEnabled(bEnabled && !bProcessing);
	UDungeonButtonHost* Host = WidgetTree->ConstructWidget<UDungeonButtonHost>();
	Host->SetContent(B);
	Host->AttachButton(B, Action == EExpeditionUIAction::ConfirmDeparture);
	Host->SetHint({Caption, Reason});
	UTextBlock* Label = Text(B, Caption);
	if (Portrait && Portrait->Icon)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		B->SetContent(Row);
		DungeonUI::AddPortrait(*WidgetTree, *Row, Portrait->Icon, Action == EExpeditionUIAction::Hire ? 36.f : 56.f);
		Row->AddChildToHorizontalBox(Label)->SetVerticalAlignment(VAlign_Center);
	}
	Host->OnCommand.AddUniqueDynamic(B, &UExpeditionChoiceButton::Choose);
	Parent->AddChild(Host);
	if (auto* VerticalSlot = Cast<UVerticalBoxSlot>(Host->Slot)) { VerticalSlot->SetPadding(FMargin(0, 3)); }
	if (auto* HorizontalSlot = Cast<UHorizontalBoxSlot>(Host->Slot)) { HorizontalSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); }
	return B;
}

void UExpeditionFlowWidget::ShowTown() { Show(true); }
void UExpeditionFlowWidget::ShowPreparation() { Show(false); }
void UExpeditionFlowWidget::Show(bool bTown)
{
	UHeroProgressionWidget::CloseForPlayer(GetOwningPlayer());
	bTownScreen = bTown; bConfirmingDeparture = false;
	PartyError.Reset(); HireError.Reset(); DepartureError.Reset();
	SetVisibility(ESlateVisibility::Visible); Refresh();
	if (APlayerController* PC = GetOwningPlayer()) { PC->SetInputMode(FInputModeUIOnly()); PC->bShowMouseCursor = true; }
}

UFloorDefinition* UExpeditionFlowWidget::GetFirstFloor() const
{
	const ADungeonBattleGameMode* GM = GetWorld()->GetAuthGameMode<ADungeonBattleGameMode>();
	if (!GM || !GM->ExpeditionDefinition || GM->ExpeditionDefinition->Floors.IsEmpty()) { return nullptr; }
	return GM->ExpeditionDefinition->Floors[0].LoadSynchronous();
}

void UExpeditionFlowWidget::Refresh()
{
	Rows->ClearChildren(); Rows->SetIsEnabled(!bProcessing);
	StartButton->ClearChildren();
	if (bTownScreen) { BuildTown(); } else { BuildPreparation(); }
}

void UExpeditionFlowWidget::HeroCard(UPanelWidget* Parent, const FGuid& Id)
{
	const FHeroRecord* H = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>()->FindHero(Id);
	if (!H || H->bPermanentlyDead) { return; }
	const UUnitDefinition* Def = H->Definition.LoadSynchronous();

	const FString Points = H->UnspentPoints > 0 ? FString::Printf(TEXT(" • Очки: %d"), H->UnspentPoints) : FString();
	UExpeditionChoiceButton* Card = Button(Parent, FString::Printf(TEXT("%s\n%s • Уровень %d\nHP: %d/%d%s"),
		*H->Name.ToString(), Def ? *Def->DisplayName.ToString() : TEXT("Класс недоступен"), H->Level, H->Health, H->MaxHealth, *Points),
		EExpeditionUIAction::Inspect, true, FString(), Def);
	Card->HeroId = Id;
	CastChecked<UDungeonButtonHost>(Card->GetParent())->bSelected = Id == InspectedHeroId;
}

void UExpeditionFlowWidget::BuildTown()
{
	const ADungeonBattleGameMode* GM = GetWorld()->GetAuthGameMode<ADungeonBattleGameMode>();
	UExpeditionSubsystem* E = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	const FExpeditionSaveState& State = E->CaptureState();
	const int32 Living = FTownRules::LivingCount(State);
	const auto Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	Rows->AddChild(Header);
	for (const FString& Title : {FString(TEXT("Город")), FString::Printf(TEXT("Золото: %lld"), State.TownGold), FString::Printf(TEXT("Герои: %d/6"), Living)})
	{
		auto* Heading = Text(Header, Title, true);
		CastChecked<UHorizontalBoxSlot>(Heading->Slot)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
	Rows->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UVerticalBox* Party = Panel(Columns);
	Text(Party, FString::Printf(TEXT("Отряд: %d/3"), State.SelectedHeroIds.Num()), true);
	for (const FGuid& Id : State.SelectedHeroIds) { HeroCard(Party, Id); }
	for (int32 LayoutSlot = State.SelectedHeroIds.Num(); LayoutSlot < 3; ++LayoutSlot) { Text(Party, TEXT("—   Свободное место"))->SetColorAndOpacity(Theme.Secondary); }

	const TArray<FGuid> Reserve = E->GetReserveIds();
	Text(Party, FString::Printf(TEXT("Резерв  •  %d"), Reserve.Num()), true);
	for (const FGuid& Id : Reserve) { HeroCard(Party, Id); }
	for (int32 LayoutSlot = Reserve.Num(); LayoutSlot < 6 - State.SelectedHeroIds.Num(); ++LayoutSlot) { Text(Party, TEXT("—   Свободное место"))->SetColorAndOpacity(Theme.Secondary); }
	if (Living == 0) { Text(Party, TEXT("Нет героев. Наймите героев для следующей экспедиции")); }
	Party->SetIsEnabled(!bConfirmingDeparture);

	UVerticalBox* Hero = Panel(Columns); Text(Hero, TEXT("Выбранный герой"), true);
	const FHeroRecord* H = E->FindHero(InspectedHeroId);
	if (!H || H->bPermanentlyDead) { InspectedHeroId.Invalidate(); Text(Hero, TEXT("Выберите героя")); }
	else
	{
		const UUnitDefinition* Def = H->Definition.LoadSynchronous();
		Text(Hero, FString::Printf(TEXT("%s\nКласс: %s\nУровень: %d\nHP: %d/%d\nПеремещение: %d\nСвободные очки: %d"),
			*H->Name.ToString(), Def ? *Def->DisplayName.ToString() : TEXT("?"), H->Level, H->Health, H->MaxHealth, Def ? Def->MovePoints + H->MovementBonus : 0, H->UnspentPoints));
		Text(Hero, H->Level >= 8 ? TEXT("Максимальный уровень") : FString::Printf(TEXT("Опыт: %s / %s\nДо следующего уровня: %s XP"),
			*XP(H->ExperienceSixths), *XP(FHeroProgressionRules::NextLevelExperienceSixths(H->Level)),
			*XP(FHeroProgressionRules::NextLevelExperienceSixths(H->Level) - H->ExperienceSixths)));
		Text(Hero, TEXT("Экипированные способности"), true);
		const TArray<FUnitAbilityState> Loadout = FHeroProgressionRules::BuildLoadout(*H);
		for (int32 LayoutSlot = 0; LayoutSlot < 2; ++LayoutSlot)
		{
			const FResolvedAbility* Resolved = Loadout.IsValidIndex(LayoutSlot) ? &Loadout[LayoutSlot].Ability : nullptr;
			const UAbilityDefinition* Ability = Resolved ? Resolved->Definition.Get() : nullptr;
			UTextBlock* Label = Text(Hero, FString::Printf(TEXT("[ %d ] %s"), LayoutSlot + 1,
				LayoutSlot >= H->OpenAbilitySlots ? TEXT("Откроется на уровне 3") : Ability ? *Ability->DisplayName.ToString() : TEXT("Не назначено")));
			Label->RemoveFromParent();
			auto* SlotHost = WidgetTree->ConstructWidget<UDungeonButtonHost>();
			SlotHost->SetBrushColor(FLinearColor::Transparent);
			SlotHost->SetContent(Label);
			SlotHost->SetDetails(Ability && LayoutSlot < H->OpenAbilitySlots
				? UAbilityButtonWidget::MakeTooltipText(*Resolved).ToString() : Label->GetText().ToString());
			Hero->AddChild(SlotHost);
		}
		Button(Hero, TEXT("Развитие и оснащение"), EExpeditionUIAction::Progression);
		const bool InParty = State.SelectedHeroIds.Contains(H->HeroId);
		const FString Reason = !InParty && E->GetVacantPartySlots() == 0 ? TEXT("В отряде уже 3 героя") : FString();
		Button(Hero, InParty ? TEXT("В резерв") : TEXT("В отряд"), EExpeditionUIAction::Move, Reason.IsEmpty(), Reason);
		if (!Reason.IsEmpty()) { Text(Hero, Reason); }
	}
	if (!PartyError.IsEmpty()) { Text(Hero, PartyError); }
	Hero->SetIsEnabled(!bConfirmingDeparture);

	UVerticalBox* Right = Panel(Columns); Text(Right, TEXT("Цель экспедиции"), true);
	UFloorDefinition* First = GetFirstFloor();
	const UExpeditionDefinition* Route = GM ? GM->ExpeditionDefinition.Get() : nullptr;
	const bool Available = Route && !Route->Goal.IsEmpty() && First && First->Scenario && First->Battlefield && First->bRequirePreparationConfirmation && GM->GridActor;
	if (Route)
	{
		Text(Right, Route->Goal.ToString());
		Text(Right, FString::Printf(TEXT("Целевой этаж: %d   •   За доставку: %d золота"), Route->TargetDepth, Route->DeliveryRewardGold));
		if (!Route->UnlockMilestoneDescription.IsEmpty()) { Text(Right, TEXT("Открывает: ") + Route->UnlockMilestoneDescription.ToString()); }
	}
	if (First && First->Scenario)
	{
		Text(Right, TEXT("Первый этаж: ") + First->Scenario->MainObjective.ToString()); Text(Right, Rewards(First));
	}
	Text(Right, TEXT("Найм"), true);
	Text(Right, FString::Printf(TEXT("Цена: %s   •   Свободных мест: %d/6\nОсталось наймов: %d/2"),
		E->GetHirePrice() == 0 ? TEXT("Бесплатно") : *FString::Printf(TEXT("%d золота"), E->GetHirePrice()), 6 - Living, 2 - State.HiresThisVisit));
	TArray<FString> HireReasons;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		UUnitDefinition* Def = State.HireCatalog.IsValidIndex(Index) ? State.HireCatalog[Index].LoadSynchronous() : nullptr;
		const FString Reason = E->GetHireUnavailableReason(Def);
		UExpeditionChoiceButton* Hire = Button(Right, TEXT("Нанять: ") + (Def ? Def->DisplayName.ToString() : TEXT("Класс не назначен")),
			EExpeditionUIAction::Hire, Reason.IsEmpty() && !bConfirmingDeparture, Reason, Def); Hire->HireClass = Def;
		CastChecked<UDungeonButtonHost>(Hire->GetParent())->SetHint({
			FString::Printf(TEXT("Цена: %d золота • Осталось наймов: %d"), E->GetHirePrice(), 2 - State.HiresThisVisit),
			Reason.IsEmpty() && bConfirmingDeparture ? TEXT("Завершите подтверждение выхода") : Reason});
		if (!Reason.IsEmpty()) { HireReasons.AddUnique(Reason); }
	}
	for (const FString& Reason : HireReasons) { Text(Right, Reason)->SetColorAndOpacity(Theme.Area); }
	if (!HireError.IsEmpty()) { Text(Right, HireError); }

	Text(Rows, TEXT("Можно вернуться раньше и сохранить добычу. При гибели всего отряда добыча экспедиции теряется"));
	const FString Reason = !Available ? TEXT("Экспедиция недоступна") : State.SelectedHeroIds.IsEmpty() ? TEXT("Добавьте хотя бы одного героя") : FString();
	if (!Reason.IsEmpty()) { Text(Rows, Reason); }
	if (!DepartureError.IsEmpty()) { Text(Rows, DepartureError); }
	if (!bConfirmingDeparture)
	{
		Text(StartButton, TEXT("В подземелье"));
		Rows->AddChild(StartHost);
		StartButton->SetIsEnabled(!bProcessing && Reason.IsEmpty());
		StartHost->SetHint({TEXT("Отправиться"), Reason});
	}
	else
	{
		StartButton->SetIsEnabled(false);
		Text(Rows, FString::Printf(TEXT("Неполный состав: свободных мест — %d, героев в резерве — %d. До возвращения пополнить отряд нельзя."), E->GetVacantPartySlots(), Reserve.Num()))->SetColorAndOpacity(Theme.Area);
		UHorizontalBox* Choices = WidgetTree->ConstructWidget<UHorizontalBox>(); Rows->AddChild(Choices);
		Button(Choices, TEXT("Отправиться"), EExpeditionUIAction::ConfirmDeparture);
		Button(Choices, TEXT("Вернуться к сбору"), EExpeditionUIAction::CancelDeparture);
	}
}

void UExpeditionFlowWidget::BuildPreparation()
{
	UBattleSubsystem* B = GetWorld()->GetSubsystem<UBattleSubsystem>();
	const UExpeditionSubsystem* E = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	Text(Rows, FString::Printf(TEXT("Подготовка • Этаж %d"), E->GetExpedition().Depth), true);
	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
	Rows->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	const auto& Run = E->GetExpedition();
	const auto& Scenario = B->GetScenario();
	UVerticalBox* Brief = Panel(Columns);
	Text(Brief, TEXT("Задача этажа"), true);
	Text(Brief, Scenario.MainObjective.ToString());
	if (Scenario.Type == EScenarioType::OpenPassage || Scenario.Type == EScenarioType::ProtectSource)
	{
		const bool bPassage = Scenario.Type == EScenarioType::OpenPassage;
		Text(Brief, bPassage
			? FString::Printf(TEXT("После активации печатей защищайте механизм. Фаз намерений: %d."), Scenario.PassageIntentPhases)
			: FString::Printf(TEXT("Защищайте источник. Фаз намерений: %d."), Scenario.ProtectionIntentPhases));
		Text(Brief, TEXT("Если объект разрушен, останется только отход через вход."));
	}
	Text(Brief, TEXT("Награды"), true);
	const bool bCache = B->GetObjects().ContainsByPredicate([](const FObjectiveObjectState& O) { return O.Type == EObjectiveObjectType::Cache; });
	if (const auto* Floor = B->GetFloorDefinition())
	{
		Text(Brief, FString::Printf(TEXT("Выход вперёд: %d золота."), Floor->MainRewardGold));
	}
	Text(Brief, bCache ? TEXT("Открытие тайника: 30 золота.") : TEXT("На этаже нет тайника."));
	if (Run.Depth == Run.TargetDepth && !Run.RelicId.IsNone()) { Text(Brief, TEXT("Основная награда включает реликвию.")); }
	Text(Brief, TEXT("Цель экспедиции"), true);
	Text(Brief, Run.Goal.ToString());
	Text(Brief, FString::Printf(TEXT("За доставку: %d золота"), Run.DeliveryRewardGold));

	UVerticalBox* Party = Panel(Columns);
	Text(Party, TEXT("Отряд"), true);
	for (const FGuid& Id : Run.ParticipantIds)
	{
		const FHeroRecord* H = E->FindHero(Id);
		if (!H) { continue; }
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Party->AddChild(Row);
		if (auto* Def = H->Definition.LoadSynchronous(); Def && Def->Icon) { DungeonUI::AddPortrait(*WidgetTree, *Row, Def->Icon, 64.f); }
		Text(Row, FString::Printf(TEXT("%s  •  Уровень %d\nHP %d/%d   •   XP %s"), *H->Name.ToString(), H->Level, H->Health, H->MaxHealth, *XP(H->ExperienceSixths)));
	}
	Text(Party, TEXT("Эвакуация"), true);
	Text(Party, TEXT("Выполните задачу и выйдите вперёд за основной наградой. Здоровье переносится на следующий этаж."));
	Text(Party, TEXT("Отход через вход завершает экспедицию без основной награды этажа. Выжившие сохраняют добычу."));
	Text(Party, FString::Printf(TEXT("В запасе: %lld золота. При гибели всего отряда добыча теряется."), Run.LootGold));
	UVerticalBox* Body = Panel(Columns);
	Text(Body, FString::Printf(TEXT("Первая волна  •  %d"), B->GetLivingMonsters().Num()), true);
	for (const AMonsterUnit* Monster : B->GetLivingMonsters())
	{
		Text(Body, FString::Printf(TEXT("%s — (%d,%d), HP %d/%d"), *Monster->Definition->DisplayName.ToString(), Monster->GridPosition.X, Monster->GridPosition.Y, Monster->Health, Monster->GetMaxHealth()));
	}
	Text(Body, TEXT("Объекты и зоны"), true);
	for (const FObjectiveObjectState& Object : B->GetObjects())
	{
		const TCHAR* Kind = Object.Type == EObjectiveObjectType::Seal ? TEXT("Печать") : Object.Type == EObjectiveObjectType::Cache ? TEXT("Тайник") : Object.Type == EObjectiveObjectType::Source ? TEXT("Источник") : TEXT("Механизм");
		FString Line = FString::Printf(TEXT("%s: (%d,%d)"), Kind, Object.Position.X, Object.Position.Y);
		if (Object.MaxHealth > 0) { Line += FString::Printf(TEXT(", HP %d/%d"), Object.Health, Object.MaxHealth); }
		Text(Body, Line);
	}
	auto Zone = [&](const TCHAR* Label, const TArray<FIntPoint>& Tiles)
	{
		FString Line = Label;
		for (const FIntPoint Tile : Tiles) { Line += FString::Printf(TEXT(" (%d,%d)"), Tile.X, Tile.Y); }
		Text(Body, Line);
	};
	Zone(TEXT("Вход:"), B->GetEvacuationState().EntranceTiles); Zone(TEXT("Выход:"), B->GetEvacuationState().ExitTiles);
	StartHost->SetHint({});
	Text(StartButton, TEXT("Начать бой")); Rows->AddChild(StartHost); StartButton->SetIsEnabled(!bProcessing);
}

void UExpeditionFlowWidget::HandleAction(EExpeditionUIAction Action, const FGuid& Id, UUnitDefinition* HireClass)
{
	if (bProcessing) { return; }
	UExpeditionSubsystem* E = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	if (!bTownScreen)
	{
		if (Action != EExpeditionUIAction::Depart) { return; }
		TGuardValue<bool> Guard(bProcessing, true); Rows->SetIsEnabled(false);
		SetVisibility(ESlateVisibility::Collapsed);
		if (APlayerController* PC = GetOwningPlayer()) { PC->SetInputMode(FInputModeGameAndUI()); }
		const bool bConfirmed = GetWorld()->GetSubsystem<UBattleSubsystem>()->ConfirmPreparation();
		UDungeonAudioSubsystem::Play(this, bConfirmed ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
		return;
	}
	if (E->GetExpedition().Phase != EExpeditionPhase::Town) { return; }
	if (Action == EExpeditionUIAction::CancelDeparture)
	{
		if (bConfirmingDeparture) UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel);
		bConfirmingDeparture = false; Refresh(); return;
	}
	if (bConfirmingDeparture && Action != EExpeditionUIAction::ConfirmDeparture) { return; }
	if (Action == EExpeditionUIAction::Progression)
	{
		UHeroProgressionWidget* Progression = UHeroProgressionWidget::Open(GetOwningPlayer(), InspectedHeroId, FSimpleDelegate::CreateWeakLambda(this, [this]()
		{
			Refresh();
			SetIsFocusable(true);
			SetUserFocus(GetOwningPlayer());
		}));
		UDungeonAudioSubsystem::Play(this, Progression ? EDungeonSound::UIClick : EDungeonSound::UIReject);
		return;
	}
	if (Action == EExpeditionUIAction::Inspect)
	{
		if (InspectedHeroId != Id) UDungeonAudioSubsystem::Play(this, EDungeonSound::UISelect);
		InspectedHeroId = Id; Refresh(); return;
	}
	if (Action == EExpeditionUIAction::Depart || Action == EExpeditionUIAction::ConfirmDeparture)
	{
		if (E->CaptureState().SelectedHeroIds.IsEmpty())
		{
			DepartureError = TEXT("Добавьте хотя бы одного героя");
			UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
			Refresh(); return;
		}
		if (Action == EExpeditionUIAction::Depart && E->GetVacantPartySlots() > 0 && !E->GetReserveIds().IsEmpty())
		{
			bConfirmingDeparture = true;
			UDungeonAudioSubsystem::Play(this, EDungeonSound::UIClick);
			Refresh(); return;
		}
		Depart(); return;
	}
	{
		TGuardValue<bool> Guard(bProcessing, true); Rows->SetIsEnabled(false);
		if (Action == EExpeditionUIAction::Hire)
		{
			FGuid Hired;
			const bool bHired = E->HireHero(HireClass, FText(), E->CaptureState().TownVisitId, FGuid::NewGuid(), Hired, HireError);
			if (bHired) { InspectedHeroId = Hired; }
			UDungeonAudioSubsystem::Play(this, bHired ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
		}
		else if (Action == EExpeditionUIAction::Move)
		{
			TArray<FGuid> Party = E->CaptureState().SelectedHeroIds;
			if (Party.Contains(InspectedHeroId)) { Party.Remove(InspectedHeroId); } else { Party.Add(InspectedHeroId); }
			const bool bSelected = E->SelectTownParty(Party, PartyError);
			UDungeonAudioSubsystem::Play(this, bSelected ? EDungeonSound::UISelect : EDungeonSound::UIReject);
		}
	}
	Refresh();
}

void UExpeditionFlowWidget::Depart()
{
	ADungeonBattleGameMode* GM = GetWorld()->GetAuthGameMode<ADungeonBattleGameMode>();
	UExpeditionSubsystem* E = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	UBattleSubsystem* B = GetWorld()->GetSubsystem<UBattleSubsystem>();
	UFloorDefinition* First = GetFirstFloor();
	if (!GM || !GM->ExpeditionDefinition || GM->ExpeditionDefinition->Goal.IsEmpty() || !First || !First->bRequirePreparationConfirmation)
	{
		DepartureError = TEXT("Экспедиция недоступна: назначьте маршрут и подготовку первого этажа");
		UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject);
		Refresh(); return;
	}
	UHeroProgressionWidget::CloseForPlayer(GetOwningPlayer());
	bool bStarted = false;
	{
		TGuardValue<bool> Guard(bProcessing, true); Rows->SetIsEnabled(false);
		const FExpeditionSaveState Before = E->CaptureState();
		bStarted = E->StartSelectedExpedition(*GM->ExpeditionDefinition, bConfirmingDeparture, DepartureError);
		if (bStarted && !E->StartFloor(*B, First, GM->GridActor, DepartureError))
		{
			bStarted = false;
			FString RestoreError; E->RestoreState(Before, RestoreError);
		}
		bConfirmingDeparture = false;
	}
	UDungeonAudioSubsystem::Play(this, bStarted ? EDungeonSound::UIConfirm : EDungeonSound::UIReject);
	Refresh();
}
