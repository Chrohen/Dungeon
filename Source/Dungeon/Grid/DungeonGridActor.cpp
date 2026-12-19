#include "Grid/DungeonGridActor.h"
#include "Core/DungeonCollision.h"
#include "Data/BattlefieldConfig.h"
#include "Data/TileTypeDefinition.h"
#include "Grid/BattleOverlayComponent.h"
#include "Grid/GridHighlightComponent.h"
#include "Grid/ScenarioPresentationComponent.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Толщина PickPlane под поверхностью поля
	constexpr float PickPlaneThickness = 10.f;
}

ADungeonGridActor::ADungeonGridActor()
{
	PrimaryActorTick.bCanEverTick = false;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(TEXT("/Engine/BasicShapes/BasicShapeMaterial"));
	StoneCube = Cube.Object;
	StoneMaterial = Material.Object;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	PickPlane = CreateDefaultSubobject<UBoxComponent>(TEXT("PickPlane"));
	PickPlane->SetupAttachment(Root);
	PickPlane->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PickPlane->SetCollisionResponseToAllChannels(ECR_Ignore);
	PickPlane->SetCollisionResponseToChannel(ECC_Grid, ECR_Block);
	PickPlane->SetGenerateOverlapEvents(false);
	PickPlane->SetHiddenInGame(true);

	Highlight = CreateDefaultSubobject<UGridHighlightComponent>(TEXT("Highlight"));
	Highlight->SetupAttachment(Root);

	Overlay = CreateDefaultSubobject<UBattleOverlayComponent>(TEXT("Overlay"));
	Overlay->SetupAttachment(Root);
	ScenarioPresentation = CreateDefaultSubobject<UScenarioPresentationComponent>(TEXT("ScenarioPresentation"));
	ScenarioPresentation->SetupAttachment(Root);
}

void ADungeonGridActor::BuildFromConfig(UBattlefieldConfig* InConfig)
{
	Config = InConfig;
	if (InConfig == nullptr)
	{
		ClearTileMeshes();
		Model = FGridModel();
		return;
	}

	TileSize = InConfig->TileSize;
	Model.Initialize(InConfig->Width, InConfig->Height, InConfig->DefaultTileType);
	for (const FTileOverride& TileOverride : InConfig->TileOverrides)
	{
		// Переопределение без типа считается незаданным, как в UBattlefieldConfig::IsDataValid
		if (TileOverride.Type != nullptr)
		{
			Model.SetTileType(TileOverride.Coord, TileOverride.Type);
		}
	}

	RebuildTileVisuals();
	const float FieldWidth = Model.Width * TileSize;
	const float FieldHeight = Model.Height * TileSize;
	PickPlane->SetBoxExtent(FVector(FieldWidth * 0.5f, FieldHeight * 0.5f, PickPlaneThickness * 0.5f));
	PickPlane->SetRelativeLocation(FVector(FieldWidth * 0.5f, FieldHeight * 0.5f, -PickPlaneThickness * 0.5f));
}

void ADungeonGridActor::RebuildTileVisuals(bool bUseStoneModules)
{
	ClearTileMeshes();
	if (!Config) { return; }
	const UBattlefieldConfig* InConfig = Config;
	TArray<FIntPoint> Floor, Blocks;
	// Клетки каждого типа, в порядке обхода поля
	TMap<UTileTypeDefinition*, TArray<FIntPoint>> TilesByType;
	for (int32 Y = 0; Y < Model.Height; ++Y)
	{
		for (int32 X = 0; X < Model.Width; ++X)
		{
			const FIntPoint Coord(X, Y);
			UTileTypeDefinition* Type = Model.GetTile(Coord)->Type;
			if (Type != nullptr)
			{
				TilesByType.FindOrAdd(Type).Add(Coord);
			}
		}
	}

	// Высота поверхности пола в пространстве меша. Берётся у меша DefaultTileType и общая для всех
	// типов тайлов: все меши набора стоят на одной плите (низ меша в нуле), а Max.Z меша с
	// выступающими частями (сталагмит) равен высоте этих частей, а не пола. Если у типа по умолчанию
	// нет меша, берётся верх меша самого типа
	TOptional<float> FloorTop;
	if (InConfig->DefaultTileType != nullptr && InConfig->DefaultTileType->Mesh != nullptr)
	{
		FloorTop = static_cast<float>(InConfig->DefaultTileType->Mesh->GetBoundingBox().Max.Z);
	}

	for (const TPair<UTileTypeDefinition*, TArray<FIntPoint>>& Pair : TilesByType)
	{
		UTileTypeDefinition* Type = Pair.Key;
		UStaticMesh* Mesh = Type->Mesh;
		if (Mesh == nullptr)
		{
			// Тип без меша не рисуется (в тестах боя тайлы создаются без мешей)
			continue;
		}

		if (bUseStoneModules && StoneCube && StoneMaterial)
		{
			const FString Package = Mesh->GetOutermost()->GetName();
			if (Type->bPassable && Package == TEXT("/Game/Grid/Models/tileBrickA_medium/StaticMeshes/tileBrickA_medium"))
			{
				Floor.Append(Pair.Value);
				continue;
			}
			if (!Type->bPassable && Package == TEXT("/Game/Grid/Models/tileStalagmite_medium/StaticMeshes/tileStalagmite_medium"))
			{
				Blocks.Append(Pair.Value);
				continue;
			}
		}
		UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		Ism->SetStaticMesh(Mesh);
		Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Ism->SetupAttachment(GetRootComponent());
		Ism->RegisterComponent();

		// Поверхность пола должна лежать на Z = 0
		const float TopOffset = FloorTop.Get(static_cast<float>(Mesh->GetBoundingBox().Max.Z));
		for (const FIntPoint& Coord : Pair.Value)
		{
			FVector Location = GridToLocal(Coord);
			Location.Z -= TopOffset;
			Ism->AddInstance(FTransform(Location), /*bWorldSpace=*/false);
		}
		TileMeshes.Add(Ism);
	}
	BuildStoneModules(Floor, Blocks);
}

FVector ADungeonGridActor::GridToWorld(FIntPoint Coord) const
{
	return GetActorTransform().TransformPosition(GridToLocal(Coord));
}

bool ADungeonGridActor::WorldToGrid(const FVector& World, FIntPoint& Out) const
{
	if (TileSize <= 0.f)
	{
		return false;
	}

	const FVector Local = GetActorTransform().InverseTransformPosition(World);
	// FloorToInt, а не приведение к int32: точки с координатой от -1 до 0 не должны попасть в клетку 0
	const FIntPoint Coord(FMath::FloorToInt(Local.X / TileSize), FMath::FloorToInt(Local.Y / TileSize));
	if (!Model.IsInside(Coord))
	{
		return false;
	}
	Out = Coord;
	return true;
}

FVector ADungeonGridActor::GetGridCenter() const
{
	const FVector LocalCenter(Model.Width * TileSize * 0.5f, Model.Height * TileSize * 0.5f, 0.f);
	return GetActorTransform().TransformPosition(LocalCenter);
}

FVector ADungeonGridActor::GridToLocal(FIntPoint Coord) const
{
	return FVector((Coord.X + 0.5f) * TileSize, (Coord.Y + 0.5f) * TileSize, 0.f);
}

void ADungeonGridActor::ClearTileMeshes()
{
	Accents = nullptr;
	AccentCandidates.Reset();
	for (UInstancedStaticMeshComponent* Mesh : TileMeshes)
	{
		if (Mesh != nullptr)
		{
			Mesh->DestroyComponent();
		}
	}
	TileMeshes.Empty();
}
