#include "UI/BattleScenarioWidget.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "UI/BattleLayout.h"
#include "Components/TextBlock.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "UI/UIUtils.h"
#include "Units/HeroUnit.h"

void UBattleScenarioWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	const auto Style = BattleLayout::Style(*this);
	auto AddStrip = [&](bool bRight)
	{
		auto* Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetFont(Style.Caption);
		Label->SetColorAndOpacity(bRight ? Style.Secondary : Style.Text);
		Label->SetWrapTextAt(504);
		auto* Strip = BattleLayout::Frame(*WidgetTree, Label, FMargin(18, 10));
		BattleLayout::Place(*Canvas, Strip, {bRight ? 1. : 0., 1}, {bRight ? -12. : 12., -BattleLayout::CommandHeight});
		return Label;
	};
	Status = AddStrip(false);
	Summary = AddStrip(true);
}

void UBattleScenarioWidget::NativeConstruct()
{
	Super::NativeConstruct(); Battle = DungeonUI::GetBattle(*this);
	if (Battle.IsValid())
	{
		Battle->OnBattleStarted.AddDynamic(this, &UBattleScenarioWidget::Refresh);
		Battle->OnScenarioChanged.AddDynamic(this, &UBattleScenarioWidget::Refresh);
		Battle->OnObjectChanged.AddDynamic(this, &UBattleScenarioWidget::ObjectChanged);
		Battle->OnPhaseChanged.AddDynamic(this, &UBattleScenarioWidget::PhaseChanged);
		Battle->OnWaveChanged.AddDynamic(this, &UBattleScenarioWidget::WaveChanged);
		Battle->OnSpawnQueueChanged.AddDynamic(this, &UBattleScenarioWidget::Refresh);
		Battle->OnHeroEvacuated.AddDynamic(this, &UBattleScenarioWidget::Evacuated);
		Battle->OnUnitChanged.AddDynamic(this, &UBattleScenarioWidget::UnitChanged);
	}
	Refresh();
}

void UBattleScenarioWidget::NativeDestruct()
{
	if (Battle.IsValid())
	{
		Battle->OnBattleStarted.RemoveDynamic(this, &UBattleScenarioWidget::Refresh);
		Battle->OnScenarioChanged.RemoveDynamic(this, &UBattleScenarioWidget::Refresh);
		Battle->OnObjectChanged.RemoveDynamic(this, &UBattleScenarioWidget::ObjectChanged);
		Battle->OnPhaseChanged.RemoveDynamic(this, &UBattleScenarioWidget::PhaseChanged);
		Battle->OnWaveChanged.RemoveDynamic(this, &UBattleScenarioWidget::WaveChanged);
		Battle->OnSpawnQueueChanged.RemoveDynamic(this, &UBattleScenarioWidget::Refresh);
		Battle->OnHeroEvacuated.RemoveDynamic(this, &UBattleScenarioWidget::Evacuated);
		Battle->OnUnitChanged.RemoveDynamic(this, &UBattleScenarioWidget::UnitChanged);
	}
	Battle.Reset(); Super::NativeDestruct();
}

void UBattleScenarioWidget::Refresh()
{
	const bool bShow = Battle.IsValid() && Battle->GetFloorDefinition() != nullptr && !Battle->IsBattleOver();
	SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (bShow)
	{
		TArray<FString> Objectives, Warnings;
		BuildSummary(*Battle, Objectives, Warnings);
		Status->SetText(FText::FromString(FString::Join(Objectives, TEXT("   •   "))));
		Summary->SetText(FText::FromString(FString::Join(Warnings, TEXT("\n"))));
	}
}
void UBattleScenarioWidget::PhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase) { Refresh(); }
void UBattleScenarioWidget::ObjectChanged(int32 Id) { Refresh(); }
void UBattleScenarioWidget::WaveChanged(int32 Current, int32 Total) { Refresh(); }
void UBattleScenarioWidget::Evacuated(AHeroUnit* Hero) { Refresh(); }
void UBattleScenarioWidget::UnitChanged(ADungeonUnit* Unit) { Refresh(); }

