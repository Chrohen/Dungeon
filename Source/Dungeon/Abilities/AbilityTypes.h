#pragma once

#include "CoreMinimal.h"
#include "Battle/BattleTargetTypes.h"
#include "Grid/GridTypes.h"
#include "Objectives/ObjectiveTypes.h"
#include "AbilityTypes.generated.h"

class UAbilityDefinition;

enum class EAbilityCastFailure : uint8 { None, InvalidTarget, InvalidUseOptions };

// Форма области, в которой можно выбрать клетку цели
UENUM(BlueprintType)
enum class ETargetingShape : uint8
{
	Diamond,
	Cross
};

// Траектория: мгновенная или снаряд, который останавливается на первом препятствии
UENUM(BlueprintType)
enum class ETrajectory : uint8
{
	Instant,
	Projectile,
	ClearLine
};

// Требование к выбранной клетке
UENUM(BlueprintType)
enum class ETargetRequirement : uint8
{
	AnyTile,
	Unit,
	Enemy,
	Ally,
	FreePassable
};

// Тип области действия
UENUM(BlueprintType)
enum class EAreaType : uint8
{
	Tile,
	Diamond,
	Line,
	CrossLine,
	Path,
	Pattern
};

// Какую часть области затрагивает эффект
UENUM(BlueprintType)
enum class EAreaPart : uint8
{
	All,
	Center,
	Edge
};

// На каких юнитов в области действует эффект
UENUM(BlueprintType)
enum class ETargetFilter : uint8
{
	AllUnits,
	Enemies,
	Allies,
	UnitsAndDestructibleObjects
};

UENUM(BlueprintType)
enum class EAbilityEffectType : uint8
{
	Damage,
	Heal,
	Push,
	MoveSource,
	UnitStatus,
	TileStatus
};

UENUM(BlueprintType)
enum class EPushDirection : uint8
{
	AbilityDirection,
	AwayFromSource,
	TowardSource,
	AwayFromCenter
};

// Способ перемещения источника: рывок или прыжок
UENUM(BlueprintType)
enum class ESourceMoveMode : uint8
{
	Dash,
	Jump
};

// Параметр способности, который меняют уровни и переопределения
UENUM(BlueprintType)
enum class EAbilityParam : uint8
{
	Cooldown,
	MinRange,
	MaxRange,
	AreaSize,
	EffectAmount,
	PushDistance,
	StatusDuration
};

UENUM(BlueprintType)
enum class EAbilityEventType : uint8
{
	Damage,
	Heal,
	Push,
	Collision,
	SourceMove,
	Death,
	ObjectDestroyed
};

// Наведение: где можно выбрать клетку цели
USTRUCT(BlueprintType)
struct FAbilityTargeting
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	ETargetingShape Shape = ETargetingShape::Diamond;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 MinRange = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 MaxRange = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	ETrajectory Trajectory = ETrajectory::Instant;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	ETargetRequirement Requirement = ETargetRequirement::AnyTile;
};

// Область действия. Size - радиус для Diamond, длина для Line, полуширина для CrossLine,
// для остальных типов не используется. Offsets - только для Pattern
USTRUCT(BlueprintType)
struct FAbilityAreaSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EAreaType Type = EAreaType::Tile;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Size = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FIntPoint> Offsets;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bAffectsSource = false;
};

// Эффект способности. Поля, не нужные типу эффекта, скрыты в редакторе.
// Status и Duration - задел для состояний
USTRUCT(BlueprintType)
struct FAbilityEffect
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EAbilityEffectType Type = EAbilityEffectType::Damage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "Type != EAbilityEffectType::MoveSource", EditConditionHides))
	EAreaPart AreaPart = EAreaPart::All;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "Type == EAbilityEffectType::Damage || Type == EAbilityEffectType::Heal || Type == EAbilityEffectType::Push || Type == EAbilityEffectType::UnitStatus", EditConditionHides))
	ETargetFilter Filter = ETargetFilter::AllUnits;

	// Величина урона или лечения
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "Type == EAbilityEffectType::Damage || Type == EAbilityEffectType::Heal", EditConditionHides))
	int32 Amount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "Type == EAbilityEffectType::Push", EditConditionHides))
	EPushDirection PushDirection = EPushDirection::AbilityDirection;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "Type == EAbilityEffectType::Push", EditConditionHides))
	int32 PushDistance = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "Type == EAbilityEffectType::MoveSource", EditConditionHides))
	ESourceMoveMode MoveMode = ESourceMoveMode::Dash;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "Type == EAbilityEffectType::UnitStatus || Type == EAbilityEffectType::TileStatus", EditConditionHides))
	TObjectPtr<UObject> Status = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (EditCondition = "Type == EAbilityEffectType::UnitStatus || Type == EAbilityEffectType::TileStatus", EditConditionHides))
	int32 Duration = 0;
};

