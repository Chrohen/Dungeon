#include "AI/MonsterAI.h"
#include "Abilities/AbilityRules.h"
#include "Grid/GridPathfinder.h"

namespace
{
struct FTarget
{
	FBattleTargetRef Ref;
	FIntPoint Pos;
	int32 HP;
	bool Hero;
};
struct FMove
{
	FIntPoint Tile;
	int32 Cost;
};
bool IsHero(const FSimUnit &U)
{
	return U.IsOnField() && U.Team == EUnitTeam::Hero;
}
bool Protected(const FBattleSimState &S, const FObjectiveObjectState &O)
{
	return O.ObjectId == S.Scenario.ProtectedObjectId && O.IsDestructible() && !O.bDestroyed && O.bDamageable &&
	       O.Health > 0 && S.Scenario.State != EObjectiveState::Completed &&
	       S.Scenario.State != EObjectiveState::Failed;
}
TArray<FTarget> Targets(const FBattleSimState &S)
{
	TArray<FTarget> Out;
	for (const FSimUnit &U : S.Units)
	{
		if (IsHero(U))
		{
			Out.Add({FBattleTargetRef::Unit(U.UnitId), U.Position, U.Health, true});
		}
	}
	for (const FObjectiveObjectState &O : S.Objects)
	{
		if (Protected(S, O))
		{
			Out.Add({FBattleTargetRef::Object(O.ObjectId), O.Position, O.Health, false});
		}
	}
	return Out;
}
int32 Expected(const FMonsterAIContext &C, const FTarget &T)
{
	const int32 *HP = C.ExpectedHealth.Find(T.Ref);
	return FMath::Max(0, HP ? *HP : T.HP);
}
int32 Distance(const FBattleSimState &S, FIntPoint Pos, const FMonsterBehaviorProfile &P, const FMonsterAIContext &C)
{
	int32 Primary = MAX_int32, Other = MAX_int32;
	for (const FTarget &T : Targets(S))
	{
		if (Expected(C, T) <= 0)
		{
			continue;
		}
		int32 &D = T.Hero == (P.PrimaryTarget == EAIPrimaryTarget::Hero) ? Primary : Other;
		D = FMath::Min(D, FAbilityRules::Distance(Pos, T.Pos));
	}
	return Primary != MAX_int32 ? Primary : Other;
}
TArray<FMove> Moves(const FBattleSimState &S, const FSimUnit &U, int32 Budget, bool Allow)
{
	TArray<FMove> Out;
	Out.Add({U.Position, 0});
	if (!Allow)
	{
		return Out;
	}
	FPathQuery Q;
	Q.Origin = U.Position;
	Q.Team = U.Team;
	Q.MovePoints = Budget;
	const FReachableArea Area = FGridPathfinder::ComputeReachable(S.Grid, Q);
	TArray<FMove> Dest;
	for (const auto &Pair : Area.Nodes)
	{
		if (Area.IsDestination(Pair.Key))
		{
			Dest.Add({Pair.Key, Pair.Value.Cost});
		}
	}
	Dest.Sort([](const FMove &A, const FMove &B)
	          { return A.Tile.Y != B.Tile.Y ? A.Tile.Y < B.Tile.Y : A.Tile.X < B.Tile.X; });
	Out.Append(Dest);
	return Out;
}
void Evaluate(const FBattleSimState &S, const FMonsterBehaviorProfile &P, const FMonsterAIContext &C, FAIVariant &V)
{
	V.Score = 0;
	V.bAttacking = false;
	V.bSafe = !C.DangerTiles.Contains(V.MoveTile);
	for (const FTarget &T : Targets(S))
	{
		const int32 Damage = V.Outcome.GetDamageTo(T.Ref), HP = Expected(C, T);
		if (HP <= 0 || Damage <= 0)
		{
			continue;
		}
		V.bAttacking = true;
		float Multiplier = 1.f;
		if (T.Hero)
		{
			for (const FObjectiveObjectState &O : S.Objects)
			{
				if (Protected(S, O) && FAbilityRules::Distance(T.Pos, O.Position) == 1)
				{
					Multiplier = P.AdjacencyMultiplier;
					break;
				}
			}
		}
		V.Score += FMath::Min(Damage, HP) * (T.Hero ? P.DamageWeight * Multiplier : P.ObjectDamageWeight);
		if (Damage >= HP)
		{
			V.Score += T.Hero ? P.KillWeight : P.ObjectKillWeight;
		}
	}
	for (const FSimUnit &U : S.Units)
	{
		if (U.Team == EUnitTeam::Monster && V.Outcome.GetDamageTo(FBattleTargetRef::Unit(U.UnitId)) > 0)
		{
			V.bSafe = false;
		}
	}
	const int32 D = Distance(S, V.MoveTile, P, C);
	if (D != MAX_int32)
	{
		V.Score -= FMath::Abs(D - P.PreferredDistance) * P.DistanceWeight;
	}
}
TArray<FAIVariant> Attacks(const FBattleSimState &S, int32 Id, const FMove &Move,
                           const TArray<FUnitAbilityState> &Abilities, const FMonsterBehaviorProfile &P,
                           const FMonsterAIContext &C)
{
	TArray<FAIVariant> Out;
	for (int32 I = 0; I < Abilities.Num(); ++I)
	{
		const FUnitAbilityState &A = Abilities[I];
		if (!A.IsReady())
		{
			continue;
		}
		TArray<FIntPoint> Selectable;
		FAbilityRules::GetSelectableTiles(S, Id, A.Ability, Selectable);
		int32 Nearest[5] = {MAX_int32, MAX_int32, MAX_int32, MAX_int32, MAX_int32};
		for (const FIntPoint &Tile : Selectable)
		{
			const int32 Dir = static_cast<int32>(FAbilityRules::GetDirection(Move.Tile, Tile));
			Nearest[Dir] = FMath::Min(Nearest[Dir], FAbilityRules::Distance(Move.Tile, Tile));
		}
		for (const FIntPoint &Tile : Selectable)
		{
			const EGridDirection Dir = FAbilityRules::GetDirection(Move.Tile, Tile);
			if (A.Ability.Targeting.Trajectory == ETrajectory::Projectile && Dir != EGridDirection::None &&
			    FAbilityRules::Distance(Move.Tile, Tile) != Nearest[static_cast<int32>(Dir)])
			{
				continue;
			}
			FAbilityCast Cast;
			if (!FAbilityRules::MakeCast(S, Id, A.Ability, Tile, Cast))
			{
				continue;
			}
			FAIVariant V;
			V.MoveTile = Move.Tile;
			V.PathCost = Move.Cost;
			V.AbilityIndex = I;
			V.SelectedTile = Tile;
			FBattleSimState Simulation = S;
			FAbilityRules::Simulate(Simulation, A.Ability, Cast, V.Outcome, false);
			Evaluate(S, P, C, V);
			if (V.bAttacking)
			{
				Out.Add(MoveTemp(V));
			}
		}
	}
	return Out;
}
} // namespace

