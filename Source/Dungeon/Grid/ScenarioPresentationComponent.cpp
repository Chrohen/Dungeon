#include "Grid/ScenarioPresentationComponent.h"
#include "Battle/BattleSubsystem.h"
#include "Units/HeroUnit.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Data/MonsterDefinition.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Grid/BattleOverlayComponent.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridHighlightComponent.h"
#include "Objectives/ObjectiveObject.h"
#include "UI/BattleWorldLabelWidget.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

UScenarioPresentationComponent::UScenarioPresentationComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Stone(TEXT("/Engine/BasicShapes/BasicShapeMaterial"));
	MarkerShape = Cube.Object;
	MarkerMaterial = Stone.Object;
}

void UScenarioPresentationComponent::BeginPlay()
{
	Super::BeginPlay();
	Battle = GetWorld()->GetSubsystem<UBattleSubsystem>();
	if (!Battle.IsValid()) { return; }
	Battle->OnBattleStarted.AddDynamic(this, &UScenarioPresentationComponent::BattleStarted);
	Battle->OnScheduledArrival.AddUObject(this, &UScenarioPresentationComponent::Arrived);
	Battle->OnObjectChanged.AddDynamic(this, &UScenarioPresentationComponent::ObjectChanged);
	Battle->OnObjectDestroyed.AddDynamic(this, &UScenarioPresentationComponent::ObjectChanged);
	Battle->OnScenarioChanged.AddDynamic(this, &UScenarioPresentationComponent::Refresh);
	Battle->OnPhaseChanged.AddDynamic(this, &UScenarioPresentationComponent::PhaseChanged);
	Battle->OnWaveChanged.AddDynamic(this, &UScenarioPresentationComponent::WaveChanged);
	Battle->OnSpawnQueueChanged.AddDynamic(this, &UScenarioPresentationComponent::Refresh);
	Battle->OnHeroEvacuated.AddDynamic(this, &UScenarioPresentationComponent::HeroEvacuated);
	CastChecked<ADungeonGridActor>(GetOwner())->GetOverlay()->OnPresentationChanged.AddUObject(this, &UScenarioPresentationComponent::RefreshObjectLabels);
	BattleStarted();
}

void UScenarioPresentationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	StopCues();
	if (Battle.IsValid())
	{
		Battle->OnBattleStarted.RemoveDynamic(this, &UScenarioPresentationComponent::BattleStarted);
		Battle->OnScheduledArrival.RemoveAll(this);
		Battle->OnObjectChanged.RemoveDynamic(this, &UScenarioPresentationComponent::ObjectChanged);
		Battle->OnObjectDestroyed.RemoveDynamic(this, &UScenarioPresentationComponent::ObjectChanged);
		Battle->OnScenarioChanged.RemoveDynamic(this, &UScenarioPresentationComponent::Refresh);
		Battle->OnPhaseChanged.RemoveDynamic(this, &UScenarioPresentationComponent::PhaseChanged);
		Battle->OnWaveChanged.RemoveDynamic(this, &UScenarioPresentationComponent::WaveChanged);
		Battle->OnSpawnQueueChanged.RemoveDynamic(this, &UScenarioPresentationComponent::Refresh);
		Battle->OnHeroEvacuated.RemoveDynamic(this, &UScenarioPresentationComponent::HeroEvacuated);
	}
	CastChecked<ADungeonGridActor>(GetOwner())->GetOverlay()->OnPresentationChanged.RemoveAll(this);
	for (const auto& Pair : Objects) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
	Objects.Reset(); Battle.Reset();
	for (const auto& Marker : MarkerModels) { Marker->DestroyComponent(); }
	for (const auto& Marker : Markers) { Marker->DestroyComponent(); }
	MarkerModels.Reset();
	Markers.Reset();
	Super::EndPlay(Reason);
}

AObjectiveObject* UScenarioPresentationComponent::FindObject(int32 Id) const { return Objects.FindRef(Id); }
void UScenarioPresentationComponent::ObjectChanged(int32 Id) { Refresh(); }
void UScenarioPresentationComponent::PhaseChanged(EBattlePhase OldPhase, EBattlePhase NewPhase) { Refresh(); }
void UScenarioPresentationComponent::WaveChanged(int32 Current, int32 Total) { Refresh(); }
void UScenarioPresentationComponent::HeroEvacuated(AHeroUnit* Hero)
{
	if (Hero && !Departed.Contains(Hero->HeroId) && Battle->GetEvacuationState().EvacuatedHeroIds.Contains(Hero->HeroId))
	{
		Departed.Add(Hero->HeroId);
		PlayCue(Hero->GridPosition, ECue::Departure);
	}
	Refresh();
}

