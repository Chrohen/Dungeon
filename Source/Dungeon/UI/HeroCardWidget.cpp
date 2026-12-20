#include "UI/HeroCardWidget.h"
#include "Battle/BattleSubsystem.h"
#include "UI/BattleLayout.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Data/UnitDefinition.h"
#include "Input/BattleSelectionComponent.h"
#include "UI/HealthPipsWidget.h"
#include "UI/UIUtils.h"
#include "Units/HeroUnit.h"
#include "Units/UnitHealthBarComponent.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"

UHeroCardWidget::UHeroCardWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	static ConstructorHelpers::FObjectFinder<UTexture2D> Move(TEXT("/Game/Art/Icons/T_Icon_Move"));
	static ConstructorHelpers::FObjectFinder<UTexture2D> Action(TEXT("/Game/Art/Icons/T_Icon_Action"));
	MoveIcon = Move.Object;
	ActionIcon = Action.Object;
}

void UHeroCardWidget::SetResourceIcons(UImage& Move, UImage& Action)
{
	const auto* Style = GetDefault<UHeroCardWidget>();
	Move.SetBrushFromTexture(Style->MoveIcon);
	Action.SetBrushFromTexture(Style->ActionIcon);
}

void UHeroCardWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetResourceIcons(*MoveMark, *AbilityMark);

	auto* Host = WidgetTree->ConstructWidget<UDungeonButtonHost>();
	Host->SetContent(WidgetTree->RootWidget);
	WidgetTree->RootWidget = Host;
	Host->AttachButton(SelectButton, false, true);
	const auto Theme = UDungeonUITheme::DarkFantasy(UWidgetLayoutLibrary::GetViewportScale(this));
	NameText->SetFont(Theme.Body);
	NameText->SetColorAndOpacity(Theme.Text);
	SelectButton->OnClicked.AddUniqueDynamic(this, &UHeroCardWidget::OnSelectClicked);
	SelectionFrame->SetVisibility(ESlateVisibility::Hidden);
	DeadOverlay->SetVisibility(ESlateVisibility::Collapsed);
}

void UHeroCardWidget::SetHero(AHeroUnit* InHero)
{
	Hero = InHero;
	Refresh();
}

void UHeroCardWidget::Refresh()
{
	const AHeroUnit* Unit = Hero.Get();
	if (Unit == nullptr)
	{
		return;
	}

	DungeonUI::SetIcon(ClassIcon, Unit->Definition != nullptr ? Unit->Definition->Icon.Get() : nullptr);
	NameText->SetText(FText::Format(NSLOCTEXT("HeroCard", "HP", "{0}  {1}/{2}"), Unit->GetDisplayName(),
		FText::AsNumber(Unit->GetHealth()), FText::AsNumber(Unit->GetMaxHealth())));
	Pips->SetValues(Unit->GetHealth(), Unit->GetMaxHealth(), Unit->HealthBar != nullptr ? Unit->HealthBar->HeroColor : FLinearColor::Green);

	// Отметки яркие, если действие доступно в этом ходу, и серые, если выполнено (у погибшего оба недоступны)
	MoveMark->SetColorAndOpacity(Unit->CanMove() ? MarkAvailableColor : MarkSpentColor);
	AbilityMark->SetColorAndOpacity(Unit->CanAct() ? MarkAvailableColor : MarkSpentColor);

	// Погибший затемнён и перечёркнут, кнопка неактивна
	DeadOverlay->SetVisibility(Unit->IsAlive() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	SelectButton->SetIsEnabled(Unit->IsOnField());
	if (Unit->Presence == EHeroBattlePresence::Evacuated)
	{
		const UBattleSubsystem* Battle = DungeonUI::GetBattle(*this);
		NameText->SetText(FText::Format(NSLOCTEXT("HeroCard", "EvacuatedDirection", "{0}\nУшёл {1}"), Unit->GetDisplayName(),
			Battle != nullptr && Battle->GetEvacuationState().Direction == EEvacuationDirection::Forward
			? NSLOCTEXT("HeroCard", "Forward", "вперёд") : NSLOCTEXT("HeroCard", "Entrance", "ко входу")));
	}
	MoveMark->SetToolTipText(NSLOCTEXT("HeroCard", "MoveResource", "Перемещение"));
	AbilityMark->SetToolTipText(NSLOCTEXT("HeroCard", "ActionResource", "Общее действие: способность, взаимодействие или эвакуация"));
}

void UHeroCardWidget::SetSelected(bool bSelected)
{
	CastChecked<UDungeonButtonHost>(WidgetTree->RootWidget)->bSelected = bSelected;
}

void UHeroCardWidget::OnSelectClicked()
{
	AHeroUnit* Unit = Hero.Get();
	if (Unit == nullptr || !Unit->IsOnField())
	{
		return;
	}
	if (UBattleSelectionComponent* Selection = DungeonUI::GetSelection(*this))
	{
		Selection->SelectHeroFromCard(Unit);
	}
}
