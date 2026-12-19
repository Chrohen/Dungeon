#include "UI/UnitTooltipWidget.h"
#include "UI/BattleScenarioWidget.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Data/AbilityDefinition.h"
#include "Data/UnitDefinition.h"
#include "UI/HealthPipsWidget.h"
#include "UI/UIUtils.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"
#include "Units/UnitHealthBarComponent.h"

void UUnitTooltipWidget::SetUnit(ADungeonUnit* InUnit)
{
	if (InUnit == nullptr || !InUnit->IsAlive())
	{
		Unit.Reset();
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	Unit = InUnit;
	if (Portrait)
	{
		auto* Texture = InUnit->Definition ? InUnit->Definition->Icon.Get() : nullptr;
		DungeonUI::SetIcon(Portrait, Texture);
		if (!Texture) { Portrait->SetVisibility(ESlateVisibility::Collapsed); }
	}
	Refresh();
	UpdatePosition();
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

ADungeonUnit* UUnitTooltipWidget::GetUnit() const
{
	return Unit.Get();
}

void UUnitTooltipWidget::Refresh()
{
	const ADungeonUnit* Target = Unit.Get();
	if (Target == nullptr)
	{
		return;
	}

	// Герой - имя, монстр - тип (название определения)
	if (const AHeroUnit* Hero = Cast<AHeroUnit>(Target))
	{
		NameText->SetText(Hero->GetDisplayName());
	}
	else
	{
		NameText->SetText(Target->Definition != nullptr ? Target->Definition->DisplayName : FText::GetEmpty());
	}

	const UUnitHealthBarComponent* HealthBar = Target->HealthBar;
	const FLinearColor Color = HealthBar == nullptr ? FLinearColor::White
		: Target->Team == EUnitTeam::Hero ? HealthBar->HeroColor : HealthBar->MonsterColor;
	Pips->SetValues(Target->GetHealth(), Target->GetMaxHealth(), Color);
	HealthText->SetText(FText::Format(NSLOCTEXT("UnitTooltip", "Health", "{0}/{1}"),
		FText::AsNumber(Target->GetHealth()), FText::AsNumber(Target->GetMaxHealth())));

	// Намерение есть только у монстров
	const AMonsterUnit* Monster = Cast<AMonsterUnit>(Target);
	const UBattleSubsystem* Battle = BoundBattle.Get();
	if (Monster != nullptr && Battle != nullptr)
	{
		FString Details = MakeIntentText(*Monster, Battle->GetIntentViews()).ToString();
		Details += Monster->GetBehaviorProfile().PrimaryTarget == EAIPrimaryTarget::ProtectedObject
			? TEXT("\nПрофиль: разрушитель") : TEXT("\nПрофиль: преследователь");
		const FIntentView* View = Battle->GetIntentViews().FindByPredicate([Monster](const FIntentView& Candidate) { return Candidate.Monster.Get() == Monster; });
		if (View != nullptr)
		{
			Details += FString::Printf(TEXT("\nЦель намерения: (%d,%d)"), View->Cast.TargetPoint.X, View->Cast.TargetPoint.Y);
			const FBattleSimState Sim = Battle->MakeSimState();
			if (const FObjectiveObjectState* Object = Sim.FindObjectAt(View->Cast.TargetPoint))
			{
				Details += FString::Printf(TEXT(" • объект #%d"), Object->ObjectId);
			}
		}
		IntentText->SetText(FText::FromString(Details));
		IntentText->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		IntentText->SetVisibility(ESlateVisibility::Collapsed);
	}
}

int32 UUnitTooltipWidget::GetIntentDamage(const FIntentView& View)
{
	int32 Damage = 0;
	for (const FIntentTileDamage& TileDamage : View.TileDamage)
	{
		Damage = FMath::Max(Damage, TileDamage.Damage);
	}
	return Damage;
}

FText UUnitTooltipWidget::MakeIntentText(const AMonsterUnit& Monster, const TArray<FIntentView>& Views)
{
	const FIntentView* View = Monster.HasIntent()
		? Views.FindByPredicate([&Monster](const FIntentView& Candidate) { return Candidate.Monster.Get() == &Monster; })
		: nullptr;
	if (View == nullptr)
	{
		return NSLOCTEXT("UnitTooltip", "NoIntent", "Нет намерения");
	}

	FText AbilityName;
	if (Monster.GetAbilities().IsValidIndex(Monster.Intent.AbilityIndex))
	{
		if (const UAbilityDefinition* Definition = Monster.GetAbilities()[Monster.Intent.AbilityIndex].Ability.Definition)
		{
			AbilityName = Definition->DisplayName;
		}
	}
	return FText::Format(NSLOCTEXT("UnitTooltip", "Intent", "{0}, урон {1}, порядок {2}"),
		AbilityName, FText::AsNumber(GetIntentDamage(*View)), FText::AsNumber(View->Order));
}

void UUnitTooltipWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// Nested HUD widgets have their authored content available at construction.
	if (auto* Border = Cast<UBorder>(GetWidgetFromName(TEXT("TooltipBorder"))); !Portrait && Border && Border->GetContent())
	{
		UWidget* Details = Border->GetContent();
		auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Border->SetContent(Row);
		Portrait = WidgetTree->ConstructWidget<UImage>();
		auto* Box = WidgetTree->ConstructWidget<USizeBox>();
		Box->SetWidthOverride(72.f);
		Box->SetHeightOverride(72.f);
		Box->SetContent(Portrait);
		auto* PortraitSlot = Row->AddChildToHorizontalBox(Box);
		PortraitSlot->SetVerticalAlignment(VAlign_Center);
		PortraitSlot->SetPadding(FMargin(0,0,8,0));
		Row->AddChildToHorizontalBox(Details)->SetVerticalAlignment(VAlign_Center);
	}

	if (UBattleSubsystem* Battle = DungeonUI::GetBattle(*this))
	{
		BoundBattle = Battle;
		Battle->OnUnitChanged.AddDynamic(this, &UUnitTooltipWidget::OnUnitChanged);
		Battle->OnIntentsChanged.AddDynamic(this, &UUnitTooltipWidget::OnIntentsChanged);
	}
	else
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("UUnitTooltipWidget::NativeConstruct: UBattleSubsystem is not available."));
	}

	// По умолчанию подсказка скрыта
	SetUnit(Unit.Get());
}

