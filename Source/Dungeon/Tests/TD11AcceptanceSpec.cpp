#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AI/MonsterAI.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Tests/SaveTestHelpers.h"
#include "Battle/BattleSubsystem.h"
#include "Data/BattlefieldConfig.h"
#include "Data/FloorDefinition.h"
#include "Grid/DungeonGridActor.h"
#include "Kismet/GameplayStatics.h"
#include "Save/DungeonSaveGame.h"
#include "Units/HeroUnit.h"

// TD section 11 gives these scores before the distance penalty. Keep the
// expected numbers literal so changes to the shipped profiles cannot mask drift.
BEGIN_DEFINE_SPEC(FTD11AIScoresSpec, "Dungeon.Acceptance.TD11.AIScores",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FTD11AIScoresSpec)

void FTD11AIScoresSpec::Define()
{
	struct FScoreCase
	{
		const TCHAR* Name;
		bool bObject;
		bool bLethal;
		FIntPoint ObjectPosition;
		bool bProtectionActive;
		float MinionScore;
		float MageScore;
	};
	const FScoreCase Cases[] = {
		{TEXT("hero damage"), false, false, {6, 4}, true, 10.f, 6.f},
		{TEXT("hero adjacent damage"), false, false, {5, 3}, true, 15.f, 9.f},
		{TEXT("hero adjacent kill"), false, true, {5, 3}, true, 45.f, 33.f},
		{TEXT("object damage"), true, false, {4, 3}, true, 4.f, 12.f},
		{TEXT("object destruction"), true, true, {4, 3}, true, 12.f, 36.f},
		{TEXT("diagonal has no adjacency bonus"), false, false, {5, 4}, true, 10.f, 6.f},
		{TEXT("completed protection has no adjacency bonus"), false, false, {5, 3}, false, 10.f, 6.f}
	};
	for (bool bMage : {false, true})
	{
		for (const FScoreCase& Case : Cases)
		{
			It(FString(bMage ? TEXT("Mage ") : TEXT("Minion ")) + Case.Name, [this, bMage, Case]()
			{
				FAbilityTestBed Bed;
				Bed.Init();
				if (!TestTrue(TEXT("monster placed"), Bed.AddUnit(1, EUnitTeam::Monster, {3, 3}, 3))
					|| !TestTrue(TEXT("hero placed"), Bed.AddUnit(10, EUnitTeam::Hero,
						Case.bObject ? FIntPoint(0, 0) : FIntPoint(4, 3), Case.bLethal ? 1 : 10))) { return; }
				FObjectiveObjectState Object;
				Object.ObjectId = 20;
				Object.Type = EObjectiveObjectType::Source;
				Object.Position = Case.ObjectPosition;
				Object.Health = Object.MaxHealth = Case.bLethal ? 1 : 10;
				Object.bDamageable = Case.bProtectionActive;
				Bed.State.Objects.Add(Object);
				FGridObjectOccupant Occupant;
				Occupant.ObjectId = Object.ObjectId;
				if (!TestTrue(TEXT("protected object placed"), Bed.State.Grid.PlaceObject(Occupant, Object.Position))) { return; }
				Bed.State.Scenario.Type = EScenarioType::ProtectSource;
				Bed.State.Scenario.ProtectedObjectId = Object.ObjectId;
				Bed.State.Scenario.State = Case.bProtectionActive ? EObjectiveState::Active : EObjectiveState::Completed;
				FUnitAbilityState Ability;
				Ability.Ability = AbilityTest::MakeTargeting(ETargetingShape::Diamond, 1, 1);
				Ability.Ability.Area.Type = EAreaType::Tile;
				Ability.Ability.Effects = {AbilityTest::MakeDamage(1, EAreaPart::All,
					Case.bObject ? ETargetFilter::UnitsAndDestructibleObjects : ETargetFilter::Enemies)};
				FMonsterBehaviorProfile Profile = bMage ? FMonsterBehaviorProfile::Destroyer() : FMonsterBehaviorProfile();
				Profile.DistanceWeight = 0.f;
				FRandomStream Random(11);
				const FAIVariant Choice = FMonsterAI::ChooseVariant(Bed.State, 1, 0, {Ability}, Profile, false,
					FMonsterAI::MakeContext(Bed.State), Random);
				TestTrue(TEXT("attacking choice"), Choice.bAttacking);
				TestEqual(TEXT("intended target"), Choice.SelectedTile, Case.bObject ? Object.Position : FIntPoint(4, 3));
				TestEqual(TEXT("TD11 score before distance penalty"), Choice.Score, bMage ? Case.MageScore : Case.MinionScore);
			});
		}
	}
}

