#include "UI/BattleScenarioWidget.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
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
	UBorder* Back = WidgetTree->ConstructWidget<UBorder>();
	Back->SetBrushColor(FLinearColor(.04f, .04f, .04f, .92f)); Back->SetPadding(FMargin(PanelPadding));
	UCanvasPanelSlot* Position = Canvas->AddChildToCanvas(Back);
	Position->SetAnchors(FAnchors(1.f, 0.f)); Position->SetAlignment(FVector2D(1.f, 0.f));
	Position->SetPosition(FVector2D(-RightInset, TopInset)); Position->SetAutoSize(true);
	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>();
	Size->SetWidthOverride(PanelWidth - 2 * PanelPadding);
	Size->SetHeightOverride(PanelHeight - 2 * PanelPadding);
	Back->SetContent(Size);
	UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(); Size->SetContent(Box);
	Status = WidgetTree->ConstructWidget<UTextBlock>();
	FSlateFontInfo StatusFont = Status->GetFont(); StatusFont.Size = 14; Status->SetFont(StatusFont);
	Status->SetWrapTextAt(320.f); Status->SetMargin(FMargin(0, 0, 0, 8.f)); Box->AddChildToVerticalBox(Status);
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	Box->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Summary = WidgetTree->ConstructWidget<UTextBlock>();
	FSlateFontInfo Font = Summary->GetFont(); Font.Size = 14; Summary->SetFont(Font);
	Summary->SetWrapTextAt(320.f); Scroll->AddChild(Summary);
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
		TArray<FString> Lines, Fixed, Detail;
		MakeSummary(*Battle).ToString().ParseIntoArrayLines(Lines);
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("Печати:")) || Line.StartsWith(TEXT("Оборона:")) || Line.StartsWith(TEXT("Объект:"))
				|| Line.StartsWith(TEXT("Направление:")) || Line.StartsWith(TEXT("Волны:"))) { Fixed.Add(Line); }
			else if (Line.StartsWith(TEXT("Отложенная очередь")))
			{
				FString Count, Entries; Line.Split(TEXT(": "), &Count, &Entries); Fixed.Add(Count); Detail.Add(Line);
			}
			else { Detail.Add(Line); }
		}
		Fixed.Insert(Battle->GetScenario().State == EObjectiveState::Failed ? TEXT("Задача: Отойти через вход")
			: Battle->GetScenario().bForwardExitOpen ? TEXT("Выход открыт") : TEXT("Задача: выход закрыт"), 0);
		Status->SetText(FText::FromString(FString::Join(Fixed, TEXT("\n"))));
		Summary->SetText(FText::FromString(FString::Join(Detail, TEXT("\n"))));
	}
}
void UBattleScenarioWidget::PhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase) { Refresh(); }
void UBattleScenarioWidget::ObjectChanged(int32 Id) { Refresh(); }
void UBattleScenarioWidget::WaveChanged(int32 Current, int32 Total) { Refresh(); }
void UBattleScenarioWidget::Evacuated(AHeroUnit* Hero) { Refresh(); }
void UBattleScenarioWidget::UnitChanged(ADungeonUnit* Unit) { Refresh(); }

FText UBattleScenarioWidget::MakeSummary(const UBattleSubsystem& Battle)
{
	const FScenarioState& Scenario = Battle.GetScenario();
	TArray<FString> Lines;
	Lines.Add(Scenario.State == EObjectiveState::Failed ? TEXT("Задача: Отойти через вход")
		: Scenario.bForwardExitOpen ? TEXT("Задача: Выход открыт") : Scenario.MainObjective.ToString());
	if (Scenario.Type == EScenarioType::OpenPassage)
	{
		int32 Active = 0;
		for (int32 Id : Scenario.SealIds)
		{
			const FObjectiveObjectState* Seal = Battle.FindObjectById(Id);
			if (Seal != nullptr && Seal->bActivated) { ++Active; }
		}
		Lines.Add(FString::Printf(TEXT("Печати: %d/%d • Открытие: %d/%d"), Active, Scenario.SealIds.Num(), Scenario.TimerProgress, Scenario.PassageIntentPhases));
		if (Active < Scenario.SealIds.Num()) { Lines.Add(TEXT("Активируйте обе печати. Открытие: две фазы намерений, включая текущую после второй активации.")); }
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
		Lines.Add(FString::Printf(TEXT("Основная награда: %d золота (выход вперёд)\nТайник: 30 золота за открытие"), Floor->MainRewardGold));
	}
	const FEvacuationState& Evac = Battle.GetEvacuationState();
	int32 Remaining = 0;
	for (const AHeroUnit* Hero : Battle.GetHeroes()) { if (Hero->IsOnField()) { ++Remaining; } }
	Lines.Add(FString::Printf(TEXT("Направление: %s • На поле: %d"), Evac.Direction == EEvacuationDirection::None ? TEXT("не выбрано")
		: Evac.Direction == EEvacuationDirection::Forward ? TEXT("вперёд") : TEXT("ко входу"), Remaining));
	Lines.Add(FString::Printf(TEXT("Волны: %d/%d • Раунд %d"), Battle.GetCurrentWave(), Battle.GetTotalWaves(), Battle.GetTurnNumber()));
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
	Lines.Add(FString::Printf(TEXT("Появление в конце раунда: %s"), Warnings.IsEmpty() ? TEXT("нет") : *FString::Join(Warnings, TEXT("; "))));
	Lines.Add(FString::Printf(TEXT("Отложенная очередь (%d): %s"), Deferred.Num(), Deferred.IsEmpty() ? TEXT("пуста") : *FString::Join(Deferred, TEXT("; "))));
	return FText::FromString(FString::Join(Lines, TEXT("\n")));
}
