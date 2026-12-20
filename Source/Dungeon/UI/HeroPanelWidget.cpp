#include "UI/HeroPanelWidget.h"
#include "UI/BattleLayout.h"
#include "Data/AbilityDefinition.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Battle/BattleSubsystem.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Data/UnitDefinition.h"
#include "Input/BattleSelectionComponent.h"
#include "UI/AbilityButtonWidget.h"
#include "UI/HeroCardWidget.h"
#include "UI/HealthPipsWidget.h"
#include "UI/UIUtils.h"
#include "Units/HeroUnit.h"
#include "Units/UnitHealthBarComponent.h"

void UHeroPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// Keep the Blueprint's hero row and its bindings inside the shared frame.
	if (auto* Row = Cast<UHorizontalBox>(WidgetTree->FindWidget(TEXT("PanelRow"))))
	{
		Row->RemoveFromParent();
		WidgetTree->RootWidget = BattleLayout::Frame(*WidgetTree, Row, FMargin(14, 10));
	}
}

void UHeroPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	UHeroCardWidget::SetResourceIcons(*MoveMark, *AbilityMark);

	UBattleSubsystem* Battle = DungeonUI::GetBattle(*this);
	if (Battle != nullptr)
	{
		BoundBattle = Battle;
		Battle->OnUnitChanged.AddDynamic(this, &UHeroPanelWidget::OnUnitChanged);
		Battle->OnBattleStarted.AddDynamic(this, &UHeroPanelWidget::OnBattleStarted);
	}
	else
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("UHeroPanelWidget::NativeConstruct: UBattleSubsystem is not available."));
	}

	UBattleSelectionComponent* Selection = DungeonUI::GetSelection(*this);
	if (Selection != nullptr)
	{
		BoundSelection = Selection;
		Selection->OnSelectionChanged.AddDynamic(this, &UHeroPanelWidget::OnSelectionChanged);
	}

	// Герой мог быть выбран раньше, чем создана панель
	SetHero(Selection != nullptr ? Selection->GetSelectedHero() : nullptr);
}

void UHeroPanelWidget::NativeDestruct()
{
	if (UBattleSubsystem* Battle = BoundBattle.Get())
	{
		Battle->OnUnitChanged.RemoveDynamic(this, &UHeroPanelWidget::OnUnitChanged);
		Battle->OnBattleStarted.RemoveDynamic(this, &UHeroPanelWidget::OnBattleStarted);
	}
	if (UBattleSelectionComponent* Selection = BoundSelection.Get())
	{
		Selection->OnSelectionChanged.RemoveDynamic(this, &UHeroPanelWidget::OnSelectionChanged);
	}
	BoundBattle.Reset();
	BoundSelection.Reset();

	Super::NativeDestruct();
}

