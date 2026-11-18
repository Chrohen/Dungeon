#include "Grid/ScenarioPresentationComponent.h"
#include "Battle/BattleSubsystem.h"
#include "Components/WidgetComponent.h"
#include "Data/MonsterDefinition.h"
#include "Engine/World.h"
#include "Grid/BattleOverlayComponent.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridHighlightComponent.h"
#include "Objectives/ObjectiveObject.h"
#include "UI/BattleWorldLabelWidget.h"

UScenarioPresentationComponent::UScenarioPresentationComponent() { PrimaryComponentTick.bCanEverTick = false; }

void UScenarioPresentationComponent::BeginPlay()
{
	Super::BeginPlay();
	Battle = GetWorld()->GetSubsystem<UBattleSubsystem>();
	if (!Battle.IsValid()) { return; }
	Battle->OnBattleStarted.AddDynamic(this, &UScenarioPresentationComponent::Refresh);
	Battle->OnObjectChanged.AddDynamic(this, &UScenarioPresentationComponent::ObjectChanged);
	Battle->OnScenarioChanged.AddDynamic(this, &UScenarioPresentationComponent::Refresh);
	Battle->OnPhaseChanged.AddDynamic(this, &UScenarioPresentationComponent::PhaseChanged);
	Battle->OnWaveChanged.AddDynamic(this, &UScenarioPresentationComponent::WaveChanged);
	Battle->OnSpawnQueueChanged.AddDynamic(this, &UScenarioPresentationComponent::Refresh);
	Battle->OnHeroEvacuated.AddDynamic(this, &UScenarioPresentationComponent::HeroEvacuated);
	CastChecked<ADungeonGridActor>(GetOwner())->GetOverlay()->OnPresentationChanged.AddUObject(this, &UScenarioPresentationComponent::RefreshObjectLabels);
	Refresh();
}

void UScenarioPresentationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Battle.IsValid())
	{
		Battle->OnBattleStarted.RemoveDynamic(this, &UScenarioPresentationComponent::Refresh);
		Battle->OnObjectChanged.RemoveDynamic(this, &UScenarioPresentationComponent::ObjectChanged);
		Battle->OnScenarioChanged.RemoveDynamic(this, &UScenarioPresentationComponent::Refresh);
		Battle->OnPhaseChanged.RemoveDynamic(this, &UScenarioPresentationComponent::PhaseChanged);
		Battle->OnWaveChanged.RemoveDynamic(this, &UScenarioPresentationComponent::WaveChanged);
		Battle->OnSpawnQueueChanged.RemoveDynamic(this, &UScenarioPresentationComponent::Refresh);
		Battle->OnHeroEvacuated.RemoveDynamic(this, &UScenarioPresentationComponent::HeroEvacuated);
	}
	CastChecked<ADungeonGridActor>(GetOwner())->GetOverlay()->OnPresentationChanged.RemoveAll(this);
	for (const auto& Pair : Objects) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
	Objects.Reset(); Battle.Reset();
	Super::EndPlay(Reason);
}

AObjectiveObject* UScenarioPresentationComponent::FindObject(int32 Id) const { return Objects.FindRef(Id); }
void UScenarioPresentationComponent::ObjectChanged(int32 Id) { Refresh(); }
void UScenarioPresentationComponent::PhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase) { Refresh(); }
void UScenarioPresentationComponent::WaveChanged(int32 Current, int32 Total) { Refresh(); }
void UScenarioPresentationComponent::HeroEvacuated(AHeroUnit* Hero) { Refresh(); }

void UScenarioPresentationComponent::RefreshObjectLabels()
{
	if (!Battle.IsValid()) { return; }
	const ADungeonGridActor* Grid = CastChecked<ADungeonGridActor>(GetOwner());
	for (const FObjectiveObjectState& State : Battle->GetObjects())
	{
		if (AObjectiveObject* Object = FindObject(State.ObjectId)) { Object->Refresh(State, *Grid, *Battle); }
	}
}