void UUnitTooltipWidget::NativeDestruct()
{
	if (UBattleSubsystem* Battle = BoundBattle.Get())
	{
		Battle->OnUnitChanged.RemoveDynamic(this, &UUnitTooltipWidget::OnUnitChanged);
		Battle->OnIntentsChanged.RemoveDynamic(this, &UUnitTooltipWidget::OnIntentsChanged);
	}
	BoundBattle.Reset();

	Super::NativeDestruct();
}

void UUnitTooltipWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (Unit.IsValid())
	{
		UpdatePosition();
	}
}

void UUnitTooltipWidget::OnUnitChanged(ADungeonUnit* Changed)
{
	if (Changed == nullptr || Changed != Unit.Get())
	{
		return;
	}
	// Погибший юнит больше не подсказывается
	if (!Changed->IsAlive())
	{
		SetUnit(nullptr);
		return;
	}
	Refresh();
}

void UUnitTooltipWidget::OnIntentsChanged()
{
	Refresh();
}

void UUnitTooltipWidget::UpdatePosition()
{
	UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot);
	if (CanvasSlot == nullptr)
	{
		return;
	}

	// Координаты окна с учётом масштаба DPI
	FVector2D Position = UWidgetLayoutLibrary::GetMousePositionOnViewport(this) + CursorOffset;
	const FVector2D ViewportSize = UWidgetLayoutLibrary::GetViewportSize(this) / FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), KINDA_SMALL_NUMBER);
	const FVector2D Size = GetDesiredSize();
	Position.X = FMath::Clamp(Position.X, 0.0, FMath::Max(ViewportSize.X - Size.X, 0.0));
	Position.Y = FMath::Clamp(Position.Y, 0.0, FMath::Max(ViewportSize.Y - Size.Y, 0.0));
	// The scenario panel lives on a higher viewport layer than the battle HUD.
	using FPanel = UBattleScenarioWidget;
	const double PanelLeft = ViewportSize.X - FPanel::RightInset - FPanel::PanelWidth;
	if (BoundBattle.IsValid() && BoundBattle->GetFloorDefinition() &&
		Position.Y < FPanel::TopInset + FPanel::PanelHeight && Position.Y + Size.Y > FPanel::TopInset &&
		Position.X + Size.X > PanelLeft)
	{
		Position.X = FMath::Max(0., FMath::Min(PanelLeft, Position.X - CursorOffset.X) - Size.X - CursorOffset.X);
	}
	CanvasSlot->SetPosition(Position);
}