BEGIN_DEFINE_SPEC(FTD11ProfilesSpec, "Dungeon.Acceptance.TD11.Profiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FTD11ProfilesSpec)

void FTD11ProfilesSpec::Define()
{
	for (EDungeonDataProfile Profile : {EDungeonDataProfile::LegacyClearance,
		EDungeonDataProfile::ScenarioPrototype, EDungeonDataProfile::TargetProgression})
	{
		const FString Name = Profile == EDungeonDataProfile::LegacyClearance ? TEXT("LegacyClearance")
			: Profile == EDungeonDataProfile::ScenarioPrototype ? TEXT("ScenarioPrototype") : TEXT("TargetProgression");
		It(Name + TEXT(" authored entry save restore and Finished stop"), [this, Profile]()
		{
			FBattleTestWorld World;
			World.Create();
			UBattleSubsystem* Battle = World.GetBattle();
			Battle->ConfigureAutoSave(FString(), false);
			FString Error;
			if (Profile == EDungeonDataProfile::LegacyClearance)
			{
				auto* Config = LoadObject<UBattlefieldConfig>(nullptr, TEXT("/Game/Data/DA_Battlefield_Default.DA_Battlefield_Default"));
				if (!TestNotNull(TEXT("authored legacy battlefield"), Config)) { return; }
				World.GetGrid()->BuildFromConfig(Config);
				Battle->StartBattle(Config, World.GetGrid());
			}
			else
			{
				const TCHAR* Path = Profile == EDungeonDataProfile::ScenarioPrototype
					? TEXT("/Game/Data/Scenarios/DA_Floor_Passage.DA_Floor_Passage")
					: TEXT("/Game/Data/TargetProgression/DA_Floor_1_Target.DA_Floor_1_Target");
				auto* Floor = LoadObject<UFloorDefinition>(nullptr, Path);
				if (!TestNotNull(TEXT("authored scenario floor"), Floor)) { return; }
				TestEqual(TEXT("authored profile"), Floor->Profile, Profile);
				World.GetGrid()->BuildFromConfig(Floor->Battlefield);
				if (!TestTrue(TEXT("start authored floor"), Battle->StartFloor(Floor, World.GetGrid(), Error))) { AddError(Error); return; }
				if (Battle->GetCurrentPhase() == EBattlePhase::Preparation) { TestTrue(TEXT("confirm preparation"), Battle->ConfirmPreparation()); }
			}
			for (int32 Step = 0; Step < 500 && !Battle->IsPlayerTurn() && !Battle->IsBattleOver(); ++Step) { World.AdvanceTime(.1f); }
			if (!TestTrue(TEXT("authored entry reaches player turn"), Battle->IsPlayerTurn())
				|| !TestTrue(TEXT("authored party exists"), Battle->GetHeroes().Num() > 0)) { return; }
			TStrongObjectPtr<UDungeonSaveGame> Before(NewObject<UDungeonSaveGame>());
			if (!TestTrue(TEXT("capture player boundary"), Battle->CaptureSave(*Before, Error))) { AddError(Error); return; }
			TArray<uint8> Bytes;
			if (!TestTrue(TEXT("serialize authored profile"), UGameplayStatics::SaveGameToMemory(Before.Get(), Bytes))) { return; }
			TStrongObjectPtr<UDungeonSaveGame> Decoded(Cast<UDungeonSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)));
			if (!TestNotNull(TEXT("deserialize authored profile"), Decoded.Get())) { return; }
			SaveTest::Compare(*this, *Before, *Decoded, true);
			TStrongObjectPtr<UBattleEventRecorder> Recorder(NewObject<UBattleEventRecorder>());
			Recorder->Subscribe(*Battle);
			if (!TestTrue(TEXT("restore authored profile"), Battle->RestoreSave(*Decoded, World.GetGrid(), Error))) { AddError(Error); return; }
			TStrongObjectPtr<UDungeonSaveGame> After(NewObject<UDungeonSaveGame>());
			if (!TestTrue(TEXT("recapture authored profile"), Battle->CaptureSave(*After, Error))) { AddError(Error); return; }
			SaveTest::Compare(*this, *Before, *After);
			// Restore publishes the current phase once so UI observers can refresh;
			// it must not run the phase cycle or replay any action.
			TestTrue(TEXT("restore publishes only the restored player phase"), Recorder->PhaseChanges == TArray<EBattlePhase>{EBattlePhase::PlayerTurn});
			TestEqual(TEXT("restore does not replay abilities"), Recorder->AbilitySources.Num(), 0);
			for (AHeroUnit* Hero : Battle->GetHeroes()) { Hero->SetHealth(0); Hero->MarkDead(); }
			TestTrue(TEXT("defeat finalizes"), Battle->CheckBattleEnd());
			TestEqual(TEXT("defeat"), Battle->GetResult(), EBattleResult::Defeat);
			const int32 Phases = Recorder->PhaseChanges.Num(), Turn = Battle->GetTurnNumber(), Wave = Battle->GetCurrentWave();
			const int32 Progress = Battle->GetScenario().TimerProgress;
			for (int32 Attempt = 0; Attempt < 3; ++Attempt) { Battle->EndPlayerTurn(); Battle->AdvancePhase(); World.AdvanceTime(5.f); }
			TestEqual(TEXT("Finished remains final"), Battle->GetCurrentPhase(), EBattlePhase::Finished);
			TestEqual(TEXT("no later phase"), Recorder->PhaseChanges.Num(), Phases);
			TestEqual(TEXT("turn frozen"), Battle->GetTurnNumber(), Turn);
			TestEqual(TEXT("wave frozen"), Battle->GetCurrentWave(), Wave);
			TestEqual(TEXT("objective frozen"), Battle->GetScenario().TimerProgress, Progress);
			TestEqual(TEXT("single end notification"), Recorder->EndedResults.Num(), 1);
		});
	}
}

#endif
