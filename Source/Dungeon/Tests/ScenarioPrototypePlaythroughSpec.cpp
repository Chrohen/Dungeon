#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/MoveAction.h"
#include "Battle/UseAbilityAction.h"
#include "Battle/InteractAction.h"
#include "Battle/EvacuateAction.h"
#include "Data/AbilityDefinition.h"
#include "Data/BattlefieldConfig.h"
#include "Data/BattleRulesConfig.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridPathfinder.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

namespace PrototypePlay
{
enum class ECommand { Hold, Ability, Interact, Evacuate };
struct FPlan
{
	FIntPoint Move, Target;
	ECommand Command = ECommand::Hold;
	int32 ObjectId = INDEX_NONE;
	double Score = -1.e30;
};

FString Point(FIntPoint P) { return FString::Printf(TEXT("(%d,%d)"), P.X, P.Y); }
FString ResultName(EBattleResult Result) { return StaticEnum<EBattleResult>()->GetNameStringByValue(int64(Result)); }

// No RNG is used by the player policy. Ties retain X/Y/command enumeration order.
class FRun
{
public:
	FRun(FAutomationTestBase& InTest, int32 InSeed, bool InSplit, bool InCache, const FString& InMode)
		: Test(InTest), Seed(InSeed), bSplit(InSplit), bVisitCache(InCache), Mode(InMode) {}
	FString Execute()
	{
		World.Create(); Battle = World.GetBattle(); Battle->ConfigureAutoSave(FString(), false);
		UFloorDefinition* Asset = LoadObject<UFloorDefinition>(nullptr, TEXT("/Game/Data/Scenarios/DA_Floor_Passage.DA_Floor_Passage"));
		if (!Test.TestNotNull(TEXT("control asset"), Asset)) { return FString(); }
		TStrongObjectPtr<UFloorDefinition> Floor(DuplicateObject<UFloorDefinition>(Asset, GetTransientPackage()));
		Floor->Battlefield = DuplicateObject<UBattlefieldConfig>(Asset->Battlefield, Floor.Get());
		Floor->Battlefield->Rules = DuplicateObject<UBattleRulesConfig>(Asset->Battlefield->Rules, Floor.Get());
		Floor->Battlefield->RandomSeed = Seed;
		// Only presentation pauses are removed; positions, stats, AI and schedule are preserved.
		Floor->Battlefield->Rules->MonsterActionDelay = 0.f;
		Audit(*Floor);
		Id = FString::Printf(TEXT("%d-%s-%s-%s"), Seed, bSplit ? TEXT("split") : TEXT("concentrated"), bVisitCache ? TEXT("cache") : TEXT("no-cache"), *Mode);
		Lines.Add(TEXT("# ") + Id);
		Lines.Add(TEXT("Commands use UBattleSubsystem::TryExecute. No direct HP/position edits, injected enemies, objective mutations or reward commits. MonsterActionDelay=0 only."));
		TStrongObjectPtr<UBattleEventRecorder> Events(NewObject<UBattleEventRecorder>());
		Events->Subscribe(*Battle);
		Events->PhaseHook = [this](EBattlePhase Phase)
		{
			if (Phase == EBattlePhase::Preparation || Phase == EBattlePhase::WaveSpawn || Phase == EBattlePhase::Finished)
			{
				Log(TEXT("PHASE ") + StaticEnum<EBattlePhase>()->GetNameStringByValue(int64(Phase)));
			}
		};
		FString Error;
		if (!Test.TestTrue(TEXT("StartFloor: ") + Error, Battle->StartFloor(Floor.Get(), World.GetGrid(), Error))) { return FString(); }
		Test.TestEqual(TEXT("recorded RNG initial seed"), Battle->GetRandom().GetInitialSeed(), Seed);
		AuditLive();
		Log(TEXT("START"));
		while (!Battle->IsBattleOver() && Battle->GetTurnNumber() <= 30)
		{
			Test.TestTrue(TEXT("stable player turn"), Battle->IsPlayerTurn());
			for (int32 Index = 0; Index < Battle->GetHeroes().Num() && !Battle->IsBattleOver(); ++Index)
			{
				AHeroUnit* Hero = Battle->GetHeroes()[Index];
				for (int32 Pass = 0; Pass < 2 && Hero->IsOnField() && !Battle->IsBattleOver(); ++Pass)
				{
					if (!Hero->CanMove() && !Hero->CanAct()) { break; }
					const FPlan Plan = Choose(*Hero, Index);
					if (Plan.Command == ECommand::Hold && Plan.Move == Hero->GridPosition) { break; }
					Apply(*Hero, Plan);
				}
			}
			if (!Battle->IsBattleOver())
			{
				Log(TEXT("END TURN (resolve announced intents, progress, scheduled spawns)"));
				Battle->EndPlayerTurn(); Log(TEXT("NEXT TURN"));
			}
		}
		Events->PhaseHook = nullptr;
		Log(TEXT("FINAL"));
		const FFloorResult* Result = Battle->GetFloorResult();
		const int32 HP = Battle->FindObjectById(2)->Health;
		int32 Survivors = 0, Fallen = 0;
		for (const AHeroUnit* Hero : Battle->GetHeroes()) { Hero->IsAlive() ? ++Survivors : ++Fallen; }
		const FString Outcome = ResultName(Battle->GetResult());
		Lines.Add(FString::Printf(TEXT("SUMMARY\t%s\t%s\tround=%d\tmechanism=%d\tcache=%d\tsurvivors=%d\tfallen=%d\tXP-sixths=%lld"),
			*Id, *Outcome, Battle->GetTurnNumber(), HP, Battle->GetCacheState().bOpened, Survivors, Fallen, Battle->GetFloorExperienceSixths()));
		if (Result != nullptr)
		{
			Lines.Add(FString::Printf(TEXT("REWARD FACTS mainEligible=%d mainGold=%d cacheRetained=%d; unallocatedXP-sixths=%lld; no expedition commit/travel performed"),
				Result->IsMainRewardEligible(), Result->GetMainRewardGold(), Result->IsCacheRetained(), Result->GetExperienceSixths()));
			Test.TestEqual(TEXT("cache eligibility follows survival and opened flag"), Result->IsCacheRetained(), Battle->GetCacheState().bOpened && Battle->GetResult() != EBattleResult::Defeat);
		}
		const FString Folder = FPaths::ProjectSavedDir() / TEXT("Playtests/ScenarioPrototype");
		IFileManager::Get().MakeDirectory(*Folder, true);
		Test.TestTrue(TEXT("write complete action journal"), FFileHelper::SaveStringArrayToFile(Lines, *(Folder / (Id + TEXT(".txt"))), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
		Test.TestNotNull(TEXT("run reaches a real floor result within 30 rounds"), Result);
		if (!bVisitCache) { Test.TestFalse(TEXT("cache deliberately left unopened"), Battle->GetCacheState().bOpened); }
		if (Mode == TEXT("retreat")) { Test.TestEqual(TEXT("entrance retreat"), Battle->GetResult(), EBattleResult::Retreat); }
		if (Mode == TEXT("destruction"))
		{
			Test.TestTrue(TEXT("mechanism destroyed"), Battle->FindObjectById(2)->bDestroyed);
			Test.TestEqual(TEXT("failed objective"), Battle->GetScenario().State, EObjectiveState::Failed);
			Test.TestFalse(TEXT("forward exit closed"), Battle->GetScenario().bForwardExitOpen);
		}
		return FString::Printf(TEXT("%s\t%d\t%s\t%d\t%d\t%d\t%d\t%d\t%lld\t%d\t%d"), *Id, Seed, *Outcome, Battle->GetTurnNumber(), HP,
			Battle->GetCacheState().bOpened, Survivors, Fallen, Battle->GetFloorExperienceSixths(), Battle->GetCurrentWave(), Battle->GetPendingSpawns().Num());
	}

private:
	void Audit(const UFloorDefinition& Floor)
	{
		Test.TestEqual(TEXT("ScenarioPrototype profile"), Floor.Profile, EDungeonDataProfile::ScenarioPrototype);
		Test.TestEqual(TEXT("seals"), Floor.Scenario->SealIds.Num(), 2);
		Test.TestEqual(TEXT("mechanism reference"), Floor.Scenario->ProtectedObjectId, 2);
		const FIntPoint Positions[] = {{3,2}, {5,5}, {4,4}};
		for (int32 I = 0; I < 3; ++I) { Test.TestEqual(TEXT("object position"), Floor.Objects[I].Position, Positions[I]); }
		Test.TestEqual(TEXT("mechanism HP"), Floor.Objects[2].MaxHealth, 6);
		Test.TestTrue(TEXT("forced cache"), Floor.CacheConfig.bForcePlacement);
		Test.TestEqual(TEXT("cache tile"), Floor.CacheConfig.ForcedPosition, FIntPoint(6,2));
		Test.TestTrue(TEXT("entrance"), Floor.EntranceTiles == TArray<FIntPoint>{{1,1},{1,2}});
		Test.TestTrue(TEXT("exit"), Floor.ExitTiles == TArray<FIntPoint>{{6,6},{6,7}});
		Test.TestEqual(TEXT("three waves"), Floor.Waves.Num(), 3);
		Test.TestEqual(TEXT("generated cache is not an explicit fourth object"), Floor.Objects.Num(), 3);
		const int32 Rounds[] = {0,2,4}; const int32 Counts[] = {3,2,2};
		for (int32 I = 0; I < 3; ++I)
		{
			Test.TestEqual(TEXT("scheduled round"), Floor.Waves[I].SpawnRound, Rounds[I]);
			Test.TestEqual(TEXT("wave size"), Floor.Waves[I].Monsters.Num(), Counts[I]);
		}
		Test.TestTrue(TEXT("first wave mage"), Floor.Waves[0].Monsters.Last().Monster->GetName().Contains(TEXT("Mage")));
		Test.TestTrue(TEXT("third wave mage"), Floor.Waves[2].Monsters.Last().Monster->GetName().Contains(TEXT("Mage")));
		const TCHAR* Kinds[] = {TEXT("Minion"), TEXT("Warrior"), TEXT("Mage"), TEXT("Minion"), TEXT("Mage"), TEXT("Warrior"), TEXT("Mage")};
		int32 Index = 0;
		for (const FWaveDefinition& Wave : Floor.Waves)
		{
			for (const FWaveMonsterDefinition& Entry : Wave.Monsters) { Test.TestTrue(TEXT("ordered wave composition"), Entry.Monster->GetName().Contains(Kinds[Index++])); }
		}
	}
	void AuditLive()
	{
		Test.TestEqual(TEXT("four runtime objects after forced generation"), Battle->GetObjects().Num(), 4);
		Test.TestTrue(TEXT("forced cache exists"), Battle->GetCacheState().bExists);
		Test.TestEqual(TEXT("generated cache position"), Battle->GetCacheState().Position, FIntPoint(6,2));
		const int32 HP[] = {6,4,3}; const int32 CD[] = {0,1,1};
		const FIntPoint Starts[] = {{1,2},{2,1},{3,1}};
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const AHeroUnit* Hero = Battle->GetHeroes()[Index];
			Test.TestEqual(TEXT("hero health"), Hero->GetMaxHealth(), HP[Index]);
			Test.TestEqual(TEXT("hero movement"), Hero->GetMovePoints(), 5);
			Test.TestEqual(TEXT("hero starts"), Hero->GridPosition, Starts[Index]);
			const FResolvedAbility& Ability = Hero->GetAbilities()[0].Ability;
			Test.TestEqual(TEXT("S2 cooldown"), Ability.Cooldown, CD[Index]);
			Test.TestTrue(TEXT("isolated S2 variant"), Ability.Definition->GetName().EndsWith(TEXT("_S2")));
			if (Index == 0) { Test.TestEqual(TEXT("S2 shield damage"), Ability.Effects[0].Amount, 2); Test.TestEqual(TEXT("shield push"), Ability.Effects[1].PushDistance, 1); }
			if (Index == 1) { Test.TestEqual(TEXT("S2 lunge range"), Ability.Targeting.MaxRange, 3); Test.TestEqual(TEXT("lunge damage"), Ability.Effects[1].Amount, 1); }
			if (Index == 2)
			{
				Test.TestEqual(TEXT("fireball center"), Ability.Effects[0].Amount, 2); Test.TestEqual(TEXT("fireball edge"), Ability.Effects[1].Amount, 1);
				Test.TestEqual(TEXT("fireball range"), Ability.Targeting.MaxRange, 8);
				Test.TestEqual(TEXT("fireball radius"), Ability.Area.Size, 1);
				Test.TestEqual(TEXT("fireball object filter"), Ability.Effects[0].Filter, ETargetFilter::UnitsAndDestructibleObjects);
			}
			Lines.Add(FString::Printf(TEXT("CONFIG U%d %s HP%d MP%d ability=%s range=%d..%d cooldown=%d"), Hero->UnitId,
				*Hero->Definition->GetName(), Hero->GetMaxHealth(), Hero->GetMovePoints(), *Ability.Definition->GetName(), Ability.Targeting.MinRange, Ability.Targeting.MaxRange, Ability.Cooldown));
		}
		Test.TestEqual(TEXT("first wave contains all three monsters"), Battle->GetLivingMonsters().Num(), 3);
		for (const AMonsterUnit* Monster : Battle->GetLivingMonsters())
		{
			const FResolvedAbility& Ability = Monster->GetAbilities()[0].Ability;
			Test.TestEqual(TEXT("monster damages objects"), Ability.Effects[0].Filter, ETargetFilter::UnitsAndDestructibleObjects);
			Lines.Add(FString::Printf(TEXT("CONFIG U%d %s HP%d MP%d XP%d damage=%d range=%d..%d profile=%d"), Monster->UnitId,
				*Monster->Definition->GetName(), Monster->GetMaxHealth(), Monster->GetMovePoints(), Monster->GetExperienceReward(),
				Ability.Effects[0].Amount, Ability.Targeting.MinRange, Ability.Targeting.MaxRange, int32(Monster->GetBehaviorProfile().PrimaryTarget)));
		}
	}
	void Log(const FString& Action)
	{
		FString State = FString::Printf(TEXT("R%d | %s | wave=%d/%d pending=%d | mech=%d/6 task=%d progress=%d/2 exit=%d cache=%d direction=%d | "),
			Battle->GetTurnNumber(), *Action, Battle->GetCurrentWave(), Battle->GetTotalWaves(), Battle->GetPendingSpawns().Num(),
			Battle->FindObjectById(2)->Health, int32(Battle->GetScenario().State), Battle->GetScenario().TimerProgress,
			Battle->GetScenario().bForwardExitOpen, Battle->GetCacheState().bOpened, int32(Battle->GetEvacuationState().Direction));
		for (const ADungeonUnit* Unit : Battle->GetUnits())
		{
			State += FString::Printf(TEXT("U%d %s %s HP%d/%d presence=%d moved=%d acted=%d CD=%d; "), Unit->UnitId,
				*Unit->Definition->GetName(), *Point(Unit->GridPosition), Unit->GetHealth(), Unit->GetMaxHealth(), int32(Unit->Presence),
				Unit->TurnState.bHasMoved, Unit->TurnState.bHasActed, Unit->GetAbilities().IsEmpty() ? -1 : Unit->GetAbilities()[0].RemainingCooldown);
		}
		for (const FIntentView& View : Battle->GetIntentViews())
		{
			State += FString::Printf(TEXT("INTENT U%d order%d target%s; "), View.Cast.SourceId, View.Order, *Point(View.Cast.TargetPoint));
		}
		for (const FPendingSpawn& Spawn : Battle->GetPendingSpawns())
		{
			State += FString::Printf(TEXT("SPAWN #%d %s assigned=%d tile%s deferred=%d; "), Spawn.SpawnId, *Spawn.Monster->GetName(),
				Spawn.bHasAssignedTile, *Point(Spawn.AssignedTile), Spawn.bHasLastBlockedTile);
		}
		Lines.Add(State);
	}
	bool Retreating() const { return Mode == TEXT("retreat") || Battle->GetScenario().State == EObjectiveState::Failed; }
	int32 CacheId() const { return Battle->GetCacheState().ObjectId; }
	TArray<FIntPoint> Goals(int32 HeroIndex) const
	{
		if (Retreating()) { return Battle->GetEvacuationState().EntranceTiles; }
		if (Battle->GetScenario().bForwardExitOpen && !(bVisitCache && !Battle->GetCacheState().bOpened && (!bSplit || HeroIndex == 2))) { return Battle->GetEvacuationState().ExitTiles; }
		FIntPoint Target;
		bool bObject = true;
		if (Mode == TEXT("destruction")) { Target = HeroIndex == 2 ? FIntPoint(4,2) : FIntPoint(3 + HeroIndex, 3); bObject = false; }
		else
		{
			const bool First = Battle->FindObjectById(0)->bActivated, Second = Battle->FindObjectById(1)->bActivated;
			if (!bSplit)
			{
				Target = !First ? FIntPoint(3,2) : bVisitCache && !Battle->GetCacheState().bOpened ? FIntPoint(6,2) : !Second ? FIntPoint(5,5) : FIntPoint(4,4);
			}
			else
			{
				Target = HeroIndex == 0 && !First ? FIntPoint(3,2) : HeroIndex == 1 && !Second ? FIntPoint(5,5)
					: HeroIndex == 2 && bVisitCache && !Battle->GetCacheState().bOpened ? FIntPoint(6,2) : FIntPoint(4,4);
			}
		}
		TArray<FIntPoint> Out;
		if (bObject) { World.GetGrid()->GetModel().GetNeighbors4(Target, Out); }
		else { Out.Add(Target); }
		Out.RemoveAll([this](FIntPoint Tile) { return !World.GetGrid()->GetModel().IsPassable(Tile); });
		return Out;
	}
	double Value(const FBattleSimState& Before, const FBattleSimState& After, int32 HeroId, const TArray<FIntPoint>& Goal) const
	{
		double Score = 0;
		for (const FSimUnit& Previous : Before.Units)
		{
			const FSimUnit* Unit = After.FindUnit(Previous.UnitId); if (Unit == nullptr) { continue; }
			if (Unit->Team == EUnitTeam::Monster)
			{
				Score += (Previous.Health - Unit->Health) * 12.0;
				if (Previous.bAlive && !Unit->bAlive) { Score += 20; }
			}
			else
			{
				Score -= (Previous.Health - Unit->Health) * 26.0;
				if (Previous.bAlive && !Unit->bAlive) { Score -= 800; }
				if (Previous.Presence == EHeroBattlePresence::OnField && Unit->Presence == EHeroBattlePresence::Evacuated) { Score += 2000; }
			}
		}
		const FObjectiveObjectState* Object = After.FindObject(2);
		const FObjectiveObjectState* PreviousObject = Before.FindObject(2);
		Score += ((PreviousObject ? PreviousObject->Health : 0) - (Object ? Object->Health : 0)) * (Mode == TEXT("destruction") && !Retreating() ? 80.0 : -70.0);
		if (Mode != TEXT("destruction") && (Object == nullptr || Object->bDestroyed) && PreviousObject != nullptr && !PreviousObject->bDestroyed) { Score -= 1000; }
		const FSimUnit* Hero = After.FindUnit(HeroId);
		if (Hero != nullptr && Hero->IsOnField())
		{
			int32 Distance = 20;
			for (FIntPoint Tile : Goal) { Distance = FMath::Min(Distance, FAbilityRules::Distance(Hero->Position, Tile)); }
			Score -= Distance * 4.0;
			if (!bSplit && Mode == TEXT("normal") && !Retreating() && !Battle->GetScenario().bForwardExitOpen)
			{
				for (const FSimUnit& Other : After.Units)
				{
					if (Other.Team == EUnitTeam::Hero && Other.IsOnField()) { Score -= FMath::Max(0, FAbilityRules::Distance(Hero->Position, Other.Position) - 3) * 1.5; }
				}
			}
		}
		return Score;
	}
	void ResolveForecast(FBattleSimState& Sim) const
	{
		for (const FIntentView& View : Battle->GetIntentViews())
		{
			const FSimUnit* Source = Sim.FindUnit(View.Cast.SourceId);
			if (Source == nullptr || !Source->IsOnField() || !Source->Abilities.IsValidIndex(Source->Intent.AbilityIndex)) { continue; }
			const FResolvedAbility Ability = Source->Abilities[Source->Intent.AbilityIndex].Ability;
			FAbilityCast Cast;
			if (FAbilityRules::MakeIntentCast(Sim, Source->UnitId, Ability, Source->Intent, Cast))
			{
				FAbilityOutcome Outcome; FAbilityRules::Simulate(Sim, Ability, Cast, Outcome, false);
			}
		}
	}
	FPlan Choose(AHeroUnit& Hero, int32 HeroIndex) const
	{
		const FBattleSimState Before = Battle->MakeSimState();
		const TArray<FIntPoint> Goal = Goals(HeroIndex);
		TArray<FIntPoint> Moves{Hero.GridPosition};
		if (Hero.CanMove())
		{
			FPathQuery Query; Query.Origin = Hero.GridPosition; Query.MovePoints = Hero.GetMovePoints(); Query.Team = EUnitTeam::Hero;
			Moves.Append(FGridPathfinder::ComputeReachable(Before.Grid, Query).GetDestinations());
		}
		Moves.Sort([](FIntPoint A, FIntPoint B) { return A.X == B.X ? A.Y < B.Y : A.X < B.X; });
		FPlan Best;
		auto Consider = [&](FBattleSimState Sim, FPlan Plan, double Bonus)
		{
			const FBattleSimState Immediate = Sim;
			if (!bSplit && Mode == TEXT("normal") && !Retreating() && !Battle->GetScenario().bForwardExitOpen)
			{
				const FSimUnit* Current = Sim.FindUnit(Hero.UnitId);
				for (const FSimUnit& Other : Sim.Units)
				{
					if (Other.Team == EUnitTeam::Hero && Other.IsOnField() && FAbilityRules::Distance(Current->Position, Other.Position) > 3) { return; }
				}
			}
			ResolveForecast(Sim);
			Plan.Score = Value(Before, Sim, Hero.UnitId, Goal) + Bonus;
			// Damage and kills now also remove pressure from later unannounced rounds.
			for (const FSimUnit& Unit : Before.Units)
			{
				if (Unit.Team == EUnitTeam::Monster) { Plan.Score += (Unit.Health - Immediate.FindUnit(Unit.UnitId)->Health) * 8.0; }
			}
			if (Plan.Move != Hero.GridPosition) { Plan.Score -= .1; }
			if (Plan.Command == ECommand::Ability) { Plan.Score -= .2; }
			if (Plan.Score > Best.Score + .0001) { Best = Plan; }
		};
		for (FIntPoint Move : Moves)
		{
			FBattleSimState Moved = Before;
			if (Move != Hero.GridPosition && !Moved.MoveUnit(Hero.UnitId, Move)) { continue; }
			FPlan Plan; Plan.Move = Move;
			Consider(Moved, Plan, 0);
			if (!Hero.CanAct()) { continue; }
			if ((Retreating() || Battle->GetScenario().bForwardExitOpen) && Goal.Contains(Move))
			{
				FBattleSimState Evacuated = Moved;
				Evacuated.Grid.RemoveUnit(Move); Evacuated.FindUnit(Hero.UnitId)->Presence = EHeroBattlePresence::Evacuated;
				Plan.Command = ECommand::Evacuate; Consider(Evacuated, Plan, 0); Plan.Command = ECommand::Hold;
			}
			if (Mode == TEXT("normal") && !Retreating())
			{
				for (const FObjectiveObjectState& Object : Battle->GetObjects())
				{
					if (FAbilityRules::Distance(Move, Object.Position) != 1 || Object.bDestroyed || Object.bActivated || Object.bOpened) { continue; }
					if (Object.Type != EObjectiveObjectType::Seal && !(bVisitCache && Object.ObjectId == CacheId())) { continue; }
					if (bSplit && ((Object.ObjectId == 0 && HeroIndex != 0) || (Object.ObjectId == 1 && HeroIndex != 1) || (Object.ObjectId == CacheId() && HeroIndex != 2))) { continue; }
					// Concentrated policy visits first seal -> cache (optional) -> second seal together.
					if (!bSplit && !Goal.Contains(Move)) { continue; }
					Plan.Command = ECommand::Interact; Plan.ObjectId = Object.ObjectId; Consider(Moved, Plan, 42.0); Plan.Command = ECommand::Hold;
				}
			}
			if (Hero.GetAbilities().IsEmpty() || !Hero.GetAbilities()[0].IsReady()) { continue; }
			const FResolvedAbility& Ability = Hero.GetAbilities()[0].Ability;
			TArray<FIntPoint> Targets;
			FAbilityRules::GetSelectableTiles(Moved, Hero.UnitId, Ability, Targets);
			Targets.Sort([](FIntPoint A, FIntPoint B) { return A.X == B.X ? A.Y < B.Y : A.X < B.X; });
			for (FIntPoint Target : Targets)
			{
				FAbilityCast Cast; if (!FAbilityRules::MakeCast(Moved, Hero.UnitId, Ability, Target, Cast)) { continue; }
				FBattleSimState Sim = Moved; FAbilityOutcome Outcome; FAbilityRules::Simulate(Sim, Ability, Cast, Outcome, false);
				Plan.Command = ECommand::Ability; Plan.Target = Target; Consider(Sim, Plan, 0);
			}
		}
		return Best;
	}
	void Apply(AHeroUnit& Hero, const FPlan& Plan)
	{
		if (Plan.Move != Hero.GridPosition)
		{
			const FIntPoint From = Hero.GridPosition;
			UMoveAction* Move = NewObject<UMoveAction>(); Move->Unit = &Hero; Move->Target = Plan.Move;
			Test.TestEqual(TEXT("legal move"), Battle->TryExecute(Move), EBattleActionResult::Success);
			Log(FString::Printf(TEXT("U%d MOVE %s -> %s"), Hero.UnitId, *Point(From), *Point(Plan.Move)));
		}
		if (!Hero.IsOnField() || Battle->IsBattleOver()) { return; }
		EBattleActionResult Result = EBattleActionResult::Success;
		FString Action;
		if (Plan.Command == ECommand::Ability)
		{
			UUseAbilityAction* Use = NewObject<UUseAbilityAction>(); Use->Unit = &Hero; Use->AbilityIndex = 0; Use->SelectedTile = Plan.Target;
			FAbilityOutcome Preview; Battle->PreviewAbility(&Hero, 0, Plan.Target, Preview);
			Action = FString::Printf(TEXT("U%d CAST %s at %s predicted-mechanism-loss=%d predicted-task-failure=%d"), Hero.UnitId,
				*Hero.GetAbilities()[0].Ability.Definition->GetName(), *Point(Plan.Target), Preview.GetDamageTo(FBattleTargetRef::Object(2)), Preview.WillFailObjective());
			Result = Battle->TryExecute(Use);
		}
		else if (Plan.Command == ECommand::Interact)
		{
			UInteractAction* Use = NewObject<UInteractAction>(); Use->Unit = &Hero; Use->ObjectId = Plan.ObjectId;
			Action = FString::Printf(TEXT("U%d INTERACT object%d at %s"), Hero.UnitId, Plan.ObjectId, *Point(Battle->FindObjectById(Plan.ObjectId)->Position));
			Result = Battle->TryExecute(Use);
		}
		else if (Plan.Command == ECommand::Evacuate)
		{
			UEvacuateAction* Use = NewObject<UEvacuateAction>(); Use->Unit = &Hero;
			Use->Direction = Retreating() ? EEvacuationDirection::Entrance : EEvacuationDirection::Forward;
			Use->bConfirmDirection = Battle->GetEvacuationState().Direction == EEvacuationDirection::None;
			if (Use->bConfirmDirection)
			{
				Battle->BuildEvacuationConfirmation(&Hero, Use->Direction, Use->Confirmation);
				Log(FString::Printf(TEXT("CONFIRM direction=%d remaining=%d main-reward-eligible=%d"), int32(Use->Direction), Use->Confirmation.RemainingHeroIds.Num(), Use->Confirmation.bRetainsMainReward));
			}
			Action = FString::Printf(TEXT("U%d EVACUATE %s direction=%d"), Hero.UnitId, *Point(Hero.GridPosition), int32(Use->Direction));
			Result = Battle->TryExecute(Use);
		}
		if (!Action.IsEmpty()) { Test.TestEqual(TEXT("legal player command"), Result, EBattleActionResult::Success); Log(Action); }
	}
	FAutomationTestBase& Test;
	int32 Seed;
	bool bSplit, bVisitCache;
	FString Mode, Id;
	FBattleTestWorld World;
	UBattleSubsystem* Battle = nullptr;
	TArray<FString> Lines;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FScenarioPrototypePlaythroughs, "Dungeon.Playtests.ScenarioPrototype", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FScenarioPrototypePlaythroughs::RunTest(const FString& Parameters)
{
	TArray<FString> Summary{TEXT("run\tseed\tresult\tround\tmechanismHP\tcacheOpened\tsurvivors\tfallen\tXP-sixths\twaves\tqueue")};
	for (int32 Seed : {6101, 6102})
	{
		for (bool Split : {false, true})
		{
			for (bool Cache : {false, true}) { Summary.Add(PrototypePlay::FRun(*this, Seed, Split, Cache, TEXT("normal")).Execute()); }
		}
	}
	Summary.Add(PrototypePlay::FRun(*this, 6101, false, false, TEXT("retreat")).Execute());
	Summary.Add(PrototypePlay::FRun(*this, 6101, false, false, TEXT("destruction")).Execute());
	return FFileHelper::SaveStringArrayToFile(Summary, *(FPaths::ProjectSavedDir() / TEXT("Playtests/ScenarioPrototype/summary.tsv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
#endif
