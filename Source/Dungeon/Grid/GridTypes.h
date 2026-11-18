#pragma once

#include "CoreMinimal.h"
#include "Misc/EnumRange.h"
#include "Units/UnitTypes.h"
#include "GridTypes.generated.h"

class ADungeonUnit;
class UTileTypeDefinition;

// Направление на сетке. Up - к строке 0: (0,-1), Down - (0,+1), Left - (-1,0), Right - (+1,0)
UENUM(BlueprintType)
enum class EGridDirection : uint8
{
	None,
	Up,
	Down,
	Left,
	Right
};

// Слои подсветки клеток. Порядок слоёв задаёт высоту и приоритет сортировки плоскостей
UENUM(BlueprintType)
enum class EGridHighlightLayer : uint8
{
	Hover,
	Reachable,
	Targetable,
	AreaEdge,
	AreaCenter,
	Threat,
	Entrance,
	ForwardExit,
	SpawnWarning
};
// Перебор слоёв в порядке перечисления. Новый слой добавляется в конец и в границу диапазона
ENUM_RANGE_BY_FIRST_AND_LAST(EGridHighlightLayer, EGridHighlightLayer::Hover, EGridHighlightLayer::SpawnWarning);

// Прямоугольник области появления: отступ слева, отступ сверху, ширина, высота
USTRUCT(BlueprintType)
struct FGridArea
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Left = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Top = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Width = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Height = 0;

	bool Contains(const FIntPoint& Tile) const
	{
		return Tile.X >= Left && int64(Tile.X) < int64(Left) + Width
			&& Tile.Y >= Top && int64(Tile.Y) < int64(Top) + Height;
	}
};

// Состояние клетки
USTRUCT(BlueprintType)
struct FTileData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UTileTypeDefinition> Type = nullptr;
};

// Юнит на клетке. Команда и UnitId хранятся отдельно, чтобы тестам и снимку боя не нужны были актёры
USTRUCT(BlueprintType)
struct FGridOccupant
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TWeakObjectPtr<ADungeonUnit> Unit;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EUnitTeam Team = EUnitTeam::Hero;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 UnitId = INDEX_NONE;
};

// Separate namespace and occupancy layer; an object never has a unit team.
USTRUCT(BlueprintType)
struct FGridObjectOccupant
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 ObjectId = INDEX_NONE;
};

// Входные данные для поиска доступных клеток
USTRUCT(BlueprintType)
struct FPathQuery
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Origin = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 MovePoints = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EUnitTeam Team = EUnitTeam::Hero;
};

// Узел результата поиска: потраченные очки и предыдущая клетка
USTRUCT(BlueprintType)
struct FPathNode
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Cost = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Parent = FIntPoint::ZeroValue;

	// Можно ли закончить на клетке ход. Ложно для клеток союзников, через которые можно только пройти
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bCanStop = false;
};

// Результат поиска. Nodes включает клетки союзников, через которые можно пройти, но IsDestination для них ложно
USTRUCT(BlueprintType)
struct FReachableArea
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Origin = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TMap<FIntPoint, FPathNode> Nodes;

	bool IsDestination(const FIntPoint& Tile) const
	{
		const FPathNode* Node = Nodes.Find(Tile);
		return Node != nullptr && Node->bCanStop;
	}

	TArray<FIntPoint> GetDestinations() const
	{
		TArray<FIntPoint> Result;
		for (const TPair<FIntPoint, FPathNode>& Pair : Nodes)
		{
			if (Pair.Value.bCanStop)
			{
				Result.Add(Pair.Key);
			}
		}
		return Result;
	}
};

// Тип тайла в конкретной клетке, если он отличается от DefaultTileType
USTRUCT(BlueprintType)
struct FTileOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Coord = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UTileTypeDefinition> Type = nullptr;
};
