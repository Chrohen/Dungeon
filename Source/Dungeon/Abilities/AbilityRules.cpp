#include "Abilities/AbilityRules.h"
#include "Algo/Sort.h"
#include "Grid/GridModel.h"
#include "Objectives/ScenarioRules.h"

namespace
{
	FIntPoint AreaOffsetForRight(const FAbilityCast& Cast, FIntPoint Tile)
	{
		const EGridDirection Inverse = Cast.Direction == EGridDirection::Up ? EGridDirection::Down :
			(Cast.Direction == EGridDirection::Down ? EGridDirection::Up : Cast.Direction);
		return FAbilityRules::RotateOffset(Tile - Cast.TargetPoint, Inverse);
	}

	void ApplyAreaSelection(FAbilityCast& Cast)
	{
		if (!Cast.Options.bSelectAreaSubset) { return; }
		auto Selected = [&](FIntPoint Tile) { return Cast.Options.SelectedAreaOffsets.Contains(AreaOffsetForRight(Cast, Tile)); };
		Cast.Area.bHasCenter &= Selected(Cast.Area.Center);
		Cast.Area.Edge.RemoveAll([&](FIntPoint Tile) { return !Selected(Tile); });
	}

	bool HasClearLine(const FGridModel& Grid, FIntPoint From, FIntPoint To)
	{
		if (From == To || (From.X != To.X && From.Y != To.Y)) { return false; }
		const FIntPoint Step(FMath::Sign(To.X - From.X), FMath::Sign(To.Y - From.Y));
		for (FIntPoint Tile = From + Step; Tile != To + Step; Tile += Step)
		{
			if (!Grid.IsPassable(Tile)) { return false; }
		}
		return true;
	}
}

int32 FAbilityRules::Distance(FIntPoint A, FIntPoint B)
{
	return FMath::Abs(A.X - B.X) + FMath::Abs(A.Y - B.Y);
}

EGridDirection FAbilityRules::GetDirection(FIntPoint From, FIntPoint To)
{
	if (From == To)
	{
		return EGridDirection::None;
	}
	if (From.X == To.X)
	{
		return To.Y > From.Y ? EGridDirection::Down : EGridDirection::Up;
	}
	if (From.Y == To.Y)
	{
		return To.X > From.X ? EGridDirection::Right : EGridDirection::Left;
	}
	return EGridDirection::None;
}

FIntPoint FAbilityRules::DirectionToOffset(EGridDirection Dir)
{
	switch (Dir)
	{
	case EGridDirection::Up:
		return FIntPoint(0, -1);
	case EGridDirection::Down:
		return FIntPoint(0, 1);
	case EGridDirection::Left:
		return FIntPoint(-1, 0);
	case EGridDirection::Right:
		return FIntPoint(1, 0);
	default:
		return FIntPoint::ZeroValue;
	}
}

FIntPoint FAbilityRules::GetPushStep(EPushDirection PushDirection, FIntPoint SourcePos, FIntPoint TargetPoint, FIntPoint Position)
{
	// Шаг от опорной клетки к позиции по оси с большей разностью координат
	auto StepAway = [](FIntPoint Reference, FIntPoint Pos)
	{
		const FIntPoint Delta = Pos - Reference;
		const int32 AbsX = FMath::Abs(Delta.X);
		const int32 AbsY = FMath::Abs(Delta.Y);
		if (AbsX == AbsY)
		{
			return FIntPoint::ZeroValue;
		}
		return AbsX > AbsY ? FIntPoint(FMath::Sign(Delta.X), 0) : FIntPoint(0, FMath::Sign(Delta.Y));
	};

	switch (PushDirection)
	{
	case EPushDirection::AwayFromSource:
		return StepAway(SourcePos, Position);
	case EPushDirection::TowardSource:
		return FIntPoint::ZeroValue - StepAway(SourcePos, Position);
	case EPushDirection::AwayFromCenter:
		return StepAway(TargetPoint, Position);
	default:
		return FIntPoint::ZeroValue;
	}
}

int32 FAbilityRules::GetAreaDamage(const FResolvedAbility& A, const FAffectedArea& Area, FIntPoint Tile)
{
	int32 Damage = 0;
	for (const FAbilityEffect& Effect : A.Effects)
	{
		if (Effect.Type == EAbilityEffectType::Damage && Area.Contains(Tile, Effect.AreaPart))
		{
			Damage += Effect.Amount;
		}
	}
	return Damage;
}

FIntPoint FAbilityRules::RotateOffset(FIntPoint OffsetForRight, EGridDirection Dir)
{
	const int32 A = OffsetForRight.X;
	const int32 B = OffsetForRight.Y;
	switch (Dir)
	{
	case EGridDirection::Down:
		return FIntPoint(-B, A);
	case EGridDirection::Left:
		return FIntPoint(-A, -B);
	case EGridDirection::Up:
		return FIntPoint(B, -A);
	default:
		return OffsetForRight;
	}
}