FAIVariant FMonsterAI::ChooseVariant(const FBattleSimState &S, int32 MonsterId, int32 MovePoints,
                                     const TArray<FUnitAbilityState> &Abilities, const FMonsterBehaviorProfile &Profile,
                                     bool bAllowMove, const FMonsterAIContext &Context, FRandomStream &Random)
{
	FAIVariant Idle;
	const FSimUnit *Monster = S.FindUnit(MonsterId);
	if (!Monster || !Monster->IsOnField())
	{
		return Idle;
	}
	Idle.MoveTile = Monster->Position;
	Idle.bSafe = !Context.DangerTiles.Contains(Idle.MoveTile);
	if (!S.Units.ContainsByPredicate([](const FSimUnit &U) { return IsHero(U); }))
	{
		return Idle;
	}
	const TArray<FMove> Available = Moves(S, *Monster, MovePoints, bAllowMove);
	TArray<FAIVariant> Variants;
	for (const FMove &Move : Available)
	{
		FBattleSimState Local = S;
		if (Move.Tile != Monster->Position && !Local.MoveUnit(MonsterId, Move.Tile))
		{
			continue;
		}
		Variants.Append(Attacks(Local, MonsterId, Move, Abilities, Profile, Context));
	}
	if (!Variants.IsEmpty())
	{
		const bool Safe = Variants.ContainsByPredicate([](const FAIVariant &V) { return V.bSafe; });
		float MaxScore = -MAX_flt;
		for (const FAIVariant &V : Variants)
		{
			if (!Safe || V.bSafe)
			{
				MaxScore = FMath::Max(MaxScore, V.Score);
			}
		}
		int32 MinCost = MAX_int32;
		for (const FAIVariant &V : Variants)
		{
			if ((!Safe || V.bSafe) && FMath::IsNearlyEqual(V.Score, MaxScore, 1e-4f))
			{
				MinCost = FMath::Min(MinCost, V.PathCost);
			}
		}
		TArray<int32> Best;
		for (int32 I = 0; I < Variants.Num(); ++I)
		{
			const FAIVariant &V = Variants[I];
			if ((!Safe || V.bSafe) && FMath::IsNearlyEqual(V.Score, MaxScore, 1e-4f) && V.PathCost == MinCost)
			{
				Best.Add(I);
			}
		}
		return MoveTemp(Variants[Best.Num() == 1 ? Best[0] : Best[Random.RandRange(0, Best.Num() - 1)]]);
	}
	if (!bAllowMove)
	{
		return Idle;
	}
	// Full reachable search: attack positions can lie beyond the current movement budget.
	TArray<FIntPoint> PrimaryGoals, OtherGoals;
	for (const FMove &Future : Moves(S, *Monster, MAX_int32, true))
	{
		FBattleSimState Local = S;
		if (Future.Tile != Monster->Position && !Local.MoveUnit(MonsterId, Future.Tile))
		{
			continue;
		}
		bool Primary = false, Other = false;
		for (const FAIVariant &V : Attacks(Local, MonsterId, Future, Abilities, Profile, Context))
		{
			for (const FTarget &T : Targets(Local))
			{
				if (Expected(Context, T) <= 0 || V.Outcome.GetDamageTo(T.Ref) <= 0)
				{
					continue;
				}
				if (T.Hero == (Profile.PrimaryTarget == EAIPrimaryTarget::Hero))
				{
					Primary = true;
				}
				else
				{
					Other = true;
				}
			}
		}
		if (Primary)
		{
			PrimaryGoals.Add(Future.Tile);
		}
		if (Other)
		{
			OtherGoals.Add(Future.Tile);
		}
	}
	const TArray<FIntPoint> &Goals = PrimaryGoals.IsEmpty() ? OtherGoals : PrimaryGoals;
	if (Goals.IsEmpty())
	{
		return Idle;
	}
	int32 BestRemaining = MAX_int32, BestDeviation = MAX_int32, BestCost = MAX_int32;
	TArray<int32> Best;
	for (int32 I = 0; I < Available.Num(); ++I)
	{
		const FMove &Move = Available[I];
		FBattleSimState Local = S;
		if (Move.Tile != Monster->Position && !Local.MoveUnit(MonsterId, Move.Tile))
		{
			continue;
		}
		FPathQuery Q;
		Q.Origin = Move.Tile;
		Q.Team = Monster->Team;
		Q.MovePoints = MAX_int32;
		const FReachableArea Area = FGridPathfinder::ComputeReachable(Local.Grid, Q);
		int32 Remaining = MAX_int32;
		for (const FIntPoint &Goal : Goals)
		{
			if (const FPathNode *N = Area.Nodes.Find(Goal))
			{
				Remaining = FMath::Min(Remaining, N->Cost);
			}
		}
		if (Remaining == MAX_int32)
		{
			continue;
		}
		const int32 D = Distance(Local, Move.Tile, Profile, Context),
		            Deviation = D == MAX_int32 ? MAX_int32 : FMath::Abs(D - Profile.PreferredDistance);
		if (Remaining < BestRemaining ||
		    (Remaining == BestRemaining &&
		     (Deviation < BestDeviation || (Deviation == BestDeviation && Move.Cost < BestCost))))
		{
			Best.Reset();
			BestRemaining = Remaining;
			BestDeviation = Deviation;
			BestCost = Move.Cost;
		}
		if (Remaining == BestRemaining && Deviation == BestDeviation && Move.Cost == BestCost)
		{
			Best.Add(I);
		}
	}
	if (!Best.IsEmpty())
	{
		const FMove &Move = Available[Best.Num() == 1 ? Best[0] : Best[Random.RandRange(0, Best.Num() - 1)]];
		Idle.MoveTile = Move.Tile;
		Idle.PathCost = Move.Cost;
		Idle.bSafe = !Context.DangerTiles.Contains(Move.Tile);
	}
	return Idle;
}
void FMonsterAI::RegisterChoice(const FBattleSimState &S, const FAIVariant &Variant, FMonsterAIContext &Context)
{
	if (!Variant.bAttacking)
	{
		return;
	}
	for (const FIntPoint &Tile : Variant.Outcome.Cast.Area.GetAllTiles())
	{
		Context.DangerTiles.Add(Tile);
	}
	for (const FTarget &T : Targets(S))
	{
		const int32 Damage = Variant.Outcome.GetDamageTo(T.Ref);
		if (Damage > 0)
		{
			Context.ExpectedHealth.Add(T.Ref, FMath::Max(0, Expected(Context, T) - Damage));
		}
	}
}
FMonsterAIContext FMonsterAI::MakeContext(const FBattleSimState &S)
{
	FMonsterAIContext C;
	for (const FTarget &T : Targets(S))
	{
		C.ExpectedHealth.Add(T.Ref, T.HP);
	}
	return C;
}