void UScenarioPresentationComponent::BattleStarted()
{
	StopCues();
	ExitOpen.Reset();
	Departed.Reset();
	Departed.Append(Battle->GetEvacuationState().EvacuatedHeroIds);
	for (const auto& Pair : Objects) { if (IsValid(Pair.Value)) { Pair.Value->ResetPose(); } }
	Refresh();
}

void UScenarioPresentationComponent::StopCues()
{
	for (auto& Cue : Cues) { if (Cue.Model.IsValid()) { Cue.Model->DestroyComponent(); } }
	Cues.Reset();
	SetComponentTickEnabled(false);
}

void UScenarioPresentationComponent::Arrived(FIntPoint Tile)
{
	PlayCue(Tile, ECue::Arrival);
}

void UScenarioPresentationComponent::PlayCue(FIntPoint Tile, ECue Kind)
{
	const auto* Grid = CastChecked<ADungeonGridActor>(GetOwner());
	auto* Model = NewObject<UInstancedStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
	Model->SetupAttachment(this);
	Model->SetStaticMesh(MarkerShape);
	Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Model->SetGenerateOverlapEvents(false);
	Model->SetCanEverAffectNavigation(false);
	Model->SetCastShadow(false);
	Model->RegisterComponent();
	Model->SetWorldLocation(Grid->GridToWorld(Tile));
	const FLinearColor Tint = Kind == ECue::Arrival ? FLinearColor(1,.25,.025) : FLinearColor(.05,1,.65);
	Model->CreateDynamicMaterialInstance(0, MarkerMaterial)->SetVectorParameterValue(TEXT("Color"), Tint);
	for (int32 I = 0; I < 8; ++I)
	{
		const FRotator Angle(0, I * 45., 0);
		Model->AddInstance(FTransform(Angle, Angle.RotateVector({35,0,0}), {.075,.21,.075}));
	}
	Cues.Add(FCue{Model, Kind});
	++CueCount;
	SetComponentTickEnabled(true);
}

void UScenarioPresentationComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	const double Unit = CastChecked<ADungeonGridActor>(GetOwner())->GetTileSize() / 100.;
	for (int32 I = Cues.Num() - 1; I >= 0; --I)
	{
		auto& Cue = Cues[I];
		auto* Model = Cue.Model.Get();
		Cue.Age += DeltaTime;
		const double T = Cue.Age / .55;
		if (!Model || T >= 1.)
		{
			if (Model) { Model->DestroyComponent(); }
			Cues.RemoveAtSwap(I);
			continue;
		}
		const bool bLeaving = Cue.Kind == ECue::Departure;
		const double Radius = bLeaving ? 1.15 - T : Cue.Kind == ECue::Arrival ? 1.05 + .23 * T : .55 + .65 * T;
		const double Height = bLeaving ? 6 + 84 * T : Cue.Kind == ECue::Arrival ? 6 + 54 * (1-T) : 6;
		Model->SetWorldScale3D(FVector(Radius, Radius, 1 - T) * Unit);
		Model->SetWorldRotation(FRotator(0, 90 * T, 0));
		FVector Location = Model->GetRelativeLocation();
		Location.Z = Height * Unit;
		Model->SetRelativeLocation(Location);
	}
	if (Cues.IsEmpty()) { SetComponentTickEnabled(false); }
}