bool FAbilityRules::IsInTargetingShape(FIntPoint Source, FIntPoint Tile, const FAbilityTargeting& T)
{
	const int32 Dist = Distance(Source, Tile);
	if (Dist < T.MinRange || Dist > T.MaxRange)
	{
		return false;
	}
	return T.Shape != ETargetingShape::Cross || Source.X == Tile.X || Source.Y == Tile.Y;
}

FIntPoint FAbilityRules::TraceProjectile(const FGridModel& Grid, FIntPoint Source, EGridDirection Dir, int32 MaxRange)
{
	const FIntPoint Step = DirectionToOffset(Dir);
	FIntPoint Last = Source;
	for (int32 Index = 1; Index <= MaxRange; ++Index)
	{
		const FIntPoint Tile = Source + Step * Index;
		if (!Grid.IsInside(Tile))
		{
			break;
		}
		if (!Grid.IsPassable(Tile) || Grid.IsOccupied(Tile))
		{
			return Tile;
		}
		Last = Tile;
	}
	return Last;
}

bool FAbilityRules::CheckRequirement(const FBattleSimState& S, int32 SourceId, FIntPoint Tile, ETargetRequirement R)
{
	switch (R)
	{
	case ETargetRequirement::AnyTile:
		return S.Grid.IsInside(Tile);
	case ETargetRequirement::Unit:
		return S.FindUnitAt(Tile) != nullptr;
	case ETargetRequirement::Enemy:
	case ETargetRequirement::Ally:
	{
		const FSimUnit* Source = S.FindUnit(SourceId);
		const FSimUnit* Target = S.FindUnitAt(Tile);
		if (Source == nullptr || Target == nullptr)
		{
			return false;
		}
		const bool bSameTeam = Target->Team == Source->Team;
		return R == ETargetRequirement::Ally ? bSameTeam : !bSameTeam;
	}
	case ETargetRequirement::FreePassable:
		return S.Grid.IsPassable(Tile) && !S.Grid.IsOccupied(Tile);
	}
	return false;
}

bool FAbilityRules::MakeCast(const FBattleSimState& S, int32 SourceId, const FResolvedAbility& A, FIntPoint SelectedTile, FAbilityCast& Out,
	const FAbilityUseOptions& Options, EAbilityCastFailure* Failure)
{
	if (Failure) { *Failure = EAbilityCastFailure::InvalidTarget; }
	// 1) источник жив, клетка внутри поля и в форме наведения
	const FSimUnit* Source = S.FindUnit(SourceId);
	if (Source == nullptr || !Source->IsOnField()
		|| !S.Grid.IsInside(SelectedTile)
		|| !IsInTargetingShape(Source->Position, SelectedTile, A.Targeting))
	{
		return false;
	}

	// 2) направление
	if (A.Targeting.Trajectory == ETrajectory::ClearLine && !HasClearLine(S.Grid, Source->Position, SelectedTile))
	{
		return false;
	}

	FAbilityCast Cast;
	Cast.SourceId = SourceId;
	Cast.SourcePosition = Source->Position;
	Cast.SelectedTile = SelectedTile;
	Cast.Direction = GetDirection(Source->Position, SelectedTile);

	// 3) точка цели. MinRange ограничивает только выбор клетки, снаряд летит с соседней клетки
	Cast.TargetPoint = A.Targeting.Trajectory == ETrajectory::Projectile
		? TraceProjectile(S.Grid, Source->Position, Cast.Direction, A.Targeting.MaxRange)
		: SelectedTile;

	// 4) требование проверяется для фактической точки цели
	if (!CheckRequirement(S, SourceId, Cast.TargetPoint, A.Targeting.Requirement))
	{
		return false;
	}

	// 5) область
	BuildArea(S.Grid, Source->Position, Cast.TargetPoint, Cast.Direction, A.Area, Cast.Area);
	Cast.Options = Options;
	if (!ValidateUseOptions(S, A, Cast, Options))
	{
		if (Failure) { *Failure = EAbilityCastFailure::InvalidUseOptions; }
		return false;
	}
	ApplyAreaSelection(Cast);
	Out = MoveTemp(Cast);
	if (Failure) { *Failure = EAbilityCastFailure::None; }
	return true;
}

