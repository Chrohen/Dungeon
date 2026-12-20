#include "UI/UnitTooltipWidget.h"
#include "UI/DungeonTooltip.h"
#include "Input/BattleSelectionComponent.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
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
	ObjectId = INDEX_NONE;
	if (Unit.Get() != InUnit || !InUnit || !InUnit->IsAlive())
		if (auto* Service = UDungeonTooltipService::Get(this)) Service->Cancel(this);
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
		Portrait->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	Refresh();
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
	if (auto* Service = UDungeonTooltipService::Get(this))
		Service->Request(this, {Forecast(FBattleTargetRef::Unit(Target->UnitId), Target->GridPosition), {}}, true, UnitDetails);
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
		UnitDetails = Row;
		NameText->SetWrapTextAt(300);
		IntentText->SetWrapTextAt(300);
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
		Battle->OnObjectChanged.AddDynamic(this, &UUnitTooltipWidget::OnObjectChanged);
		Battle->OnObjectDestroyed.AddDynamic(this, &UUnitTooltipWidget::OnObjectChanged);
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
		Battle->OnObjectChanged.RemoveDynamic(this, &UUnitTooltipWidget::OnObjectChanged);
		Battle->OnObjectDestroyed.RemoveDynamic(this, &UUnitTooltipWidget::OnObjectChanged);
	}
	if (auto* Service = UDungeonTooltipService::Get(this)) Service->Cancel(this);
	BoundBattle.Reset();

	Super::NativeDestruct();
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

FString UUnitTooltipWidget::Forecast(FBattleTargetRef Target, FIntPoint Tile) const
{
	auto* Selection = DungeonUI::GetSelection(*this);
	FAbilityOutcome Outcome;
	if (!Selection || !BoundBattle.IsValid() || Selection->GetState() != ESelectionState::Aiming ||
		!BoundBattle->PreviewAbility(Selection->GetSelectedHero(), Selection->GetSelectedAbility(),
			Selection->HasAbilityTarget() ? Selection->GetAbilityTarget() : Tile, Outcome, Selection->GetAbilityUseOptions())) return {};
	FString ForecastText = FString::Printf(TEXT("Прогноз урона: %d"), Outcome.GetDamageTo(Target));
	if (Outcome.WillFailObjective()) ForecastText += TEXT("\nАтака разрушит объект. Задача будет провалена.");
	return ForecastText;
}

void UUnitTooltipWidget::OnObjectChanged(int32 Id)
{
	if (Id == ObjectId) SetObject(Id);
}

void UUnitTooltipWidget::SetObject(int32 Id)
{
	SetUnit(nullptr);
	const auto* Object = BoundBattle.IsValid() ? BoundBattle->FindObjectById(Id) : nullptr;
	if (!Object || Object->bDestroyed) return;
	ObjectId = Id;
	FString Info;
	switch (Object->Type)
	{
	case EObjectiveObjectType::Seal: Info = Object->bActivated ? TEXT("Печать активирована") : TEXT("Печать"); break;
	case EObjectiveObjectType::Cache: Info = Object->bOpened ? TEXT("Тайник открыт") : TEXT("Тайник"); break;
	case EObjectiveObjectType::Source: Info = TEXT("Источник"); break;
	case EObjectiveObjectType::Mechanism: Info = TEXT("Механизм"); break;
	}
	if (Object->bDamageable) Info += FString::Printf(TEXT(" • %d/%d HP"), Object->Health, Object->MaxHealth);
	FString Reason = Forecast(FBattleTargetRef::Object(Id), Object->Position);
	if (auto* Selection = DungeonUI::GetSelection(*this); Selection && Reason.IsEmpty() &&
		(Object->Type == EObjectiveObjectType::Seal || Object->Type == EObjectiveObjectType::Cache))
	{
		Reason = FDungeonHint::Explain(BoundBattle->CanInteract(Selection->GetSelectedHero(), Id));
		if (Reason.IsEmpty()) Reason = TEXT("Взаимодействие • 1 общее действие");
	}
	if (auto* Service = UDungeonTooltipService::Get(this)) Service->Request(this, {Info, Reason}, true);
}