// Адрес параметра. Для параметров эффекта (EffectAmount, PushDistance, StatusDuration)
// EffectIndex - индекс в Effects, для остальных не используется
USTRUCT(BlueprintType)
struct FAbilityParamKey
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EAbilityParam Param = EAbilityParam::Cooldown;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 EffectIndex = INDEX_NONE;
};

// Переопределение (значение заменяет) или изменение уровня (значение прибавляется)
USTRUCT(BlueprintType)
struct FAbilityParamValue
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FAbilityParamKey Key;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Value = 0;
};

// Narrow progression features, independent of the legacy ability level.
USTRUCT(BlueprintType)
struct FAbilityUpgradeTraits
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bChoosePushDistance = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bChoosePushDirection = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bChooseDamageOrPush = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bChooseAreaSubset = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bChooseDashStop = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bSafeAllyPull = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bFollowUpOnKill = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 WoundedDamageBonus = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 CollisionDamageBonus = 0;
};

// Independent acquisitions are applied after unit overrides and ability levels.
USTRUCT(BlueprintType)
struct FAbilityUpgrade
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FName UpgradeId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FAbilityParamValue> Changes;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FAbilityUpgradeTraits Traits;
};

USTRUCT(BlueprintType)
struct FLearnedAbilityRecord
{
	GENERATED_BODY()
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FName AbilityId;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	TArray<FName> UpgradeIds;
};

USTRUCT(BlueprintType)
struct FAbilityUseOptions
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FName ModeId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 PushDistance = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FIntPoint> SelectedAreaOffsets;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bSelectAreaSubset = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 DashStopDistance = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bHasFollowUpTile = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint FollowUpTile = FIntPoint::ZeroValue;
};

// Изменения уровня относительно предыдущего
USTRUCT(BlueprintType)
struct FAbilityLevel
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FAbilityParamValue> Changes;
};

// Запись в списке способностей определения юнита
USTRUCT(BlueprintType)
struct FUnitAbilityEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UAbilityDefinition> Ability = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FAbilityParamValue> Overrides;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Level = 1;
};

// Способность с итоговыми значениями параметров. Все правила работают только с ней.
// Definition нужен UI (название, описание, иконка)
USTRUCT(BlueprintType)
struct FResolvedAbility
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UAbilityDefinition> Definition = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FAbilityTargeting Targeting;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FAbilityAreaSpec Area;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FAbilityEffect> Effects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Cooldown = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FAbilityUpgradeTraits Traits;
};

// Способность юнита в бою: итоговые значения, уровень, оставшаяся перезарядка и ход использования
USTRUCT(BlueprintType)
struct FUnitAbilityState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FResolvedAbility Ability;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Level = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 RemainingCooldown = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 UsedOnTurn = INDEX_NONE;

	bool IsReady() const
	{
		return RemainingCooldown == 0;
	}
};

// Затронутые тайлы. bHasCenter ложно, если центр вне поля, это тайл источника без bAffectsSource
// или шаблон без смещения (0,0)
USTRUCT(BlueprintType)
struct FAffectedArea
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Center = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bHasCenter = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FIntPoint> Edge;

	bool Contains(const FIntPoint& Tile, EAreaPart Part) const
	{
		const bool bInCenter = bHasCenter && Tile == Center;
		switch (Part)
		{
		case EAreaPart::Center:
			return bInCenter;
		case EAreaPart::Edge:
			return Edge.Contains(Tile);
		default:
			return bInCenter || Edge.Contains(Tile);
		}
	}

	// Заменяет содержимое Out тайлами части области. Для All центр идёт первым
	void GetTiles(EAreaPart Part, TArray<FIntPoint>& Out) const
	{
		Out.Reset();
		if (Part != EAreaPart::Edge && bHasCenter)
		{
			Out.Add(Center);
		}
		if (Part != EAreaPart::Center)
		{
			for (const FIntPoint& Tile : Edge)
			{
				Out.AddUnique(Tile);
			}
		}
	}

	TArray<FIntPoint> GetAllTiles() const
	{
		TArray<FIntPoint> Result;
		GetTiles(EAreaPart::All, Result);
		return Result;
	}
};