bool FAbilityRules::ValidateUseOptions(const FBattleSimState& S, const FResolvedAbility& A,
	const FAbilityCast& Cast, const FAbilityUseOptions& Options)
{
	const int32 SourceId = Cast.SourceId;
	const FSimUnit* Source = S.FindUnit(SourceId);
	if (!Source || !Source->IsOnField()) { return false; }
	const FAbilityUpgradeTraits& Traits = A.Traits;
	const bool bHasPush = A.Effects.ContainsByPredicate([](const FAbilityEffect& E) { return E.Type == EAbilityEffectType::Push; });
	const bool bHasDamage = A.Effects.ContainsByPredicate([](const FAbilityEffect& E) { return E.Type == EAbilityEffectType::Damage; });
	const bool bHasDash = A.Effects.ContainsByPredicate([](const FAbilityEffect& E) { return E.Type == EAbilityEffectType::MoveSource && E.MoveMode == ESourceMoveMode::Dash; });
	const bool bConvertsDamageToPush = Traits.bChooseDamageOrPush && bHasDamage && Options.ModeId == TEXT("Push");
	if (Options.PushDistance != 0 && (!Traits.bChoosePushDistance || (!bHasPush && !bConvertsDamageToPush)
		|| (Options.PushDistance != 1 && Options.PushDistance != 2))) { return false; }
	if (Options.DashStopDistance != 0 && (!Traits.bChooseDashStop || !bHasDash
		|| (Options.DashStopDistance != 1 && Options.DashStopDistance != 2))) { return false; }
	if (!Options.ModeId.IsNone())
	{
		const bool bDamageMode = Traits.bChooseDamageOrPush && bHasDamage && (Options.ModeId == TEXT("Damage") || Options.ModeId == TEXT("Push"));
		const bool bDirectionMode = Traits.bChoosePushDirection && bHasPush && (Options.ModeId == TEXT("Push") || Options.ModeId == TEXT("Pull"));
		if (!bDamageMode && !bDirectionMode) { return false; }
	}
	if ((!Options.SelectedAreaOffsets.IsEmpty() || Options.bSelectAreaSubset) && !Traits.bChooseAreaSubset) { return false; }
	if (!Options.bSelectAreaSubset && !Options.SelectedAreaOffsets.IsEmpty()) { return false; }
	if (Options.bSelectAreaSubset)
	{
		if (A.Area.Type == EAreaType::Tile) { return false; }
		TSet<FIntPoint> Selected;
		const TArray<FIntPoint> Tiles = Cast.Area.GetAllTiles();
		for (FIntPoint Offset : Options.SelectedAreaOffsets)
		{
			// Compare with bounded field offsets before any arithmetic on untrusted values.
			const bool bInArea = Tiles.ContainsByPredicate([&](FIntPoint Tile)
			{
				return AreaOffsetForRight(Cast, Tile) == Offset;
			});
			if (Offset.X == MIN_int32 || Offset.Y == MIN_int32 || Selected.Contains(Offset)) { return false; }
			if (!bInArea) { return false; }
			Selected.Add(Offset);
		}
	}
	if (Options.DashStopDistance != 0)
	{
		const int32 Steps = Distance(Source->Position, Cast.TargetPoint) - Options.DashStopDistance;
		if (Steps < 0) { return false; }
		const FIntPoint Step = DirectionToOffset(Cast.Direction);
		for (int32 Index = 1; Index <= Steps; ++Index)
		{
			const FIntPoint Tile = Source->Position + Step * Index;
			if (!S.Grid.IsPassable(Tile) || S.Grid.IsOccupied(Tile)) { return false; }
		}
	}
	if (Options.bHasFollowUpTile)
	{
		if (!Traits.bFollowUpOnKill || !bHasDamage || !S.Grid.IsInside(Options.FollowUpTile)) { return false; }
		FBattleSimState Copy = S;
		FAbilityOutcome Outcome;
		FAbilityCast WithoutFollowUp = Cast;
		WithoutFollowUp.Options = Options;
		WithoutFollowUp.Options.bHasFollowUpTile = false;
		ApplyAreaSelection(WithoutFollowUp);
		Simulate(Copy, A, WithoutFollowUp, Outcome, false);
		const FSimUnit* After = Copy.FindUnit(SourceId);
		const bool bKilledEnemy = Outcome.Events.ContainsByPredicate([&](const FAbilityEvent& E)
		{
			const FSimUnit* Killed = S.FindUnit(E.UnitId);
			return E.Type == EAbilityEventType::Death && Killed && Killed->Team != Source->Team;
		});
		if (!bKilledEnemy || !After || !After->IsOnField() || Distance(After->Position, Options.FollowUpTile) != 1
			|| !Copy.Grid.IsPassable(Options.FollowUpTile) || Copy.Grid.IsOccupied(Options.FollowUpTile)) { return false; }
	}
	else if (Options.FollowUpTile != FIntPoint::ZeroValue) { return false; }
	return true;
}