void UScenarioPresentationComponent::Refresh()
{
	if (!Battle.IsValid()) { return; }
	ADungeonGridActor* Grid = CastChecked<ADungeonGridActor>(GetOwner());
	TSet<int32> Ids;
	for (const FObjectiveObjectState& State : Battle->GetObjects())
	{
		Ids.Add(State.ObjectId);
		if (!IsValid(FindObject(State.ObjectId)))
		{
			FActorSpawnParameters Params; Params.Owner = Grid;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Objects.Add(State.ObjectId, GetWorld()->SpawnActor<AObjectiveObject>(AObjectiveObject::StaticClass(), FTransform::Identity, Params));
		}
	}
	for (auto It = Objects.CreateIterator(); It; ++It)
	{
		if (!Ids.Contains(It.Key())) { if (IsValid(It.Value())) { It.Value()->Destroy(); } It.RemoveCurrent(); }
	}
	RefreshObjectLabels();
	const FEvacuationState& Evac = Battle->GetEvacuationState();
	UGridHighlightComponent* Highlight = Grid->GetHighlight();
	Highlight->SetLayerTiles(EGridHighlightLayer::Entrance, Evac.EntranceTiles);
	Highlight->SetLayerTiles(EGridHighlightLayer::ForwardExit, Evac.ExitTiles);
	int32 Index = 0;
	const bool bEntrance = Evac.Direction != EEvacuationDirection::Forward;
	const bool bExit = Battle->GetScenario().bForwardExitOpen && Evac.Direction != EEvacuationDirection::Entrance;
	for (FIntPoint Tile : Evac.EntranceTiles)
	{
		AddMarker(Index++, Tile, FText::FromString(bEntrance ? TEXT("ВХОД • отход") : TEXT("ВХОД • закрыт")), FLinearColor(.3f, .8f, 1.f));
	}
	for (FIntPoint Tile : Evac.ExitTiles)
	{
		AddMarker(Index++, Tile, FText::FromString(bExit ? TEXT("ВЫХОД • вперёд") : TEXT("ВЫХОД • закрыт")), bExit ? FLinearColor::Green : FLinearColor(.6f, .6f, .6f));
	}
	TArray<FIntPoint> Warnings;
	if (!Battle->IsBattleOver())
	{
		for (const FPendingSpawn& Spawn : Battle->GetPendingSpawns())
		{
			if (!Spawn.bHasAssignedTile) { continue; }
			Warnings.Add(Spawn.AssignedTile);
			AddMarker(Index++, Spawn.AssignedTile, FText::FromString(FString::Printf(TEXT("! %s #%d\nКонец раунда %d"),
				Spawn.Monster ? *Spawn.Monster->DisplayName.ToString() : TEXT("Монстр"), Spawn.SpawnId, Battle->GetTurnNumber())), FLinearColor(1.f, .6f, .2f));
		}
	}
	Highlight->SetLayerTiles(EGridHighlightLayer::SpawnWarning, Warnings);
	for (; Index < Markers.Num(); ++Index) { Markers[Index]->SetVisibility(false); }
}

void UScenarioPresentationComponent::AddMarker(int32 Index, FIntPoint Tile, const FText& Text, FLinearColor Color)
{
	if (!Markers.IsValidIndex(Index))
	{
		UWidgetComponent* Marker = NewObject<UWidgetComponent>(GetOwner(), NAME_None, RF_Transient);
		Marker->SetupAttachment(this); Marker->SetWidgetSpace(EWidgetSpace::Screen);
		Marker->SetDrawAtDesiredSize(true); Marker->SetWidgetClass(UBattleWorldLabelWidget::StaticClass());
		Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision); Marker->RegisterComponent(); Markers.Add(Marker);
	}
	UWidgetComponent* Marker = Markers[Index];
	Marker->SetWorldLocation(CastChecked<ADungeonGridActor>(GetOwner())->GridToWorld(Tile) + FVector(0, 0, 8.f));
	Marker->SetVisibility(true); Marker->InitWidget();
	if (auto* Widget = Cast<UBattleWorldLabelWidget>(Marker->GetUserWidgetObject())) { Widget->SetLabel(Text, Color); }
}
