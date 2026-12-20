#include "UI/ExpeditionFlowWidget.h"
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
	Background->SetPadding(FMargin(24)); Background->SetBrushColor(FLinearColor(.035f, .035f, .035f, 1));
	WidgetTree->RootWidget = Background;
	Rows = WidgetTree->ConstructWidget<UVerticalBox>(); Background->SetContent(Rows);
	StartButton = WidgetTree->ConstructWidget<UExpeditionChoiceButton>(UExpeditionChoiceButton::StaticClass(), TEXT("FlowConfirmButton"));
	StartButton->OwnerPanel = this; StartButton->Action = EExpeditionUIAction::Depart;
	StartHost = WidgetTree->ConstructWidget<UDungeonButtonHost>();
	StartHost->SetContent(StartButton);
	StartHost->AttachButton(StartButton, true);
	StartHost->OnCommand.AddUniqueDynamic(StartButton, &UExpeditionChoiceButton::Choose);
}

UTextBlock* UExpeditionFlowWidget::Text(UPanelWidget* Parent, const FString& Value, int32 FontSize)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>();
	T->SetText(FText::FromString(Value)); T->SetMargin(FMargin(4, 5));
	// Explicit wrapping gives scroll-panel rows their final height during the first layout pass.
	// Button captions already have intentional line breaks and must not wrap at their desired width.
	if (Parent != Rows && !Cast<UButton>(Parent))
	{
		const float Width = UWidgetLayoutLibrary::GetViewportSize(this).X / FMath::Max(.1f, UWidgetLayoutLibrary::GetViewportScale(this));
		T->SetWrapTextAt(FMath::Max(180.f, bTownScreen ? (Width - 48.f) / 3.f - 52.f : Width - 100.f));
	}
	if (Cast<UButton>(Parent))
	{
		T->SetFont(UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this)).Body);
		T->SetColorAndOpacity(FSlateColor::UseForeground());
	}
	else
	{
		FSlateFontInfo Font = T->GetFont(); Font.Size = FontSize; T->SetFont(Font);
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
	UBorder* Frame = WidgetTree->ConstructWidget<UBorder>(); Frame->SetPadding(FMargin(2));
	Frame->SetBrushColor(Id == InspectedHeroId ? FLinearColor(.85f, .85f, .85f) : FLinearColor(.16f, .16f, .16f));
	Parent->AddChild(Frame);
	const FString Points = H->UnspentPoints > 0 ? FString::Printf(TEXT(" • Очки: %d"), H->UnspentPoints) : FString();
	UExpeditionChoiceButton* Card = Button(Frame, FString::Printf(TEXT("%s\n%s • Уровень %d\nHP: %d/%d%s"),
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
	Text(Rows, FString::Printf(TEXT("Город                    Золото: %lld                    Герои: %d/6"), E->GetTownGold(), Living), 24);
	UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
	Rows->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UVerticalBox* Party = Panel(Columns);
	Text(Party, FString::Printf(TEXT("Отряд: %d/3"), State.SelectedHeroIds.Num()), 21);
	for (const FGuid& Id : State.SelectedHeroIds) { HeroCard(Party, Id); }
	for (int32 LayoutSlot = State.SelectedHeroIds.Num(); LayoutSlot < 3; ++LayoutSlot) { Text(Party, TEXT("[ — ] Свободное место")); }
	Text(Party, TEXT("Резерв"), 21);
	const TArray<FGuid> Reserve = E->GetReserveIds();
	for (const FGuid& Id : Reserve) { HeroCard(Party, Id); }
	for (int32 LayoutSlot = Reserve.Num(); LayoutSlot < 6 - State.SelectedHeroIds.Num(); ++LayoutSlot) { Text(Party, TEXT("[ — ] Свободное место")); }
	if (Living == 0) { Text(Party, TEXT("Нет героев. Наймите героев для следующей экспедиции")); }
	Party->SetIsEnabled(!bConfirmingDeparture);

	UVerticalBox* Hero = Panel(Columns); Text(Hero, TEXT("Выбранный герой"), 21);
	const FHeroRecord* H = E->FindHero(InspectedHeroId);
	if (!H || H->bPermanentlyDead) { InspectedHeroId.Invalidate(); Text(Hero, TEXT("Выберите героя")); }
	else
	{
		const UUnitDefinition* Def = H->Definition.LoadSynchronous();
		Text(Hero, FString::Printf(TEXT("%s\nКласс: %s\nУровень: %d\nHP: %d/%d\nПеремещение: %d\nСвободные очки: %d"),
			*H->Name.ToString(), Def ? *Def->DisplayName.ToString() : TEXT("?"), H->Level, H->Health, H->MaxHealth, Def ? Def->MovePoints : 0, H->UnspentPoints));
		Text(Hero, H->Level >= 8 ? TEXT("Максимальный уровень") : FString::Printf(TEXT("Опыт: %s / %s\nДо следующего уровня: %s XP"),
			*XP(H->ExperienceSixths), *XP(FHeroProgressionRules::NextLevelExperienceSixths(H->Level)),
			*XP(FHeroProgressionRules::NextLevelExperienceSixths(H->Level) - H->ExperienceSixths)));
		Text(Hero, TEXT("Экипированные способности"), 19);
		const TArray<FUnitAbilityState> Loadout = FHeroProgressionRules::BuildLoadout(*H);
		Button(Hero, TEXT("Развитие и оснащение"), EExpeditionUIAction::Progression);
		for (int32 LayoutSlot = 0; LayoutSlot < 2; ++LayoutSlot)
		{
			const FResolvedAbility* Resolved = Loadout.IsValidIndex(LayoutSlot) ? &Loadout[LayoutSlot].Ability : nullptr;
			const UAbilityDefinition* Ability = Resolved ? Resolved->Definition.Get() : nullptr;
			UTextBlock* Label = Text(Hero, FString::Printf(TEXT("[ %d ] %s"), LayoutSlot + 1,
				LayoutSlot >= H->OpenAbilitySlots ? FHeroProgressionRules::LockedSlotReason : Ability ? *Ability->DisplayName.ToString() : TEXT("Не назначено")));
			Label->RemoveFromParent();
			auto* SlotHost = WidgetTree->ConstructWidget<UDungeonButtonHost>();
			SlotHost->SetBrushColor(FLinearColor::Transparent);
			SlotHost->SetContent(Label);
			SlotHost->SetDetails(Ability && LayoutSlot < H->OpenAbilitySlots
				? UAbilityButtonWidget::MakeTooltipText(*Resolved).ToString() : Label->GetText().ToString());
			Hero->AddChild(SlotHost);
		}
		const bool InParty = State.SelectedHeroIds.Contains(H->HeroId);
		const FString Reason = !InParty && E->GetVacantPartySlots() == 0 ? TEXT("В отряде уже 3 героя") : FString();
		Button(Hero, InParty ? TEXT("В резерв") : TEXT("В отряд"), EExpeditionUIAction::Move, Reason.IsEmpty(), Reason);
		if (!Reason.IsEmpty()) { Text(Hero, Reason); }
	}
	if (!PartyError.IsEmpty()) { Text(Hero, PartyError); }
	Hero->SetIsEnabled(!bConfirmingDeparture);

	UVerticalBox* Right = Panel(Columns); Text(Right, TEXT("Цель экспедиции"), 21);
	UFloorDefinition* First = GetFirstFloor();
	const UExpeditionDefinition* Route = GM ? GM->ExpeditionDefinition.Get() : nullptr;
	const bool Available = Route && !Route->Goal.IsEmpty() && First && First->Scenario && First->Battlefield && First->bRequirePreparationConfirmation && GM->GridActor;
	if (Route)
	{
		Text(Right, Route->Goal.ToString());
		Text(Right, FString::Printf(TEXT("Целевой этаж: %d\nЗа доставку: %d золота"), Route->TargetDepth, Route->DeliveryRewardGold));
		if (!Route->UnlockMilestoneDescription.IsEmpty()) { Text(Right, TEXT("Открывает: ") + Route->UnlockMilestoneDescription.ToString()); }
	}
	if (First && First->Scenario)
	{
		Text(Right, TEXT("Первый этаж: ") + First->Scenario->MainObjective.ToString()); Text(Right, Rewards(First));
	}
	Text(Right, TEXT("Найм"), 21);
	Text(Right, FString::Printf(TEXT("Цена: %s\nСвободных мест: %d/6\nОсталось наймов: %d/2"),
		E->GetHirePrice() == 0 ? TEXT("Бесплатно") : *FString::Printf(TEXT("%d золота"), E->GetHirePrice()), 6 - Living, 2 - State.HiresThisVisit));
	for (int32 Index = 0; Index < 3; ++Index)
	{
		UUnitDefinition* Def = State.HireCatalog.IsValidIndex(Index) ? State.HireCatalog[Index].LoadSynchronous() : nullptr;
		const FString Reason = E->GetHireUnavailableReason(Def);
		UExpeditionChoiceButton* Hire = Button(Right, TEXT("Нанять: ") + (Def ? Def->DisplayName.ToString() : TEXT("Класс не назначен")),
			EExpeditionUIAction::Hire, Reason.IsEmpty() && !bConfirmingDeparture, Reason, Def); Hire->HireClass = Def;
		CastChecked<UDungeonButtonHost>(Hire->GetParent())->SetHint({
			FString::Printf(TEXT("Цена: %d золота • Осталось наймов: %d"), E->GetHirePrice(), 2 - State.HiresThisVisit),
			Reason.IsEmpty() && bConfirmingDeparture ? TEXT("Завершите подтверждение выхода") : Reason});
		if (!Reason.IsEmpty()) { Text(Right, Reason, 14); }
	}
	if (!HireError.IsEmpty()) { Text(Right, HireError); }

	Text(Rows, TEXT("Можно вернуться раньше и сохранить добычу. При гибели всего отряда добыча экспедиции теряется"), 15);
	const FString Reason = !Available ? TEXT("Экспедиция недоступна") : State.SelectedHeroIds.IsEmpty() ? TEXT("Добавьте хотя бы одного героя") : FString();
	if (!Reason.IsEmpty()) { Text(Rows, Reason); }
	if (!DepartureError.IsEmpty()) { Text(Rows, DepartureError); }
	Text(StartButton, TEXT("В подземелье"), 20); Rows->AddChild(StartHost);
	StartButton->SetIsEnabled(!bProcessing && !bConfirmingDeparture && Reason.IsEmpty());
	StartHost->SetHint({TEXT("Отправиться"), Reason});
	if (bConfirmingDeparture)
	{
		Text(Rows, FString::Printf(TEXT("Неполный состав: свободных мест — %d, героев в резерве — %d. Отправиться?"), E->GetVacantPartySlots(), Reserve.Num()));
		UHorizontalBox* Choices = WidgetTree->ConstructWidget<UHorizontalBox>(); Rows->AddChild(Choices);
		Button(Choices, TEXT("Отправиться"), EExpeditionUIAction::ConfirmDeparture);
		Button(Choices, TEXT("Вернуться к сбору"), EExpeditionUIAction::CancelDeparture);
	}
}

void UExpeditionFlowWidget::BuildPreparation()
{
	UBattleSubsystem* B = GetWorld()->GetSubsystem<UBattleSubsystem>();
	const UExpeditionSubsystem* E = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	Text(Rows, FString::Printf(TEXT("Подготовка • Этаж %d"), E->GetExpedition().Depth), 24);
	UVerticalBox* Body = Panel(Rows);
	Text(Body, TEXT("Цель: ") + E->GetExpedition().Goal.ToString());
	Text(Body, TEXT("Ближайшая задача: ") + B->GetScenario().MainObjective.ToString());
	Text(Body, Rewards(B->GetFloorDefinition()));
	for (const FGuid& Id : E->GetExpedition().ParticipantIds)
	{
		const FHeroRecord* H = E->FindHero(Id);
		if (H) { Text(Body, FString::Printf(TEXT("%s — HP %d/%d; XP %s"), *H->Name.ToString(), H->Health, H->MaxHealth, *XP(H->ExperienceSixths))); }
	}
	Text(Body, FString::Printf(TEXT("Первая волна: %d монстров. Объектов: %d."), B->GetLivingMonsters().Num(), B->GetObjects().Num()));
	for (const AMonsterUnit* Monster : B->GetLivingMonsters())
	{
		Text(Body, FString::Printf(TEXT("Противник: %s — (%d,%d), HP %d/%d"), *Monster->Definition->DisplayName.ToString(), Monster->GridPosition.X, Monster->GridPosition.Y, Monster->Health, Monster->GetMaxHealth()));
	}
	for (const FObjectiveObjectState& Object : B->GetObjects())
	{
		const TCHAR* Kind = Object.Type == EObjectiveObjectType::Seal ? TEXT("Печать") : Object.Type == EObjectiveObjectType::Cache ? TEXT("Тайник") : Object.Type == EObjectiveObjectType::Source ? TEXT("Источник") : TEXT("Механизм");
		Text(Body, FString::Printf(TEXT("%s: (%d,%d), HP %d/%d"), Kind, Object.Position.X, Object.Position.Y, Object.Health, Object.MaxHealth));
	}
	auto Zone = [&](const TCHAR* Label, const TArray<FIntPoint>& Tiles)
	{
		FString Line = Label;
		for (const FIntPoint Tile : Tiles) { Line += FString::Printf(TEXT(" (%d,%d)"), Tile.X, Tile.Y); }
		Text(Body, Line);
	};
	Zone(TEXT("Вход:"), B->GetEvacuationState().EntranceTiles); Zone(TEXT("Выход:"), B->GetEvacuationState().ExitTiles);
	StartHost->SetHint({});
	Text(StartButton, TEXT("Начать бой"), 20); Rows->AddChild(StartHost); StartButton->SetIsEnabled(!bProcessing);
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
		GetWorld()->GetSubsystem<UBattleSubsystem>()->ConfirmPreparation(); return;
	}
	if (E->GetExpedition().Phase != EExpeditionPhase::Town) { return; }
	if (Action == EExpeditionUIAction::CancelDeparture) { bConfirmingDeparture = false; Refresh(); return; }
	if (bConfirmingDeparture && Action != EExpeditionUIAction::ConfirmDeparture) { return; }
	if (Action == EExpeditionUIAction::Progression) { UHeroProgressionWidget::Open(GetOwningPlayer(), InspectedHeroId, FSimpleDelegate::CreateWeakLambda(this, [this]()
	{
		Refresh();
		SetIsFocusable(true);
		SetUserFocus(GetOwningPlayer());
	})); return; }
	if (Action == EExpeditionUIAction::Inspect) { InspectedHeroId = Id; Refresh(); return; }
	if (Action == EExpeditionUIAction::Depart || Action == EExpeditionUIAction::ConfirmDeparture)
	{
		if (E->CaptureState().SelectedHeroIds.IsEmpty()) { DepartureError = TEXT("Добавьте хотя бы одного героя"); Refresh(); return; }
		if (Action == EExpeditionUIAction::Depart && E->GetVacantPartySlots() > 0 && !E->GetReserveIds().IsEmpty())
		{ bConfirmingDeparture = true; Refresh(); return; }
		Depart(); return;
	}
	{
		TGuardValue<bool> Guard(bProcessing, true); Rows->SetIsEnabled(false);
		if (Action == EExpeditionUIAction::Hire)
		{
			FGuid Hired;
			if (E->HireHero(HireClass, FText(), E->CaptureState().TownVisitId, FGuid::NewGuid(), Hired, HireError)) { InspectedHeroId = Hired; }
		}
		else if (Action == EExpeditionUIAction::Move)
		{
			TArray<FGuid> Party = E->CaptureState().SelectedHeroIds;
			if (Party.Contains(InspectedHeroId)) { Party.Remove(InspectedHeroId); } else { Party.Add(InspectedHeroId); }
			E->SelectTownParty(Party, PartyError);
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
	{ DepartureError = TEXT("Экспедиция недоступна: назначьте маршрут и подготовку первого этажа"); Refresh(); return; }
	UHeroProgressionWidget::CloseForPlayer(GetOwningPlayer());
	{
		TGuardValue<bool> Guard(bProcessing, true); Rows->SetIsEnabled(false);
		const FExpeditionSaveState Before = E->CaptureState();
		if (E->StartSelectedExpedition(*GM->ExpeditionDefinition, bConfirmingDeparture, DepartureError)
			&& !E->StartFloor(*B, First, GM->GridActor, DepartureError))
		{
			FString RestoreError; E->RestoreState(Before, RestoreError);
		}
		bConfirmingDeparture = false;
	}
	Refresh();
}