bool FAbilityRules::MakeIntentCast(const FBattleSimState& S, int32 SourceId, const FResolvedAbility& A, const FMonsterIntent& Intent, FAbilityCast& Out)
{
	const FSimUnit* Source = S.FindUnit(SourceId);
	if (Source == nullptr || !Source->IsOnField())
	{
		return false;
	}

	FAbilityCast Cast;
	Cast.SourceId = SourceId;
	Cast.SourcePosition = Source->Position;
	Cast.SelectedTile = Source->Position + Intent.SelectedOffset;
	if (A.Targeting.Trajectory == ETrajectory::ClearLine && !HasClearLine(S.Grid, Source->Position, Cast.SelectedTile))
	{
		return false;
	}
	Cast.Direction = Intent.Direction;
	Cast.TargetPoint = A.Targeting.Trajectory == ETrajectory::Projectile
		? TraceProjectile(S.Grid, Source->Position, Cast.Direction, A.Targeting.MaxRange)
		: Cast.SelectedTile;
	BuildArea(S.Grid, Source->Position, Cast.TargetPoint, Cast.Direction, A.Area, Cast.Area);
	Out = MoveTemp(Cast);
	return true;
}

void FAbilityRules::GetSelectableTiles(const FBattleSimState& S, int32 SourceId, const FResolvedAbility& A, TArray<FIntPoint>& Out,
	const FAbilityUseOptions& Options)
{
	Out.Reset();
	FAbilityCast Cast;
	for (int32 Y = 0; Y < S.Grid.Height; ++Y)
	{
		for (int32 X = 0; X < S.Grid.Width; ++X)
		{
			if (MakeCast(S, SourceId, A, FIntPoint(X, Y), Cast, Options))
			{
				Out.Add(FIntPoint(X, Y));
			}
		}
	}
}

void FAbilityRules::BuildArea(const FGridModel& Grid, FIntPoint SourcePos, FIntPoint Target, EGridDirection Dir, const FAbilityAreaSpec& Spec, FAffectedArea& Out)
{
	Out = FAffectedArea();
	Out.Center = Target;

	bool bHasCenter = true;
	TArray<FIntPoint> Edge;
	const FIntPoint Step = DirectionToOffset(Dir);
	const bool bNeedsDirection = Spec.Type == EAreaType::Line || Spec.Type == EAreaType::CrossLine || Spec.Type == EAreaType::Path;

	if (bNeedsDirection && Dir == EGridDirection::None)
	{
		bHasCenter = false;
	}
	else
	{
		switch (Spec.Type)
		{
		case EAreaType::Tile:
			break;
		case EAreaType::Diamond:
			for (int32 DY = -Spec.Size; DY <= Spec.Size; ++DY)
			{
				const int32 Span = Spec.Size - FMath::Abs(DY);
				for (int32 DX = -Span; DX <= Span; ++DX)
				{
					if (DX != 0 || DY != 0)
					{
						Edge.Add(Target + FIntPoint(DX, DY));
					}
				}
			}
			break;
		case EAreaType::Line:
			// Size - длина вместе с точкой цели
			for (int32 Index = 1; Index < Spec.Size; ++Index)
			{
				Edge.Add(Target + Step * Index);
			}
			break;
		case EAreaType::CrossLine:
		{
			const FIntPoint Side(Step.Y != 0 ? 1 : 0, Step.X != 0 ? 1 : 0);
			for (int32 Index = 1; Index <= Spec.Size; ++Index)
			{
				Edge.Add(Target + Side * Index);
				Edge.Add(Target - Side * Index);
			}
			break;
		}
		case EAreaType::Path:
			// От соседней с источником клетки до точки цели, не включая её
			if (GetDirection(SourcePos, Target) == Dir)
			{
				for (int32 Index = 1; Index < Distance(SourcePos, Target); ++Index)
				{
					Edge.Add(SourcePos + Step * Index);
				}
			}
			break;
		case EAreaType::Pattern:
			bHasCenter = false;
			for (const FIntPoint& Offset : Spec.Offsets)
			{
				if (Offset == FIntPoint::ZeroValue)
				{
					bHasCenter = true;
				}
				else
				{
					Edge.AddUnique(Target + RotateOffset(Offset, Dir));
				}
			}
			break;
		}
	}

	// Клетки вне поля и тайл источника не входят в область. bAffectsSource тайл не добавляет
	auto IsExcluded = [&](const FIntPoint& Tile)
	{
		return !Grid.IsInside(Tile) || (!Spec.bAffectsSource && Tile == SourcePos);
	};
	Out.bHasCenter = bHasCenter && !IsExcluded(Target);
	for (const FIntPoint& Tile : Edge)
	{
		if (!IsExcluded(Tile))
		{
			Out.Edge.Add(Tile);
		}
	}
}

namespace
{
	FAbilityEvent MakeEvent(EAbilityEventType Type, int32 UnitId, int32 OtherUnitId, int32 Amount, int32 EffectIndex)
	{
		FAbilityEvent Event;
		Event.Type = Type;
		Event.UnitId = UnitId;
		Event.OtherUnitId = OtherUnitId;
		Event.Target = FBattleTargetRef::Unit(UnitId);
		Event.OtherTarget = FBattleTargetRef::Unit(OtherUnitId);
		Event.Amount = Amount;
		Event.EffectIndex = EffectIndex;
		return Event;
	}