void UScenarioPresentationComponent::RefreshObjectLabels()
{
	if (!Battle.IsValid()) { return; }
	const ADungeonGridActor* Grid = CastChecked<ADungeonGridActor>(GetOwner());
	for (const FObjectiveObjectState& State : Battle->GetObjects())
	{
		if (AObjectiveObject* Object = FindObject(State.ObjectId)) { Object->RefreshLabel(State, *Grid, *Battle); }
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
		if (auto* Object = FindObject(State.ObjectId)) { Object->Refresh(State, *Grid, *Battle); }
	}
	for (auto It = Objects.CreateIterator(); It; ++It)
	{
		if (!Ids.Contains(It.Key())) { if (IsValid(It.Value())) { It.Value()->Destroy(); } It.RemoveCurrent(); }
	}
	Grid->RefreshStoneAccents(*Battle);
	const FEvacuationState& Evac = Battle->GetEvacuationState();
	UGridHighlightComponent* Highlight = Grid->GetHighlight();
	Highlight->SetLayerTiles(EGridHighlightLayer::Entrance, Evac.EntranceTiles);
	Highlight->SetLayerTiles(EGridHighlightLayer::ForwardExit, Evac.ExitTiles);
	int32 Index = 0;
	const bool bEntrance = Evac.Direction != EEvacuationDirection::Forward;
	const bool bExit = Battle->GetScenario().bForwardExitOpen && Evac.Direction != EEvacuationDirection::Entrance;
	for (FIntPoint Tile : Evac.EntranceTiles)
	{
		AddMarker(Index++, Tile, EMarker::Entrance, bEntrance, FText::FromString(bEntrance ? TEXT("ВХОД • отход") : TEXT("ВХОД • закрыт")), FLinearColor(.3f, .8f, 1.f));
	}
	const bool bUnlock = ExitOpen.IsSet() && !ExitOpen.GetValue() && bExit;
	ExitOpen = bExit;
	for (FIntPoint Tile : Evac.ExitTiles)
	{
		if (bUnlock) { PlayCue(Tile, ECue::Unlock); }
		AddMarker(Index++, Tile, EMarker::Exit, bExit, FText::FromString(bExit ? TEXT("ВЫХОД • вперёд") : TEXT("ВЫХОД • закрыт")), bExit ? FLinearColor(.35f, 1.f, .68f) : FLinearColor(.78f, .70f, .58f));
	}
	TArray<FIntPoint> Warnings;
	if (!Battle->IsBattleOver())
	{
		for (const FPendingSpawn& Spawn : Battle->GetPendingSpawns())
		{
			if (!Spawn.bHasAssignedTile) { continue; }
			Warnings.Add(Spawn.AssignedTile);
			AddMarker(Index++, Spawn.AssignedTile, EMarker::Spawn, false, FText::FromString(FString::Printf(TEXT("! %s #%d\nКонец раунда %d"),
				Spawn.Monster ? *Spawn.Monster->DisplayName.ToString() : TEXT("Монстр"), Spawn.SpawnId, Battle->GetTurnNumber())), FLinearColor(1.f, .6f, .2f));
		}
	}
	Highlight->SetLayerTiles(EGridHighlightLayer::SpawnWarning, Warnings);
	for (; Index < Markers.Num(); ++Index)
	{
		Markers[Index]->SetVisibility(false);
		MarkerModels[Index]->SetVisibility(false);
	}
}

void UScenarioPresentationComponent::AddMarker(int32 Index, FIntPoint Tile, EMarker Kind, bool bOpen, const FText& Text, FLinearColor Color)
{
	if (!Markers.IsValidIndex(Index))
	{
		UWidgetComponent* Marker = NewObject<UWidgetComponent>(GetOwner(), NAME_None, RF_Transient);
		Marker->SetupAttachment(this); Marker->SetWidgetSpace(EWidgetSpace::Screen);
		Marker->SetDrawAtDesiredSize(true); Marker->SetWidgetClass(UBattleWorldLabelWidget::StaticClass());
		Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision); Marker->RegisterComponent(); Markers.Add(Marker);
		auto* Model = NewObject<UInstancedStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
		Model->SetupAttachment(this);
		Model->SetStaticMesh(MarkerShape);
		Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Model->SetGenerateOverlapEvents(false);
		Model->SetCanEverAffectNavigation(false);
		Model->SetCastShadow(false);
		Model->CreateDynamicMaterialInstance(0, MarkerMaterial);
		Model->RegisterComponent();
		MarkerModels.Add(Model);
	}
	const auto* Grid = CastChecked<ADungeonGridActor>(GetOwner());
	const FVector Cell = Grid->GridToWorld(Tile);
	const double Unit = Grid->GetTileSize() / 100.;
	auto* Model = MarkerModels[Index].Get();
	Model->ClearInstances();
	Model->SetWorldLocation(Cell);
	Model->SetVisibility(true);
	CastChecked<UMaterialInstanceDynamic>(Model->GetMaterial(0))->SetVectorParameterValue(TEXT("Color"), Color * .3f);
	auto Inlay = [&](FVector Offset, FVector Size, double Yaw = 0.)
	{
		Model->AddInstance(FTransform(FRotator(0, Yaw, 0), Cell + Offset * Unit, Size * (Unit / 100.)), true);
	};
	// Inlays leave the centre available to units and preserve the separate highlight layers.
	if (Kind == EMarker::Spawn)
	{
		for (double X : {21., 34.})
		{
			Inlay({X, -6, 3}, {17, 4, 2}, 45.);
			Inlay({X, 6, 3}, {17, 4, 2}, -45.);
		}
	}
	else
	{
		const double Side = Kind == EMarker::Entrance ? -1. : 1.;
		for (double Y : {-28., 28.})
		{
			Inlay({Side * 34, Y, 3}, {20, 7, 4});
			Inlay({Side * 26, Y * .8, 3}, {5, 12, 4});
		}
		if (!bOpen) { Inlay({Side * 35, 0, 3}, {5, 49, 4}); }
	}
	UWidgetComponent* Marker = Markers[Index];
	Marker->SetWorldLocation(Cell + FVector(0, 0, 8.f));
	Marker->SetVisibility(true); Marker->InitWidget();
	if (auto* Widget = Cast<UBattleWorldLabelWidget>(Marker->GetUserWidgetObject())) { Widget->SetLabel(Text, Color); }
}
