#pragma once

#include "CoreMinimal.h"
#include "Grid/GridModel.h"
#include "Units/UnitTypes.h"
#include "AI/MonsterAITypes.h"
#include "Objectives/ObjectiveTypes.h"

// Юнит в снимке боя
struct FSimUnit
{
	int32 UnitId = INDEX_NONE;
	// Команду всегда задаёт сборщик снимка. Правила сравнивают её только с командой источника
	EUnitTeam Team = EUnitTeam();
	FIntPoint Position = FIntPoint::ZeroValue;
	int32 Health = 1;
	int32 MaxHealth = 1;
	bool bAlive = true;
	EHeroBattlePresence Presence = EHeroBattlePresence::OnField;
	FMonsterIntent Intent;
	TArray<FUnitAbilityState> Abilities;

	bool IsOnField() const { return bAlive && (Team != EUnitTeam::Hero || Presence == EHeroBattlePresence::OnField); }
};

// Снимок боя для правил способностей: копия модели поля (в FGridOccupant используются
// только UnitId и Team) и юниты. Не зависит от актёров и мира
struct DUNGEON_API FBattleSimState
{
	FGridModel Grid;
	TArray<FSimUnit> Units;
	TArray<FObjectiveObjectState> Objects;
	FScenarioState Scenario;
	bool bNoFutureSpawns = false;
	int32 CollisionDamage = 1;

	FSimUnit* FindUnit(int32 UnitId);
	const FSimUnit* FindUnit(int32 UnitId) const;

	// Живой юнит на клетке или nullptr
	FSimUnit* FindUnitAt(FIntPoint Tile);
	const FSimUnit* FindUnitAt(FIntPoint Tile) const;

	FObjectiveObjectState* FindObject(int32 ObjectId);
	const FObjectiveObjectState* FindObject(int32 ObjectId) const;
	FObjectiveObjectState* FindObjectAt(FIntPoint Tile);
	const FObjectiveObjectState* FindObjectAt(FIntPoint Tile) const;
	void DestroyObject(int32 ObjectId);
	void ApplyDamage(FBattleTargetRef Target, int32 Amount, int32& OutLost);

	// Переносит живой юнит на свободную проходимую клетку (Grid.MoveUnit) и обновляет Position
	bool MoveUnit(int32 UnitId, FIntPoint To);

	// bAlive = false и юнит снимается с клетки
	void KillUnit(int32 UnitId);

	// Здоровье остаётся в [0, MaxHealth]. OutLost / OutGained - фактическое изменение
	void ApplyDamage(int32 UnitId, int32 Amount, int32& OutLost);
	void ApplyHeal(int32 UnitId, int32 Amount, int32& OutGained);
};