	// Живые юниты на клетках части области в момент вызова, по фильтру относительно команды источника.
	// Источник - цель, только если задан bAffectsSource
	void CollectTargets(const FBattleSimState& S, const FResolvedAbility& A, const FAbilityCast& Cast, const FAbilityEffect& Effect, TArray<int32>& OutIds)
	{
		OutIds.Reset();
		const FSimUnit* Source = S.FindUnit(Cast.SourceId);
		if (Source == nullptr)
		{
			return;
		}

		TArray<FIntPoint> Tiles;
		Cast.Area.GetTiles(Effect.AreaPart, Tiles);
		for (const FIntPoint& Tile : Tiles)
		{
			const FSimUnit* Unit = S.FindUnitAt(Tile);
			if (Unit == nullptr || !FAbilityRules::PassesFilter(S, Cast.SourceId, FBattleTargetRef::Unit(Unit->UnitId), Effect))
			{
				continue;
			}
			if (Unit->UnitId == Cast.SourceId && !A.Area.bAffectsSource)
			{
				continue;
			}
			OutIds.Add(Unit->UnitId);
		}
	}

	void ApplyDamageEffect(FBattleSimState& S, const FAbilityCast& Cast, int32 EffectIndex, int32 UnitId, int32 Amount, bool bCollision, FAbilityOutcome& Out)
	{
		int32 Lost = 0;
		S.ApplyDamage(UnitId, Amount, Lost);
		if (Lost > 0)
		{
			FAbilityEvent Event = MakeEvent(EAbilityEventType::Damage, UnitId, Cast.SourceId, Lost, EffectIndex);
			Event.bCollision = bCollision;
			Event.From = Event.To = S.FindUnit(UnitId)->Position;
			Out.Events.Add(Event);
		}
	}

	void ApplyPush(FBattleSimState& S, const FResolvedAbility& A, const FAbilityCast& Cast, const FAbilityEffect& Effect, int32 EffectIndex, const TArray<int32>& TargetIds, FAbilityOutcome& Out)
	{
		const FSimUnit* Source = S.FindUnit(Cast.SourceId);
		if (Source == nullptr || Effect.PushDistance <= 0)
		{
			return;
		}
		const FIntPoint SourcePos = Source->Position;

		struct FPushItem
		{
			int32 UnitId;
			FIntPoint Step;
			int32 Key;
		};

		// Направление и порядок считаются до начала смещения (опорные клетки в ходе эффекта не меняются)
		TArray<FPushItem> Items;
		for (int32 UnitId : TargetIds)
		{
			const FIntPoint Position = S.FindUnit(UnitId)->Position;
			FIntPoint Step = FIntPoint::ZeroValue;
			int32 Key = 0;
			switch (Effect.PushDirection)
			{
			case EPushDirection::AbilityDirection:
				Step = FAbilityRules::DirectionToOffset(Cast.Direction);
				Key = Position.X * Step.X + Position.Y * Step.Y;
				break;
			case EPushDirection::AwayFromSource:
				Step = FAbilityRules::GetPushStep(Effect.PushDirection, SourcePos, Cast.TargetPoint, Position);
				Key = FAbilityRules::Distance(Position, SourcePos);
				break;
			case EPushDirection::TowardSource:
				Step = FAbilityRules::GetPushStep(Effect.PushDirection, SourcePos, Cast.TargetPoint, Position);
				Key = -FAbilityRules::Distance(Position, SourcePos);
				break;
			case EPushDirection::AwayFromCenter:
				Step = FAbilityRules::GetPushStep(Effect.PushDirection, SourcePos, Cast.TargetPoint, Position);
				Key = FAbilityRules::Distance(Position, Cast.TargetPoint);
				break;
			}
			if (Step != FIntPoint::ZeroValue)
			{
				Items.Add({ UnitId, Step, Key });
			}
		}

		// Первым сдвигается самый дальний; при равенстве - по возрастанию UnitId
		Algo::Sort(Items, [](const FPushItem& A, const FPushItem& B)
		{
			return A.Key != B.Key ? A.Key > B.Key : A.UnitId < B.UnitId;
		});

		for (const FPushItem& Item : Items)
		{
			const FIntPoint Start = S.FindUnit(Item.UnitId)->Position;
			FIntPoint Position = Start;
			int32 Moved = 0;
			bool bCollided = false;
			int32 OtherId = INDEX_NONE;
			int32 BlockedObjectId = INDEX_NONE;
			FIntPoint Blocked = Start;

			for (int32 Index = 0; Index < Effect.PushDistance; ++Index)
			{
				const FIntPoint Next = Position + Item.Step;
				if (!S.Grid.IsInside(Next) || !S.Grid.IsPassable(Next))
				{
					bCollided = true;
					if (const FGridObjectOccupant* Object = S.Grid.GetObjectOccupant(Next)) { BlockedObjectId = Object->ObjectId; }
				}
				else if (const FGridOccupant* Occupant = S.Grid.GetOccupant(Next))
				{
					bCollided = true;
					OtherId = Occupant->UnitId;
				}
				else
				{
					S.MoveUnit(Item.UnitId, Next);
					Position = Next;
					++Moved;
				}
				if (bCollided)
				{
					Blocked = Next;
					break;
				}
			}

			if (Moved > 0)
			{
				FAbilityEvent Event = MakeEvent(EAbilityEventType::Push, Item.UnitId, INDEX_NONE, Moved, EffectIndex);
				Event.From = Start;
				Event.To = Position;
				Out.Events.Add(Event);
			}
			if (bCollided)
			{
				FAbilityEvent Event = MakeEvent(EAbilityEventType::Collision, Item.UnitId, OtherId, S.CollisionDamage, EffectIndex);
				if (BlockedObjectId != INDEX_NONE) { Event.OtherTarget = FBattleTargetRef::Object(BlockedObjectId); }
				Event.From = Position;
				Event.To = Blocked;
				Out.Events.Add(Event);

				const bool bSafe = A.Traits.bSafeAllyPull && Effect.PushDirection == EPushDirection::TowardSource
					&& S.FindUnit(Item.UnitId)->Team == Source->Team;
				if (!bSafe) { ApplyDamageEffect(S, Cast, EffectIndex, Item.UnitId, S.CollisionDamage + A.Traits.CollisionDamageBonus, true, Out); }
				if (OtherId != INDEX_NONE)
				{
					ApplyDamageEffect(S, Cast, EffectIndex, OtherId, S.CollisionDamage, true, Out);
				}
			}
		}
	}