// Одно применение: выбранная клетка, фактическая точка цели (для снаряда отличается),
// направление и область, построенная один раз
USTRUCT(BlueprintType)
struct FAbilityCast
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 SourceId = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint SourcePosition = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint SelectedTile = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint TargetPoint = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EGridDirection Direction = EGridDirection::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FAffectedArea Area;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FAbilityUseOptions Options;
};

// Одно изменение боя. Значения полей по типам событий - TD 5.3
USTRUCT(BlueprintType)
struct FAbilityEvent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EAbilityEventType Type = EAbilityEventType::Damage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FBattleTargetRef Target;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FBattleTargetRef OtherTarget;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 UnitId = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 OtherUnitId = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Amount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint From = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint To = FIntPoint::ZeroValue;

	// Для Damage: урон столкновения
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bCollision = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 EffectIndex = INDEX_NONE;

	// Legacy unit fields remain readable while callers move to typed references.
	FBattleTargetRef GetTarget() const { return Target.IsValid() ? Target : FBattleTargetRef::Unit(UnitId); }
	FBattleTargetRef GetOtherTarget() const { return OtherTarget.IsValid() ? OtherTarget : FBattleTargetRef::Unit(OtherUnitId); }
};

// Forecast of one already announced intent after the ability, without retargeting.
USTRUCT(BlueprintType)
struct FAbilityIntentPreview
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly)
	int32 UnitId = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly)
	int32 Order = 0;
	UPROPERTY(BlueprintReadOnly)
	bool bActive = false;
	UPROPERTY(BlueprintReadOnly)
	FAbilityCast Cast;
	UPROPERTY(BlueprintReadOnly)
	TArray<FAbilityEvent> Events;
	UPROPERTY(BlueprintReadOnly)
	TMap<FIntPoint, int32> TileDamage;
	UPROPERTY(BlueprintReadOnly)
	TMap<FIntPoint, EGridDirection> PushDirections;
	UPROPERTY(BlueprintReadOnly)
	bool bScenarioChanged = false;
	UPROPERTY(BlueprintReadOnly)
	FScenarioState ScenarioAfter;
};

// Полный результат способности в порядке событий
USTRUCT(BlueprintType)
struct FAbilityOutcome
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FAbilityCast Cast;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FAbilityEvent> Events;

	UPROPERTY(BlueprintReadOnly)
	bool bScenarioChanged = false;
	UPROPERTY(BlueprintReadOnly)
	FScenarioState ScenarioAfter;
	UPROPERTY(BlueprintReadOnly)
	TArray<FAbilityIntentPreview> IntentPreviews;

	bool WillFailObjective() const { return bScenarioChanged && ScenarioAfter.State == EObjectiveState::Failed; }
	bool IsObjectDestroyed(int32 ObjectId) const
	{
		return Events.ContainsByPredicate([ObjectId](const FAbilityEvent& Event)
		{
			return Event.Type == EAbilityEventType::ObjectDestroyed && Event.GetTarget() == FBattleTargetRef::Object(ObjectId);
		});
	}

	// Суммарный урон юниту, включая столкновения
	int32 GetDamageTo(int32 UnitId) const
	{
		return GetDamageTo(FBattleTargetRef::Unit(UnitId));
	}

	int32 GetDamageTo(FBattleTargetRef Target) const
	{
		int32 Total = 0;
		for (const FAbilityEvent& Event : Events)
		{
			if (Event.Type == EAbilityEventType::Damage && Event.GetTarget() == Target)
			{
				Total += Event.Amount;
			}
		}
		return Total;
	}

	bool IsKilled(int32 UnitId) const
	{
		return Events.ContainsByPredicate([UnitId](const FAbilityEvent& Event)
		{
			return Event.Type == EAbilityEventType::Death && Event.GetTarget() == FBattleTargetRef::Unit(UnitId);
		});
	}

	// Клетка после последнего перемещения юнита. Ложь, если юнит не перемещался
	bool GetFinalPosition(int32 UnitId, FIntPoint& OutPosition) const
	{
		for (int32 Index = Events.Num() - 1; Index >= 0; --Index)
		{
			const FAbilityEvent& Event = Events[Index];
			if (Event.GetTarget() == FBattleTargetRef::Unit(UnitId)
				&& (Event.Type == EAbilityEventType::Push || Event.Type == EAbilityEventType::SourceMove))
			{
				OutPosition = Event.To;
				return true;
			}
		}
		return false;
	}
};