void UBattleScenarioWidget::BuildSummary(const UBattleSubsystem& Battle, TArray<FString>& Lines, TArray<FString>& Details)
{
	const FScenarioState& Scenario = Battle.GetScenario();
	Lines.Add(Scenario.State == EObjectiveState::Failed ? TEXT("Провал задачи • Отойти через вход")
		: Scenario.bForwardExitOpen ? TEXT("Задача: Выход открыт") : Scenario.MainObjective.ToString() + TEXT(" • Выход закрыт"));
	if (Scenario.Type == EScenarioType::OpenPassage)
	{
		int32 Active = 0;
		for (int32 Id : Scenario.SealIds)
		{
			const FObjectiveObjectState* Seal = Battle.FindObjectById(Id);
			if (Seal != nullptr && Seal->bActivated) { ++Active; }
		}
		Lines.Add(FString::Printf(TEXT("Печати: %d/%d • Открытие: %d/%d"), Active, Scenario.SealIds.Num(), Scenario.TimerProgress, Scenario.PassageIntentPhases));
	}
	if (Scenario.Type == EScenarioType::ProtectSource)
	{
		Lines.Add(FString::Printf(TEXT("Оборона: %d/%d фаз намерений"), Scenario.TimerProgress, Scenario.ProtectionIntentPhases));
	}
	if (const FObjectiveObjectState* Object = Battle.FindObjectById(Scenario.ProtectedObjectId))
	{
		Lines.Add(FString::Printf(TEXT("Объект: %d/%d HP%s"), Object->Health, Object->MaxHealth, Object->bDestroyed ? TEXT(" • разрушен") : TEXT("")));
	}
	if (const UFloorDefinition* Floor = Battle.GetFloorDefinition())
	{
		Details.Add(FString::Printf(TEXT("Выход вперёд • %d золота%s"), Floor->MainRewardGold, Battle.GetCacheState().bExists ? TEXT("     Тайник • 30 золота") : TEXT("")));
	}
	const FEvacuationState& Evac = Battle.GetEvacuationState();
	int32 Remaining = 0;
	for (const AHeroUnit* Hero : Battle.GetHeroes()) { if (Hero->IsOnField()) { ++Remaining; } }
	Lines.Add(FString::Printf(TEXT("Направление: %s • На поле: %d"), Evac.Direction == EEvacuationDirection::None ? TEXT("не выбрано")
		: Evac.Direction == EEvacuationDirection::Forward ? TEXT("вперёд") : TEXT("ко входу"), Remaining));
	TArray<FString> Warnings, Deferred;
	if (!Battle.IsBattleOver())
	{
		for (const FPendingSpawn& Spawn : Battle.GetPendingSpawns())
		{
			const FString Name = Spawn.Monster ? Spawn.Monster->DisplayName.ToString() : TEXT("Монстр");
			const FString Entry = FString::Printf(TEXT("%s #%d: %s"), *Name, Spawn.SpawnId, Spawn.bHasAssignedTile
				? *FString::Printf(TEXT("(%d,%d)"), Spawn.AssignedTile.X, Spawn.AssignedTile.Y) : TEXT("ждёт свободную клетку"));
			if (Spawn.bHasAssignedTile) { Warnings.Add(Entry); }
			if (Spawn.bHasLastBlockedTile || !Spawn.bHasAssignedTile) { Deferred.Add(Entry); }
		}
	}
	Details.Insert(FString::Printf(TEXT("Появление в конце раунда: %s"), Warnings.IsEmpty() ? TEXT("нет") : *FString::Join(Warnings, TEXT("; "))), 0);
	Details.Insert(FString::Printf(TEXT("Отложенная очередь (%d): %s"), Deferred.Num(), Deferred.IsEmpty() ? TEXT("пуста") : *FString::Join(Deferred, TEXT("; "))), 1);
}

FText UBattleScenarioWidget::MakeSummary(const UBattleSubsystem& Battle)
{
	TArray<FString> Lines, Details;
	BuildSummary(Battle, Lines, Details);
	Lines.Append(Details);
	return FText::FromString(FString::Join(Lines, TEXT("\n")));
}