void UHeroPanelWidget::SetHero(AHeroUnit* InHero)
{
	if (InHero == nullptr)
	{
		Hero.Reset();
		AbilityButtons.Reset();
		AbilitiesBox->ClearChildren();
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	const bool bHeroChanged = Hero.Get() != InHero;
	Hero = InHero;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (bHeroChanged)
	{
		RebuildAbilityButtons();
	}
	Refresh();
}

void UHeroPanelWidget::Refresh()
{
	const AHeroUnit* Unit = Hero.Get();
	if (Unit == nullptr)
	{
		return;
	}

	DungeonUI::SetIcon(ClassIcon, Unit->Definition != nullptr ? Unit->Definition->Icon.Get() : nullptr);
	NameText->SetText(Unit->GetDisplayName());
	ClassText->SetVisibility(ESlateVisibility::Collapsed);
	LevelText->SetText(FText::Format(NSLOCTEXT("HeroPanel", "Level", "Уровень {0}"), FText::AsNumber(Unit->Level)));

	Pips->SetValues(Unit->GetHealth(), Unit->GetMaxHealth(), Unit->HealthBar != nullptr ? Unit->HealthBar->HeroColor : FLinearColor::Green);
	HealthText->SetText(FText::Format(NSLOCTEXT("HeroPanel", "Health", "{0}/{1}"), FText::AsNumber(Unit->GetHealth()), FText::AsNumber(Unit->GetMaxHealth())));

	// Очки перемещения героя из определения (GetMovePoints)
	MovePointsText->SetText(FText::FromString(FString::Printf(TEXT("Движение %d/%d   •   Действие %d/1"),
		Unit->CanMove() ? Unit->GetMovePoints() : 0, Unit->GetMovePoints(), Unit->CanAct() ? 1 : 0)));
	const auto Style = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	NameText->SetFont(Style.Body);
	NameText->SetColorAndOpacity(Style.Accent);
	MovePointsText->SetFont(Style.Caption);
	LevelText->SetFont(Style.Caption);

	// Отметки, как на карточке отряда
	MoveMark->SetColorAndOpacity(Unit->CanMove() ? MarkAvailableColor : MarkSpentColor);
	AbilityMark->SetColorAndOpacity(Unit->CanAct() ? MarkAvailableColor : MarkSpentColor);
}

void UHeroPanelWidget::OnSelectionChanged(ESelectionState State, AHeroUnit* SelectedHero, int32 AbilityIndex)
{
	SetHero(SelectedHero);
}

void UHeroPanelWidget::OnUnitChanged(ADungeonUnit* Unit)
{
	if (Unit != nullptr && Unit == Hero.Get())
	{
		Refresh();
	}
}

void UHeroPanelWidget::OnBattleStarted()
{
	SetHero(nullptr);
}

void UHeroPanelWidget::RebuildAbilityButtons()
{
	AbilityButtons.Reset();
	AbilitiesBox->ClearChildren();

	AHeroUnit* Unit = Hero.Get();
	if (Unit == nullptr || AbilityButtonClass == nullptr)
	{
		return;
	}

	const auto Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	const bool bProgression = Unit->Definition && Unit->Definition->Progression;
	const int32 Count = bProgression ? 2 : Unit->GetAbilities().Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		auto* Cell = WidgetTree->ConstructWidget<USizeBox>();
		Cell->SetWidthOverride(194);
		Cell->SetHeightOverride(72);
		AbilitiesBox->AddChildToHorizontalBox(Cell)->SetPadding(FMargin(4, 0));
		if (bProgression && (Index >= Unit->OpenAbilitySlots || !Unit->GetAbilities().IsValidIndex(Index)
			|| !Unit->GetAbilities()[Index].Ability.Definition))
		{
			UTextBlock* Placeholder = NewObject<UTextBlock>(this);
			const FText Caption = Index >= Unit->OpenAbilitySlots
				? FText::FromString(FDungeonHint::Explain(EBattleActionResult::LockedAbilitySlot))
				: NSLOCTEXT("HeroPanel", "EmptySlot", "Пустой слот");
			Placeholder->SetText(Caption);
			auto* SlotHost = NewObject<UDungeonButtonHost>(this);
			SlotHost->SetPadding(FMargin(8, 0));
			SlotHost->SetContent(Placeholder);
			SlotHost->SetDetails(Caption.ToString());
			Placeholder->SetFont(Theme.Body);
			Placeholder->SetColorAndOpacity(Theme.Secondary);
			Placeholder->SetJustification(ETextJustify::Center);
			Placeholder->SetWrapTextAt(160);
			SlotHost->SetVerticalAlignment(VAlign_Center);
			SlotHost->SetBrush(Theme.Frame);
			SlotHost->SetBrushColor(FLinearColor::White);
			Cell->SetContent(SlotHost);
			continue;
		}
		UAbilityButtonWidget* Button = CreateWidget<UAbilityButtonWidget>(this, AbilityButtonClass);
		if (Button == nullptr)
		{
			continue;
		}
		auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Cell->SetContent(Row);
		Row->AddChildToHorizontalBox(Button)->SetVerticalAlignment(VAlign_Center);
		auto* Name = WidgetTree->ConstructWidget<UTextBlock>();
		Name->SetFont(Theme.Body);
		Name->SetColorAndOpacity(Theme.Text);
		Name->SetWrapTextAt(112);
		if (const auto* Definition = Unit->GetAbilities()[Index].Ability.Definition.Get())
			Name->SetText(Definition->DisplayName);
		auto* Label = Row->AddChildToHorizontalBox(Name);
		Label->SetPadding(FMargin(6, 0));
		Label->SetVerticalAlignment(VAlign_Center);
		Button->SetAbility(Unit, Index);
		AbilityButtons.Add(Button);
	}
}