	void ApplyMoveSource(FBattleSimState& S, const FAbilityCast& Cast, const FAbilityEffect& Effect, int32 EffectIndex, FAbilityOutcome& Out)
	{
		const FSimUnit* Source = S.FindUnit(Cast.SourceId);
		if (Source == nullptr)
		{
			return;
		}
		const FIntPoint Start = Source->Position;
		const FIntPoint Target = Cast.TargetPoint;

		if (Effect.MoveMode == ESourceMoveMode::Dash)
		{
			// Идёт по направлению способности к точке цели, останавливается на ней или перед препятствием
			if (Cast.Direction == EGridDirection::None || FAbilityRules::GetDirection(Start, Target) != Cast.Direction)
			{
				return;
			}
			const FIntPoint Step = FAbilityRules::DirectionToOffset(Cast.Direction);
			const int32 Steps = FMath::Max(0, FAbilityRules::Distance(Start, Target) - Cast.Options.DashStopDistance);
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				if (!S.MoveUnit(Cast.SourceId, S.FindUnit(Cast.SourceId)->Position + Step))
				{
					break;
				}
			}
		}
		else
		{
			// Прыжок: в точку цели, если она внутри поля, проходима и свободна
			S.MoveUnit(Cast.SourceId, Target);
		}

		const FIntPoint End = S.FindUnit(Cast.SourceId)->Position;
		if (End != Start)
		{
			FAbilityEvent Event = MakeEvent(EAbilityEventType::SourceMove, Cast.SourceId, INDEX_NONE, 0, EffectIndex);
			Event.From = Start;
			Event.To = End;
			Out.Events.Add(Event);
		}
	}

	// Юниты со здоровьем 0 погибают, клетка освобождается
	void ResolveDeaths(FBattleSimState& S, const FAbilityCast& Cast, int32 EffectIndex, FAbilityOutcome& Out)
	{
		for (FSimUnit& Unit : S.Units)
		{
			if (Unit.bAlive && Unit.Health <= 0)
			{
				FAbilityEvent Event = MakeEvent(EAbilityEventType::Death, Unit.UnitId, Cast.SourceId, 0, EffectIndex);
				Event.From = Unit.Position;
				Event.To = Unit.Position;
				S.KillUnit(Unit.UnitId);
				Out.Events.Add(Event);
			}
		}
		for (FObjectiveObjectState& Object : S.Objects)
		{
			if (!Object.bDestroyed && Object.IsDestructible() && Object.Health <= 0)
			{
				FAbilityEvent Event = MakeEvent(EAbilityEventType::ObjectDestroyed, INDEX_NONE, Cast.SourceId, 0, EffectIndex);
				Event.Target = FBattleTargetRef::Object(Object.ObjectId);
				Event.From = Event.To = Object.Position;
				S.DestroyObject(Object.ObjectId);
				Out.Events.Add(Event);
			}
		}
	}
}

