#include "Grid/ScenarioPresentationComponent.h"
#include "Battle/BattleSubsystem.h"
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
	PrimaryComponentTick.bCanEverTick = false;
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
	for (FIntPoint Tile : Evac.ExitTiles)
	{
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
