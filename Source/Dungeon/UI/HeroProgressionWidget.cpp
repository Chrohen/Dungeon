#include "UI/HeroProgressionWidget.h"
#include "Audio/DungeonAudioSubsystem.h"
#include "UI/DungeonControls.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/GameInstance.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Progression/HeroProgressionConfig.h"
#include "Progression/HeroProgressionRules.h"
#include "Data/UnitDefinition.h"
#include "Data/AbilityDefinition.h"
#include "Abilities/AbilityParams.h"
#include "UI/AbilityButtonWidget.h"
#include "UI/UIUtils.h"
#include "GameFramework/PlayerController.h"

void UProgressionButton::Choose()
{
	if (Panel && GetIsEnabled()) { Panel->Execute(Command, HeroId, ItemId, SlotIndex); }
}
UHeroProgressionWidget* UHeroProgressionWidget::Open(APlayerController* Player, FGuid HeroId, FSimpleDelegate OnClosed)
{
	if (!Player || !Player->GetGameInstance()) { return nullptr; }
	const auto* Expedition = Player->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	if (!Expedition) { return nullptr; }
	const auto& State = Expedition->GetExpedition();
	if (State.Phase != EExpeditionPhase::Town && !(State.Phase == EExpeditionPhase::Result
		&& !State.Results.IsEmpty() && State.Results.Last().IsCommitted() && State.Results.Last().IsMainRewardEligible()))
	{
		CloseForPlayer(Player);
		return nullptr;
	}
	TArray<UUserWidget*> Panels;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Player, Panels, StaticClass());
	for (UUserWidget* Existing : Panels)
	{
		if (Existing->GetOwningPlayer() == Player) { return CastChecked<UHeroProgressionWidget>(Existing); }
	}
	auto* Panel = CreateWidget<UHeroProgressionWidget>(Player, StaticClass());
	if (!Panel) { return nullptr; }
	Panel->Closed = OnClosed; Panel->SelectedHero = HeroId;
	Panel->AddToViewport(DungeonUI::HeroProgressionZOrder); Panel->Refresh();
	Panel->SetUserFocus(Player);
	return Panel;
}
void UHeroProgressionWidget::CloseForPlayer(APlayerController* Player)
{
	if (!Player) { return; }
	TArray<UUserWidget*> Panels;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Player, Panels, StaticClass());
	for (UUserWidget* Panel : Panels)
	{
		if (Panel->GetOwningPlayer() == Player) { CastChecked<UHeroProgressionWidget>(Panel)->Close(false); }
	}
}
void UHeroProgressionWidget::Close(bool bNotifyHost)
{
	if (bNotifyHost) UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel);
	const FSimpleDelegate OnClosed = Closed;
	Closed.Unbind();
	RemoveFromParent();
	if (bNotifyHost) { OnClosed.ExecuteIfBound(); }
}
void UHeroProgressionWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	auto* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(Theme.Background);
	Background->SetPadding(FMargin(24));
	WidgetTree->RootWidget = Background;
	auto* Layout = WidgetTree->ConstructWidget<UHorizontalBox>();
	Background->SetContent(Layout);
	auto Column = [&](float Weight)
	{
		auto* Box = WidgetTree->ConstructWidget<UVerticalBox>();
		auto* Cell = Layout->AddChildToHorizontalBox(Box);
		FSlateChildSize Size(ESlateSizeRule::Fill);
		Size.Value = Weight;
		Cell->SetSize(Size);
		Cell->SetPadding(FMargin(8,0));
		return Box;
	};
	auto* Side = Column(1);
	auto* Main = Column(4);
	Rows = Side;
	Heading(TEXT("Развитие"));
	auto* List = WidgetTree->ConstructWidget<UScrollBox>();
	Side->AddChildToVerticalBox(List)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Heroes = WidgetTree->ConstructWidget<UVerticalBox>();
	List->AddChild(Heroes);
	Choice(TEXT("Закрыть развитие"), EProgressionCommand::Close);
	Header = WidgetTree->ConstructWidget<UVerticalBox>();
	Main->AddChild(Header);
	Catalog = WidgetTree->ConstructWidget<UScrollBox>();
	Main->AddChildToVerticalBox(Catalog)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ContentRows = WidgetTree->ConstructWidget<UVerticalBox>();
	Catalog->AddChild(ContentRows);
}