bool FAbilityRules::PassesFilter(const FBattleSimState& S, int32 SourceId, FBattleTargetRef Target, const FAbilityEffect& Effect)
{
	const FSimUnit* Source = S.FindUnit(SourceId);
	// The source may die during an earlier effect; the remaining effects still resolve.
	if (Source == nullptr) { return false; }
	if (Target.Kind == EBattleTargetKind::Object)
	{
		const FObjectiveObjectState* Object = S.FindObject(Target.Id);
		return Effect.Type == EAbilityEffectType::Damage && Effect.Filter == ETargetFilter::UnitsAndDestructibleObjects
			&& Object != nullptr && !Object->bDestroyed && Object->IsDestructible() && Object->bDamageable && Object->Health > 0;
	}
	const FSimUnit* Unit = S.FindUnit(Target.Id);
	if (Unit == nullptr || !Unit->IsOnField()) { return false; }
	switch (Effect.Filter)
	{
	case ETargetFilter::Enemies: return Unit->Team != Source->Team;
	case ETargetFilter::Allies: return Unit->Team == Source->Team;
	case ETargetFilter::AllUnits:
	case ETargetFilter::UnitsAndDestructibleObjects: return true;
	}
	return false;
}

void FAbilityRules::Simulate(FBattleSimState& S, const FResolvedAbility& A, const FAbilityCast& Cast, FAbilityOutcome& Out, bool bForecastIntents)
{
	Out = FAbilityOutcome();
	Out.Cast = Cast;

	const FSimUnit* Source = S.FindUnit(Cast.SourceId);
	if (Source == nullptr || !Source->IsOnField())
	{
		return;
	}

	TArray<int32> TargetIds;
	for (int32 EffectIndex = 0; EffectIndex < A.Effects.Num(); ++EffectIndex)
	{
		FAbilityEffect Effect = A.Effects[EffectIndex];
		if (Effect.Type == EAbilityEffectType::Push)
		{
			if (Cast.Options.PushDistance != 0) { Effect.PushDistance = Cast.Options.PushDistance; }
			if (A.Traits.bChoosePushDirection && !Cast.Options.ModeId.IsNone())
			{ Effect.PushDirection = Cast.Options.ModeId == TEXT("Pull") ? EPushDirection::TowardSource : EPushDirection::AwayFromSource; }
		}
		if (Effect.Type == EAbilityEffectType::Damage && A.Traits.bChooseDamageOrPush && Cast.Options.ModeId == TEXT("Push"))
		{
			Effect.Type = EAbilityEffectType::Push; Effect.PushDistance = 1; Effect.PushDirection = EPushDirection::AbilityDirection;
		}
		switch (Effect.Type)
		{
		case EAbilityEffectType::Damage:
			if (A.Traits.bChooseDashStop && Cast.Options.DashStopDistance == 2) { break; }
			CollectTargets(S, A, Cast, Effect, TargetIds);
			// Snapshot the condition for this effect, before applying any of its damage.
			// Earlier effects may wound a target; this effect cannot grant its own bonus.
			{
			TSet<int32> WoundedTargets;
			for (int32 UnitId : TargetIds)
			{
				const FSimUnit* Target = S.FindUnit(UnitId);
				if (Target->Health < Target->MaxHealth) { WoundedTargets.Add(UnitId); }
			}
			for (int32 UnitId : TargetIds)
			{
				const int32 Bonus = WoundedTargets.Contains(UnitId) ? A.Traits.WoundedDamageBonus : 0;
				ApplyDamageEffect(S, Cast, EffectIndex, UnitId, Effect.Amount + Bonus, false, Out);
			}
			}
			{
				TArray<FIntPoint> Tiles;
				Cast.Area.GetTiles(Effect.AreaPart, Tiles);
				for (FIntPoint Tile : Tiles)
				{
					const FObjectiveObjectState* Object = S.FindObjectAt(Tile);
					if (Object == nullptr || !PassesFilter(S, Cast.SourceId, FBattleTargetRef::Object(Object->ObjectId), Effect)) { continue; }
					const int32 Id = Object->ObjectId;
					int32 Lost = 0;
					S.ApplyDamage(FBattleTargetRef::Object(Id), Effect.Amount, Lost);
					if (Lost > 0)
					{
						FAbilityEvent Event = MakeEvent(EAbilityEventType::Damage, INDEX_NONE, Cast.SourceId, Lost, EffectIndex);
						Event.Target = FBattleTargetRef::Object(Id);
						Event.From = Event.To = Tile;
						Out.Events.Add(Event);
					}
				}
			}
			break;
		case EAbilityEffectType::Heal:
			CollectTargets(S, A, Cast, Effect, TargetIds);
			for (int32 UnitId : TargetIds)
			{
				int32 Gained = 0;
				S.ApplyHeal(UnitId, Effect.Amount, Gained);
				if (Gained > 0)
				{
					Out.Events.Add(MakeEvent(EAbilityEventType::Heal, UnitId, Cast.SourceId, Gained, EffectIndex));
				}
			}
			break;
		case EAbilityEffectType::Push:
			CollectTargets(S, A, Cast, Effect, TargetIds);
			ApplyPush(S, A, Cast, Effect, EffectIndex, TargetIds, Out);
			break;
		case EAbilityEffectType::MoveSource:
			ApplyMoveSource(S, Cast, Effect, EffectIndex, Out);
			break;
		case EAbilityEffectType::UnitStatus:
		case EAbilityEffectType::TileStatus:
			//CURRENT-STAGE: состояния не используются
			break;
		}
		ResolveDeaths(S, Cast, EffectIndex, Out);
	}

	if (A.Traits.bFollowUpOnKill && Cast.Options.bHasFollowUpTile && S.FindUnit(Cast.SourceId)->IsOnField()
		&& Out.Events.ContainsByPredicate([&](const FAbilityEvent& E)
		{ const FSimUnit* Killed = S.FindUnit(E.UnitId); return E.Type == EAbilityEventType::Death && Killed && Killed->Team != Source->Team; }))
	{
		const FIntPoint From = S.FindUnit(Cast.SourceId)->Position;
		if (Distance(From, Cast.Options.FollowUpTile) == 1 && S.MoveUnit(Cast.SourceId, Cast.Options.FollowUpTile))
		{
			FAbilityEvent Event = MakeEvent(EAbilityEventType::SourceMove, Cast.SourceId, INDEX_NONE, 0, A.Effects.Num());
			Event.From = From; Event.To = Cast.Options.FollowUpTile; Out.Events.Add(Event);
		}
	}
	FScenarioRules::AfterAbility(S, Out);
	if (bForecastIntents)
	{
		for (const FSimUnit& Unit : S.Units)
		{
			// Dead units retain their announced intent metadata so a forecast can remove it.
			if (!Unit.Intent.bActive && !Out.IsKilled(Unit.UnitId)) { continue; }
			if (Unit.Team != EUnitTeam::Monster) { continue; }
			FAbilityIntentPreview Forecast;
			Forecast.UnitId = Unit.UnitId;
			Forecast.Order = Unit.Intent.Order;
			if (Unit.IsOnField() && Unit.Intent.bActive && Unit.Abilities.IsValidIndex(Unit.Intent.AbilityIndex))
			{
				const FResolvedAbility& Ability = Unit.Abilities[Unit.Intent.AbilityIndex].Ability;
				Forecast.bActive = MakeIntentCast(S, Unit.UnitId, Ability, Unit.Intent, Forecast.Cast);
				if (Forecast.bActive)
				{
					FBattleSimState IntentState = S;
					FAbilityOutcome IntentOutcome;
					Simulate(IntentState, Ability, Forecast.Cast, IntentOutcome, false);
					Forecast.Events = MoveTemp(IntentOutcome.Events);
					Forecast.bScenarioChanged = IntentOutcome.bScenarioChanged;
					Forecast.ScenarioAfter = IntentOutcome.ScenarioAfter;
					for (FIntPoint Tile : Forecast.Cast.Area.GetAllTiles()) { Forecast.TileDamage.Add(Tile, GetAreaDamage(Ability, Forecast.Cast.Area, Tile)); }
					for (const FAbilityEffect& Effect : Ability.Effects)
					{
						if (Effect.Type != EAbilityEffectType::Push || Effect.PushDistance <= 0) { continue; }
						if (Effect.PushDirection == EPushDirection::AbilityDirection)
						{
							if (Forecast.Cast.Direction != EGridDirection::None) { Forecast.PushDirections.Add(Forecast.Cast.TargetPoint, Forecast.Cast.Direction); }
							continue;
						}
						TArray<FIntPoint> Tiles;
						Forecast.Cast.Area.GetTiles(Effect.AreaPart, Tiles);
						for (FIntPoint Tile : Tiles)
						{
							if (S.FindUnitAt(Tile) == nullptr) { continue; }
							const FIntPoint Step = GetPushStep(Effect.PushDirection, Forecast.Cast.SourcePosition, Forecast.Cast.TargetPoint, Tile);
							if (Step != FIntPoint::ZeroValue) { Forecast.PushDirections.Add(Tile, GetDirection(Tile, Tile + Step)); }
						}
					}
				}
			}
			Out.IntentPreviews.Add(MoveTemp(Forecast));
		}
		Out.IntentPreviews.StableSort([](const FAbilityIntentPreview& L, const FAbilityIntentPreview& R) { return L.Order < R.Order; });
	}
}

bool FAbilityRules::Preview(const FBattleSimState& S, const FResolvedAbility& A, const FAbilityCast& Cast, FAbilityOutcome& Out, bool bForecastIntents)
{
	Out = FAbilityOutcome();
	Out.Cast = Cast;
	const FSimUnit* Source = S.FindUnit(Cast.SourceId);
	if (Source == nullptr || !Source->IsOnField())
	{
		return false;
	}

	FBattleSimState Copy = S;
	Simulate(Copy, A, Cast, Out, bForecastIntents);
	return true;
}
