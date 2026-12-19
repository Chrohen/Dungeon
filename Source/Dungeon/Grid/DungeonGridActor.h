#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Grid/GridModel.h"
#include "DungeonGridActor.generated.h"

class UBattleOverlayComponent;
class UBattlefieldConfig;
class UBoxComponent;
class UGridHighlightComponent;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UTileTypeDefinition;
class UScenarioPresentationComponent;

// Показывает сетку на уровне и хранит FGridModel
UCLASS(Blueprintable)
class DUNGEON_API ADungeonGridActor : public AActor
{
	GENERATED_BODY()

public:
	ADungeonGridActor();

	// Создаёт модель, применяет TileOverrides через SetTileType, расставляет инстансы тайлов,
	// задаёт размер PickPlane. Повторный вызов перестраивает поле
	void BuildFromConfig(UBattlefieldConfig* InConfig);

	// Render-only rebuild. The historical ART-01 comparison uses the original meshes.
	void RebuildTileVisuals(bool bUseStoneModules = true);
	void RefreshStoneAccents(const class UBattleSubsystem& Battle);

	// Мировая позиция центра верхней грани клетки (Z = 0 в локальных координатах актёра).
	// Границы поля не проверяются
	FVector GridToWorld(FIntPoint Coord) const;

	// Клетка по мировой точке (высота точки не учитывается). false вне поля
	bool WorldToGrid(const FVector& World, FIntPoint& Out) const;

	// Центр поля на уровне Z = 0, нужен для камеры
	FVector GetGridCenter() const;

	const FGridModel& GetModel() const { return Model; }

	UGridHighlightComponent* GetHighlight() const { return Highlight; }

	UBattleOverlayComponent* GetOverlay() const { return Overlay; }

	float GetTileSize() const { return TileSize; }
	UScenarioPresentationComponent* GetScenarioPresentation() const { return ScenarioPresentation; }

private:
	friend class UBattleSubsystem;

	FGridModel& GetMutableModel() { return Model; }

	// Центр клетки в локальных координатах актёра
	FVector GridToLocal(FIntPoint Coord) const;

	void ClearTileMeshes();

	UPROPERTY()
	FGridModel Model;

	UPROPERTY()
	TObjectPtr<UBattlefieldConfig> Config;

	void BuildStoneModules(const TArray<FIntPoint>& Floor, const TArray<FIntPoint>& Blocks);

	UPROPERTY()
	TObjectPtr<UStaticMesh> StoneCube;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> StoneMaterial;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> TileMeshes;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Accents;

	TArray<FIntPoint> AccentCandidates;

	// Тонкий бокс на всё поле, верхняя грань на Z = 0. Блокирует только канал ECC_Grid
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grid", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBoxComponent> PickPlane;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grid", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UGridHighlightComponent> Highlight;

	// Намерения монстров и предпросмотр способностей
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grid", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBattleOverlayComponent> Overlay;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grid", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UScenarioPresentationComponent> ScenarioPresentation;

	float TileSize = 100.f;
};