FReply UHeroProgressionWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape)
	{
		if (bPreview) Execute(EProgressionCommand::Cancel, SelectedHero, NAME_None, 0);
		else Close(true);
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

UHorizontalBox* UHeroProgressionWidget::Line()
{
	auto* Box = WidgetTree->ConstructWidget<UHorizontalBox>();
	Rows->AddChildToVerticalBox(Box)->SetPadding(FMargin(0,4));
	return Box;
}

void UHeroProgressionWidget::Heading(const FString& Value)
{
	auto* Text = WidgetTree->ConstructWidget<UTextBlock>();
	Text->SetText(FText::FromString(Value));
	Text->SetFont(Theme.Heading);
	Text->SetColorAndOpacity(Theme.Accent);
	Text->SetMargin(FMargin(6,10));
	Rows->AddChild(Text);
}

void UHeroProgressionWidget::Label(const FString& Value, bool bAccent)
{
	auto* Text = WidgetTree->ConstructWidget<UTextBlock>();
	Text->SetText(FText::FromString(Value));
	Text->SetAutoWrapText(true);
	Text->SetMargin(FMargin(6,3));
	Text->SetFont(Theme.Body);
	Text->SetColorAndOpacity(bAccent ? Theme.Accent : Theme.Text);
	Rows->AddChild(Text);
}
UProgressionButton* UHeroProgressionWidget::Choice(const FString& Value, EProgressionCommand Command, bool Enabled, const FString& Reason, bool bActive, UHorizontalBox* Bar)
{
	auto* B = WidgetTree->ConstructWidget<UProgressionButton>(); B->Panel = this; B->Command = Command; B->HeroId = SelectedHero;
	B->SetIsEnabled(Enabled && !bProcessing);
	auto* Host = WidgetTree->ConstructWidget<UDungeonButtonHost>();
	Host->SetContent(B);
	Host->AttachButton(B, bActive || Command == EProgressionCommand::Confirm);
	Host->SetHint({Value, Enabled ? FString() : !Reason.IsEmpty() ? Reason :
		bPreview ? TEXT("Открыт предпросмотр сброса") : FString()});
	auto* Text = WidgetTree->ConstructWidget<UTextBlock>(); Text->SetText(FText::FromString(Value));
	Text->SetFont(Theme.Body);
	Text->SetAutoWrapText(Command == EProgressionCommand::Hero);
	Text->SetJustification(ETextJustify::Center);
	Text->SetColorAndOpacity(bActive && Enabled ? Theme.OnAccent : Theme.Text);
	B->SetContent(Text);
	if (Bar)
	{
		auto* Cell = Bar->AddChildToHorizontalBox(Host);
		Cell->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Cell->SetPadding(FMargin(2));
	}
	else Rows->AddChildToVerticalBox(Host)->SetPadding(FMargin(0,3));
	B->OnClicked.AddDynamic(B, &UProgressionButton::Choose); return B;
}
void UHeroProgressionWidget::Refresh()
{
	Heroes->ClearChildren();
	Header->ClearChildren();
	ContentRows->ClearChildren();
	Rows = Heroes;
	auto* E = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	const bool Town = E->GetExpedition().Phase == EExpeditionPhase::Town;
	TArray<FGuid> EligibleIds;
	for (const FHeroRecord& Hero : E->GetHeroes())
	{
		const bool Eligible = Town || (E->GetExpedition().Phase == EExpeditionPhase::Result
			&& !E->GetExpedition().Results.IsEmpty() && E->GetExpedition().Results.Last().IsMainRewardEligible()
			&& E->GetExpedition().Results.Last().GetSurvivorIds().Contains(Hero.HeroId));
		if (!Hero.bPermanentlyDead && Eligible) { EligibleIds.Add(Hero.HeroId); }
	}
	if (!EligibleIds.Contains(SelectedHero)) { SelectedHero = EligibleIds.IsEmpty() ? FGuid() : EligibleIds[0]; }
	for (FGuid Id : EligibleIds) { Choice(E->FindHero(Id)->Name.ToString(), EProgressionCommand::Hero, true, {}, Id == SelectedHero)->HeroId = Id; }
	Rows = Header;
	const FHeroRecord* H = E->FindHero(SelectedHero);
	if (!H) { Label(TEXT("Нет героев для развития")); return; }
	const auto* Def = H->Definition.LoadSynchronous();
	const auto* Config = Def ? Def->Progression.Get() : nullptr;
	Heading(FString::Printf(TEXT("%s    •    Уровень %d    •    Очки развития  %d"), *H->Name.ToString(), H->Level, H->UnspentPoints));
	const FString Next = H->Level >= 8 ? TEXT("Максимальный уровень") : FString::Printf(TEXT("Следующий уровень при %lld XP"), FHeroProgressionRules::NextLevelExperienceSixths(H->Level) / 6);
	Label(FString::Printf(TEXT("HP %d/%d     •     Перемещение %d     •     %.2f XP     •     %s     •     Золото города %lld"),
		H->Health, H->MaxHealth, Def ? Def->MovePoints + H->MovementBonus : 0, H->ExperienceSixths / 6.0, *Next, E->GetTownGold()));
	if (!Error.IsEmpty()) { Label(Error); }
	if (!Config) { Label(TEXT("Каталог развития недоступен")); return; }
	FHeroRespecPreview Preview; FString RespecReason;
	const bool CanPreview = E->PreviewRespec(H->HeroId, Preview, RespecReason);
	const auto* Spec = Config->FindAcquisition(H->SpecializationId);
	int32 HealthBuys = 0, MoveBuys = 0;
	for (FName Id : H->AcquisitionIds)
	{
		const auto* A = Config->FindAcquisition(Id);
		if (A && A->Kind == EHeroAcquisitionKind::Health) { ++HealthBuys; }
		if (A && A->Kind == EHeroAcquisitionKind::Movement) { ++MoveBuys; }
	}
	Label(FString::Printf(TEXT("Специализация — %s     •     Осталось покупок здоровья %d/2, перемещения %d/1"),
		Spec ? *Spec->DisplayName.ToString() : TEXT("не выбрана"), 2-HealthBuys, 1-MoveBuys));
	auto* Tabs = Line();
	Choice(TEXT("Приобретения"), EProgressionCommand::Acquisitions, true, {}, Page == 0, Tabs);
	Choice(TEXT("Специализация"), EProgressionCommand::Specialization, true, {}, Page == 1, Tabs);
	Choice(TEXT("Оснащение"), EProgressionCommand::Loadout, true, {}, Page == 2, Tabs);
	Choice(TEXT("Сброс в городе"), EProgressionCommand::Preview, CanPreview, RespecReason, bPreview, Tabs);
	Rows = ContentRows;
	TArray<FName> Directions;
	for (const auto& A : Config->Acquisitions) { Directions.AddUnique(A.DirectionId); }
	if (Page < 2)
	for (FName Direction : Directions)
	{
		if (Page == 1 && Direction.IsNone()) continue;
		const auto* DirectionStep = Config->FindStep(Direction, 4);
		FString DirectionName = DirectionStep ? DirectionStep->DisplayName.ToString() : FString();
		int32 Colon;
		if (DirectionName.FindLastChar(TEXT(':'), Colon)) { DirectionName = DirectionName.Left(Colon); }
		Heading(Direction.IsNone() ? TEXT("Характеристики") : TEXT("Направление: ") + DirectionName);
		for (const auto& A : Config->Acquisitions)
		{
			if (A.DirectionId != Direction || (A.Kind == EHeroAcquisitionKind::Specialization) != (Page == 1)) { continue; }
			FHeroRecord Trial = *H; FString Reason;
			const bool CanBuy = FHeroProgressionRules::Purchase(Trial, A.AcquisitionId, Reason);
			const bool Owned = H->AcquisitionIds.Contains(A.AcquisitionId);
			const auto* Previous = A.Step > 1 ? Config->FindStep(Direction, A.Step-1) : nullptr;
			auto* Card = WidgetTree->ConstructWidget<UBorder>();
			Card->SetBrush(Theme.Surface);
			Card->SetPadding(FMargin(14,8));
			ContentRows->AddChildToVerticalBox(Card)->SetPadding(FMargin(0,3));
			auto* Split = WidgetTree->ConstructWidget<UHorizontalBox>();
			Card->SetContent(Split);
			Rows = WidgetTree->ConstructWidget<UVerticalBox>();
			Split->AddChildToHorizontalBox(Rows)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			const bool Selected = A.AcquisitionId == H->SpecializationId;
			const bool Complete = Owned && !(A.Kind == EHeroAcquisitionKind::Health && HealthBuys < 2);
			const FString State = Selected ? TEXT("Выбрано") : Complete ? TEXT("Изучено") : CanBuy ? TEXT("Доступно") : TEXT("Заблокировано");
			Label(A.DisplayName.ToString() + TEXT("    •    ") + State, CanBuy || Selected);
			FString Requirements = TEXT("1 очко");
			if (Previous) Requirements += TEXT("    •    Требуется ") + Previous->DisplayName.ToString();
			if (Page == 1) Requirements += TEXT("    •    Только одна специализация");
			if (const auto* Target = Config->FindAbility(A.AbilityId); Target && Target->Ability.Ability && A.Kind != EHeroAcquisitionKind::LearnAbility)
				Requirements += TEXT("    •    ") + Target->Ability.Ability->DisplayName.ToString();
			Label(Requirements);
			if (!CanBuy && !Complete && (!Previous || H->AcquisitionIds.Contains(Previous->AcquisitionId) || !H->UnspentPoints)) Label(Reason);
			if (A.Kind == EHeroAcquisitionKind::Health) Label(TEXT("+1 к максимуму HP"));
			if (A.Kind == EHeroAcquisitionKind::Movement) Label(TEXT("+1 к перемещению"));
			if (A.Kind == EHeroAcquisitionKind::LearnAbility)
			{
				const auto* Entry = Config->FindAbility(A.AbilityId);
				if (Entry && Entry->Ability.Ability)
					Label(TEXT("Изучить умение «") + Entry->Ability.Ability->DisplayName.ToString() + TEXT("»  ") + Entry->Ability.Ability->Description.ToString());
			}
			for (const auto& Change : A.Upgrade.Changes)
			{
				const TCHAR* Param = TEXT("");
				switch (Change.Key.Param)
				{
				case EAbilityParam::Cooldown: Param = TEXT("Перезарядка"); break;
				case EAbilityParam::MinRange: Param = TEXT("Минимальная дальность"); break;
				case EAbilityParam::MaxRange: Param = TEXT("Дальность"); break;
				case EAbilityParam::AreaSize: Param = TEXT("Размер области"); break;
				case EAbilityParam::EffectAmount: Param = TEXT("Сила эффекта"); break;
				case EAbilityParam::PushDistance: Param = TEXT("Дистанция смещения"); break;
				case EAbilityParam::StatusDuration: Param = TEXT("Длительность эффекта"); break;
				}
				Label(FString::Printf(TEXT("%s: %+d"), Param, Change.Value));
			}
			const auto& Traits = A.Upgrade.Traits;
			if (Traits.bChoosePushDistance) { Label(TEXT("Выбор смещения на 1 или 2 клетки")); }
			if (Traits.bChoosePushDirection) { Label(TEXT("Выбор толчка или притягивания")); }
			if (Traits.bChooseDamageOrPush) { Label(TEXT("Выбор урона или толчка")); }
			if (Traits.bChooseAreaSubset) { Label(TEXT("Выбор отдельных клеток области")); }
			if (Traits.bChooseDashStop) { Label(TEXT("Выбор остановки до цели")); }
			if (Traits.bFollowUpOnKill) { Label(TEXT("Отход на соседнюю клетку после убийства")); }
			if (Traits.bSafeAllyPull) { Label(TEXT("Притягивание союзников без урона столкновения")); }
			if (Traits.WoundedDamageBonus) { Label(FString::Printf(TEXT("Урон по раненым: %+d"), Traits.WoundedDamageBonus)); }
			if (Traits.CollisionDamageBonus) { Label(FString::Printf(TEXT("Урон столкновения: %+d"), Traits.CollisionDamageBonus)); }
			Rows = WidgetTree->ConstructWidget<UVerticalBox>();
			Split->AddChildToHorizontalBox(Rows)->SetVerticalAlignment(VAlign_Center);
			auto* Buy = Choice(Complete ? State : A.Kind == EHeroAcquisitionKind::Specialization ? TEXT("Выбрать") : TEXT("Приобрести"),
				EProgressionCommand::Purchase, CanBuy && !bPreview, Complete ? State : Reason, CanBuy);
			Rows = ContentRows;
			Buy->ItemId = A.AcquisitionId;
			FString Info = A.DisplayName.ToString() + TEXT(" • 1 очко");
			if (Previous) Info += TEXT("\nТребуется: ") + Previous->DisplayName.ToString();
			for (const auto& Learned : Trial.LearnedAbilities)
			{
				if (Learned.AbilityId != A.AbilityId) continue;
				FResolvedAbility Resolved;
				if (FAbilityParams::ResolveLearned(*Config, Learned, Resolved, Reason))
					Info += FString(CanBuy ? TEXT("\nПосле покупки\n") : TEXT("\nСейчас\n")) + UAbilityButtonWidget::MakeTooltipText(Resolved).ToString();
			}
			CastChecked<UDungeonButtonHost>(Buy->GetParent())->SetDetails(Info);
		}
	}
	if (Page == 2)
	{
		Label(TEXT("В бою умения идут в порядке слотов и расходуют одно общее действие за ход."));
		for (int32 SlotIndex = 0; SlotIndex < 2; ++SlotIndex)
		{
			if (SlotIndex >= H->OpenAbilitySlots) { Choice(TEXT("[2] Слот закрыт до уровня 3"), EProgressionCommand::Equip, false, FDungeonHint::Explain(EBattleActionResult::LockedAbilitySlot)); continue; }
			FName Current = H->AbilitySlots.IsValidIndex(SlotIndex) ? H->AbilitySlots[SlotIndex] : NAME_None;
			const auto* Entry = Config->FindAbility(Current);
			Heading(FString::Printf(TEXT("[%d] %s"), SlotIndex+1, Entry && Entry->Ability.Ability ? *Entry->Ability.Ability->DisplayName.ToString() : TEXT("Пустой слот")));
			auto* Options = Line();
			auto* Empty = Choice(TEXT("Снять способность"), EProgressionCommand::Equip, !bPreview && !Current.IsNone(),
				Current.IsNone() ? TEXT("Пустой слот") : FString(), false, Options); Empty->SlotIndex = SlotIndex;
			for (const auto& Learned : H->LearnedAbilities)
			{
				const auto* A = Config->FindAbility(Learned.AbilityId); if (!A || !A->Ability.Ability) { continue; }
				TArray<FName> Slots = H->AbilitySlots; Slots.SetNum(H->OpenAbilitySlots); Slots[SlotIndex] = Learned.AbilityId;
				FHeroRecord Trial = *H; FString Reason;
				const bool Valid = FHeroProgressionRules::SetLoadout(Trial, Slots, Reason);
				auto* B = Choice(A->Ability.Ability->DisplayName.ToString(), EProgressionCommand::Equip, Valid && Current != Learned.AbilityId, Current == Learned.AbilityId ? TEXT("Уже назначено") : Reason, Current == Learned.AbilityId, Options);
				B->SlotIndex = SlotIndex; B->ItemId = Learned.AbilityId;
				FResolvedAbility Resolved;
				if (FAbilityParams::ResolveLearned(*Config, Learned, Resolved, Reason)) { CastChecked<UDungeonButtonHost>(B->GetParent())->SetDetails(UAbilityButtonWidget::MakeTooltipText(Resolved).ToString()); }
			}
		}
		Choice(TEXT("Поменять слоты местами"), EProgressionCommand::Swap, H->OpenAbilitySlots == 2 && !bPreview,
			H->OpenAbilitySlots < 2 ? FDungeonHint::Explain(EBattleActionResult::LockedAbilitySlot) : FString());
	}

	if (bPreview && CanPreview)
	{
		Label(FString::Printf(TEXT("Полный сброс: %lld золота (в городе %lld). Вернётся %d очков; свободных станет %d.\nПокупки и специализация исчезнут. Слоты купленных умений освободятся. Стартовое умение останется изученным."), Preview.Price, E->GetTownGold(), Preview.ReturnedPoints, Preview.ResultingUnspentPoints));
		Choice(TEXT("Подтвердить сброс"), EProgressionCommand::Confirm, E->GetTownGold() >= Preview.Price, TEXT("Недостаточно золота для сброса."));
		Choice(TEXT("Отмена сброса"), EProgressionCommand::Cancel);
	}
}
void UHeroProgressionWidget::Execute(EProgressionCommand Command, FGuid Id, FName Item, int32 SlotIndex)
{
	if (bProcessing) { return; }
	if (Command == EProgressionCommand::Close) { Close(true); return; }
	if (IsInViewport()) SetUserFocus(GetOwningPlayer());
	if (Command != EProgressionCommand::Purchase && Command != EProgressionCommand::Equip && Command != EProgressionCommand::Swap)
		Catalog->ScrollToStart();
	if (Command == EProgressionCommand::Hero)
	{
		if (SelectedHero != Id) UDungeonAudioSubsystem::Play(this, EDungeonSound::UISelect);
		SelectedHero = Id; bPreview = false; Page = 0; Error.Reset(); Refresh(); return;
	}
	auto* E = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	bool bAccepted = true;
	EDungeonSound Feedback = EDungeonSound::UISelect;
	{
		TGuardValue<bool> Guard(bProcessing, true);
		Error.Reset();
		if (Command == EProgressionCommand::Purchase)
		{
			bAccepted = E->PurchaseUpgrade(Id, Item, Error);
			Feedback = EDungeonSound::UIConfirm;
		}
		else if (Command == EProgressionCommand::Equip || Command == EProgressionCommand::Swap)
		{
			if (const FHeroRecord* H = E->FindHero(Id))
			{
				auto Slots = H->AbilitySlots; Slots.SetNum(H->OpenAbilitySlots);
				if (Command == EProgressionCommand::Swap && Slots.Num() == 2) { Slots.Swap(0,1); }
				else if (Command == EProgressionCommand::Equip && Slots.IsValidIndex(SlotIndex)) { Slots[SlotIndex] = Item; }
				else { UDungeonAudioSubsystem::Play(this, EDungeonSound::UIReject); return; }
				bAccepted = E->SetLoadout(Id, Slots, Error);
			}
			else { bAccepted = false; }
		}
		else if (Command == EProgressionCommand::Preview) { bPreview = true; Page = 3; Feedback = EDungeonSound::UIClick; }
		else if (Command == EProgressionCommand::Confirm && bPreview)
		{
			bAccepted = E->RespecHero(Id, Error);
			bPreview = false; Page = 0; Feedback = EDungeonSound::UIConfirm;
		}
		else if (Command == EProgressionCommand::Cancel) { bPreview = false; Page = 0; Feedback = EDungeonSound::UICancel; }
		else if (Command == EProgressionCommand::Acquisitions) { bPreview = false; Page = 0; }
		else if (Command == EProgressionCommand::Specialization) { bPreview = false; Page = 1; }
		else if (Command == EProgressionCommand::Loadout) { bPreview = false; Page = 2; }
		else { bAccepted = false; }
	}
	UDungeonAudioSubsystem::Play(this, bAccepted ? Feedback : EDungeonSound::UIReject);
	Refresh();
}
