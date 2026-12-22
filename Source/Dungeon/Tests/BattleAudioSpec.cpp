#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Audio/DungeonBattleAudioSubsystem.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/EvacuateAction.h"
#include "Battle/InteractAction.h"
#include "Battle/MoveAction.h"
#include "Battle/UseAbilityAction.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Progression/HeroProgressionConfig.h"
#include "Save/DungeonSaveGame.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FBattleAudioSpec, "Dungeon.Audio.Battle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	UBattleSubsystem* Battle = nullptr;
	UDungeonBattleAudioSubsystem* Audio = nullptr;
	TStrongObjectPtr<UFloorDefinition> Floor;
	TStrongObjectPtr<UScenarioDefinition> Scenario;
	TArray<EDungeonSound> Sounds;
	TArray<EDungeonAudioScene> Scenes;

	int32 Count(EDungeonSound Sound) const
	{
		int32 Result = 0;
		for (EDungeonSound Entry : Sounds) if (Entry == Sound) ++Result;
		return Result;
	}
	void Start(UAbilityDefinition* Ability = nullptr)
	{
		TArray<UAbilityDefinition*> Abilities;
		if (Ability) Abilities.Add(Ability);
		World.SetSingleHero(World.MakeHeroDefinition(20, Abilities), FIntPoint(1, 2));
		Battle->StartBattle(World.GetConfig(), World.GetGrid());
	}
	EBattleActionResult Move(AHeroUnit* Hero, FIntPoint Target)
	{
		UMoveAction* Action = NewObject<UMoveAction>(); Action->Unit = Hero; Action->Target = Target;
		return Battle->TryExecute(Action);
	}
	EBattleActionResult Use(AHeroUnit* Hero, FIntPoint Target)
	{
		UUseAbilityAction* Action = NewObject<UUseAbilityAction>();
		Action->Unit = Hero; Action->AbilityIndex = 0; Action->SelectedTile = Target;
		return Battle->TryExecute(Action);
	}
	EBattleActionResult Interact(AHeroUnit* Hero, int32 ObjectId)
	{
		UInteractAction* Action = NewObject<UInteractAction>(); Action->Unit = Hero; Action->ObjectId = ObjectId;
		return Battle->TryExecute(Action);
	}
	void MakeFloor()
	{
		Scenario.Reset(NewObject<UScenarioDefinition>()); Scenario->Type = EScenarioType::Clearance;
		Floor.Reset(NewObject<UFloorDefinition>()); Floor->Battlefield = World.GetConfig(); Floor->Scenario = Scenario.Get();
		Floor->EntranceTiles = {FIntPoint(1, 2), FIntPoint(1, 3)};
		Floor->ExitTiles = {FIntPoint(7, 6), FIntPoint(7, 7)};
		Floor->CacheConfig.Chance = 0.f;
	}
	void AddObject(int32 Id, EObjectiveObjectType Type, FIntPoint Tile, int32 Health = 0)
	{
		FObjectiveObjectDefinition Object; Object.ObjectId = Id; Object.Type = Type; Object.Position = Tile; Object.MaxHealth = Health;
		Floor->Objects.Add(Object);
	}
	void AddWave(int32 Id, int32 Round, const TArray<int32>& SpawnIds)
	{
		FWaveDefinition Wave; Wave.WaveId = Id; Wave.SpawnRound = Round;
		for (int32 SpawnId : SpawnIds)
		{
			FWaveMonsterDefinition Entry; Entry.SpawnId = SpawnId; Entry.Monster = World.MakeMonsterDefinition(3, 0);
			Wave.Monsters.Add(Entry);
		}
		Floor->Waves.Add(Wave);
	}
	bool StartFloor()
	{
		FString Error; const bool bStarted = Battle->StartFloor(Floor.Get(), World.GetGrid(), Error);
		return TestTrue(FString::Printf(TEXT("start floor: %s"), *Error), bStarted);
	}
	bool RestoreCheckpoint()
	{
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		FString Error;
		if (!TestTrue("capture", Battle->CaptureSave(*Save, Error))) return false;
		Sounds.Reset(); Scenes.Reset();
		const bool bRestored = Battle->RestoreSave(*Save, World.GetGrid(), Error);
		return TestTrue(FString::Printf(TEXT("restore: %s"), *Error), bRestored);
	}
END_DEFINE_SPEC(FBattleAudioSpec)

void FBattleAudioSpec::Define()
{
	BeforeEach([this]()
	{
		World.Create(); World.SetRules(1, 0.f); Battle = World.GetBattle();
		Audio = World.GetWorld()->GetSubsystem<UDungeonBattleAudioSubsystem>();
		check(Audio);
		Audio->MagicAbilities.Reset(); Audio->MetalContactAbilities.Reset(); Audio->UndeadTypes.Reset();
		Sounds.Reset(); Scenes.Reset();
		Audio->OnSoundRequested.AddLambda([this](EDungeonSound Sound) { Sounds.Add(Sound); });
		Audio->OnSceneRequested.AddLambda([this](EDungeonAudioScene Scene) { Scenes.Add(Scene); });
	});
	AfterEach([this]()
	{
		World.Destroy(); Battle = nullptr; Audio = nullptr; Floor.Reset(); Scenario.Reset();
	});

	It("plays footsteps only for an accepted walk and remains silent for preview and rejection", [this]()
	{
		UAbilityDefinition* Push = World.MakeAbility({AbilityTest::MakePush(EPushDirection::AwayFromSource, 1)}, 1, 3);
		Start(Push); AHeroUnit* Hero = Battle->GetHeroes()[0]; Sounds.Reset();
		TestEqual("off-grid rejected", Move(Hero, FIntPoint(-1, 2)), EBattleActionResult::OutOfGrid);
		TestTrue("rejection silent", Sounds.IsEmpty());
		TestEqual("walk", Move(Hero, FIntPoint(1, 3)), EBattleActionResult::Success);
		TestEqual("one walk request", Count(EDungeonSound::Footsteps), 1);
		TestEqual("spent walk rejected", Move(Hero, FIntPoint(1, 4)), EBattleActionResult::AlreadyMoved);
		AMonsterUnit* Target = World.SpawnMonster(FIntPoint(2, 3), 3);
		if (!TestNotNull("target", Target)) return;
		FAbilityOutcome Preview; const int32 Before = Sounds.Num();
		TestTrue("preview", Battle->PreviewAbility(Hero, 0, Target->GridPosition, Preview));
		TestEqual("preview silent", Sounds.Num(), Before);
		TestEqual("push", Use(Hero, Target->GridPosition), EBattleActionResult::Success);
		TestEqual("forced move has no extra footsteps", Count(EDungeonSound::Footsteps), 1);
		TestEqual("forced move applied", Target->GridPosition, FIntPoint(3, 3));
		TestEqual("no HP impact for pure push", Count(EDungeonSound::Impact), 0);
	});

	It("plays a committed attack, actual HP impact and classified undead death once", [this]()
	{
		Start(World.MakeAbility({AbilityTest::MakeDamage(3)}));
		UMonsterDefinition* Undead = World.MakeMonsterDefinition(2, 0);
		Audio->UndeadTypes.Add(Undead);
		ADungeonUnit* Target = Battle->SpawnUnit(Undead, FIntPoint(2, 2));
		if (!TestNotNull("target", Target)) return;
		Sounds.Reset();
		TestEqual("attack", Use(Battle->GetHeroes()[0], Target->GridPosition), EBattleActionResult::Success);
		TestEqual("swing", Count(EDungeonSound::Swing), 1);
		TestEqual("impact", Count(EDungeonSound::Impact), 1);
		TestEqual("undead death", Count(EDungeonSound::UndeadDeath), 1);
		if (!Sounds.IsEmpty()) TestEqual("sound order", Sounds[0], EDungeonSound::Swing);
		TestEqual("zero HP", Target->GetHealth(), 0);
		const int32 Before = Sounds.Num();
		TestTrue("second attack rejected", Use(Battle->GetHeroes()[0], Target->GridPosition) != EBattleActionResult::Success);
		TestEqual("no repeated hit or death", Sounds.Num(), Before);
		if (RestoreCheckpoint()) TestTrue("restored corpse does not die audibly again", Sounds.IsEmpty());
	});

	It("plays a separate hero loss signal once after lethal damage", [this]()
	{
		UAbilityDefinition* Spell = World.MakeAbility({AbilityTest::MakeDamage(25)}, 1, 14);
		World.SetWaves({World.MakeMonsterDefinition(4, 0, {Spell})}, 3);
		Start();
		TestEqual("no death before damage", Count(EDungeonSound::HeroDeath), 0);
		Battle->EndPlayerTurn();
		TestEqual("hero lost", Count(EDungeonSound::HeroDeath), 1);
		TestEqual("no undead sound", Count(EDungeonSound::UndeadDeath), 0);
		if (RestoreCheckpoint()) TestTrue("restoring dead hero is silent", Sounds.IsEmpty());
	});

	It("does not give an unclassified monster the undead death sound", [this]()
	{
		Start(World.MakeAbility({AbilityTest::MakeDamage(3)}));
		AMonsterUnit* Target = World.SpawnMonster(FIntPoint(2, 2), 1);
		if (!TestNotNull("target", Target)) return;
		TestEqual("attack", Use(Battle->GetHeroes()[0], Target->GridPosition), EBattleActionResult::Success);
		TestEqual("death is not assumed undead", Count(EDungeonSound::UndeadDeath), 0);
	});

	It("uses the existing Mage catalog for spell sound and never treats healing as an impact", [this]()
	{
		TStrongObjectPtr<UHeroProgressionConfig> Catalog(NewObject<UHeroProgressionConfig>());
		TestTrue("Mage catalog", Catalog->ConfigureTargetCatalog(TEXT("Mage")));
		UAbilityDefinition* Spell = Catalog->FindAbility(TEXT("MagicProjectile"))->Ability.Ability;
		UUnitDefinition* Definition = World.MakeHeroDefinition(20, {Spell}); Definition->Progression = Catalog.Get();
		World.SetSingleHero(Definition, FIntPoint(1, 2)); Battle->StartBattle(World.GetConfig(), World.GetGrid());
		AMonsterUnit* Target = World.SpawnMonster(FIntPoint(2, 2), 10);
		if (!TestNotNull("target", Target)) return;
		Sounds.Reset();
		TestEqual("spell", Use(Battle->GetHeroes()[0], Target->GridPosition), EBattleActionResult::Success);
		TestEqual("magic", Count(EDungeonSound::MagicSpell), 1);
		TestEqual("no weapon swing", Count(EDungeonSound::Swing), 0);
		Battle->EndPlayerTurn(); Sounds.Reset();
		AHeroUnit* Hero = Battle->GetHeroes()[0];
		Hero->Abilities[0].Ability.Effects = {AbilityTest::MakeHeal(1)};
		TestEqual("heal", Use(Hero, Target->GridPosition), EBattleActionResult::Success);
		TestEqual("heal has no damage impact", Count(EDungeonSound::Impact), 0);
	});

	It("uses shield metal contact only when the configured ability reduces HP", [this]()
	{
		UAbilityDefinition* Shield = World.MakeAbility({AbilityTest::MakeDamage(1)}, 1, 4);
		Audio->MetalContactAbilities.Add(Shield); Start(Shield);
		AMonsterUnit* Target = World.SpawnMonster(FIntPoint(2, 2), 4);
		if (!TestNotNull("target", Target)) return;
		Sounds.Reset();
		TestEqual("hit", Use(Battle->GetHeroes()[0], Target->GridPosition), EBattleActionResult::Success);
		TestEqual("metal contact", Count(EDungeonSound::Block), 1);
		TestEqual("no duplicate generic contact", Count(EDungeonSound::Impact), 0);
		Battle->EndPlayerTurn(); Sounds.Reset();
		TestEqual("empty tile swing", Use(Battle->GetHeroes()[0], FIntPoint(1, 3)), EBattleActionResult::Success);
		TestEqual("no contact on a miss", Count(EDungeonSound::Block), 0);
		TestEqual("swing still occurs", Count(EDungeonSound::Swing), 1);
	});

	It("keeps shield contact separate from collision damage caused by the push", [this]()
	{
		UAbilityDefinition* Shield = World.MakeAbility({AbilityTest::MakeDamage(1), AbilityTest::MakePush(EPushDirection::AwayFromSource, 1)});
		Audio->MetalContactAbilities.Add(Shield); Start(Shield);
		AMonsterUnit* Target = World.SpawnMonster(FIntPoint(2, 2), 4);
		AMonsterUnit* Obstacle = World.SpawnMonster(FIntPoint(3, 2), 4);
		if (!TestNotNull("target", Target) || !TestNotNull("collision target", Obstacle)) return;
		Sounds.Reset();
		TestEqual("hit and push", Use(Battle->GetHeroes()[0], Target->GridPosition), EBattleActionResult::Success);
		TestEqual("one direct shield contact", Count(EDungeonSound::Block), 1);
		TestEqual("both collision impacts remain generic", Count(EDungeonSound::Impact), 2);
		TestEqual("target lost hit and collision HP", Target->GetHealth(), 2);
		TestEqual("obstacle lost collision HP", Obstacle->GetHealth(), 3);
	});

	It("announces magical intents once per turn and restores them silently", [this]()
	{
		UAbilityDefinition* Spell = World.MakeAbility({AbilityTest::MakeDamage(1)}, 1, 14);
		Audio->MagicAbilities.Add(Spell);
		World.SetWaves({World.MakeMonsterDefinition(4, 0, {Spell})}, 3);
		Start();
		TestEqual("one preparation for the intent batch", Count(EDungeonSound::MagicPrepare), 1);
		TestTrue("monster intent", Battle->GetLivingMonsters()[0]->HasIntent());
		TestEqual("walk rebuilds intents", Move(Battle->GetHeroes()[0], FIntPoint(1, 3)), EBattleActionResult::Success);
		TestEqual("no repeated preparation during the same turn", Count(EDungeonSound::MagicPrepare), 1);
		if (!RestoreCheckpoint()) return;
		TestTrue("intent restoration silent", Sounds.IsEmpty());
		TestEqual("restored battle scene", Audio->GetScene(), EDungeonAudioScene::Battle);
		Battle->EndPlayerTurn();
		TestEqual("actual spell resolution", Count(EDungeonSound::MagicSpell), 1);
		TestEqual("new turn preparation", Count(EDungeonSound::MagicPrepare), 1);
	});

	It("announces a real wave batch and warning once while restore is silent", [this]()
	{
		MakeFloor(); AddWave(1, 0, {10, 11}); AddWave(2, 1, {12, 13});
		if (!StartFloor()) return;
		TestEqual("first two monsters share one arrival cue", Count(EDungeonSound::NewWave), 1);
		TestEqual("next batch warning", Count(EDungeonSound::WaveWarning), 1);
		TestEqual("pending batch", Battle->GetPendingSpawns().Num(), 2);
		if (!RestoreCheckpoint()) return;
		TestTrue("pending and spawned units restore silently", Sounds.IsEmpty());
		Battle->EndPlayerTurn();
		TestEqual("arriving batch", Count(EDungeonSound::NewWave), 1);
		TestEqual("warning is not repeated", Count(EDungeonSound::WaveWarning), 0);
		TestEqual("all monsters arrived", Battle->GetLivingMonsters().Num(), 4);
	});

	It("plays object impact, activation marks and exit opening only on real changes", [this]()
	{
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(1, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)}, 1, 14);
		World.SetSingleHero(World.MakeHeroDefinition(20, {Strike}), FIntPoint(1, 2));
		FHeroPlacement Second; Second.Hero = World.MakeHeroDefinition(20); Second.Position = FIntPoint(1, 3); World.GetConfig()->HeroPlacements.Add(Second);
		MakeFloor(); Scenario->Type = EScenarioType::OpenPassage; Scenario->SealIds = {10, 11}; Scenario->ProtectedObjectId = 12;
		AddObject(10, EObjectiveObjectType::Seal, FIntPoint(2, 2)); AddObject(11, EObjectiveObjectType::Seal, FIntPoint(2, 3));
		AddObject(12, EObjectiveObjectType::Mechanism, FIntPoint(4, 4), 6);
		if (!StartFloor()) return;
		Sounds.Reset();
		TestEqual("object hit", Use(Battle->GetHeroes()[0], FIntPoint(4, 4)), EBattleActionResult::Success);
		TestEqual("object HP changed", Battle->FindObjectById(12)->Health, 5);
		TestEqual("object impact", Count(EDungeonSound::ObjectImpact), 1);
		TestEqual("no unit impact", Count(EDungeonSound::Impact), 0);
		Battle->EndPlayerTurn(); Sounds.Reset();
		TestEqual("first seal", Interact(Battle->GetHeroes()[0], 10), EBattleActionResult::Success);
		TestEqual("second seal", Interact(Battle->GetHeroes()[1], 11), EBattleActionResult::Success);
		TestEqual("two marks", Count(EDungeonSound::Mark), 2);
		TestTrue("repeat interaction rejected", Interact(Battle->GetHeroes()[0], 10) != EBattleActionResult::Success);
		TestEqual("still two marks", Count(EDungeonSound::Mark), 2);
		Battle->EndPlayerTurn(); Battle->EndPlayerTurn();
		TestTrue("exit opens", Battle->GetScenario().bForwardExitOpen);
		TestEqual("one opening cue", Count(EDungeonSound::OpenDungeon), 1);
		if (RestoreCheckpoint()) TestTrue("restored marks and exit stay silent", Sounds.IsEmpty());
	});

	It("maps preparation battle result and town scenes and only sounds accepted evacuation", [this]()
	{
		World.SetSingleHero(World.MakeHeroDefinition(20), FIntPoint(1, 2));
		MakeFloor(); Floor->bRequirePreparationConfirmation = true;
		if (!StartFloor()) return;
		TestEqual("preparation scene", Audio->GetScene(), EDungeonAudioScene::Preparation);
		TestTrue("confirm preparation", Battle->ConfirmPreparation());
		TestEqual("battle scene", Audio->GetScene(), EDungeonAudioScene::Battle);
		UEvacuateAction* Action = NewObject<UEvacuateAction>();
		Action->Unit = Battle->GetHeroes()[0]; Action->Direction = EEvacuationDirection::Entrance;
		Sounds.Reset();
		TestEqual("needs confirmation", Battle->TryExecute(Action), EBattleActionResult::ConfirmationRequired);
		TestTrue("rejected evacuation silent", Sounds.IsEmpty());
		Action->bConfirmDirection = true; Battle->BuildEvacuationConfirmation(Action->Unit, Action->Direction, Action->Confirmation);
		TestEqual("evacuate", Battle->TryExecute(Action), EBattleActionResult::Success);
		TestEqual("one evacuation cue", Count(EDungeonSound::Evacuation), 1);
		TestEqual("result scene", Audio->GetScene(), EDungeonAudioScene::Result);
		if (!RestoreCheckpoint()) return;
		TestTrue("finished restore silent", Sounds.IsEmpty());
		TestEqual("finished restore stays in result scene", Audio->GetScene(), EDungeonAudioScene::Result);
		TestTrue("return to town", Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown));
		TestEqual("town has no dungeon ambience", Audio->GetScene(), EDungeonAudioScene::Silent);
		if (!RestoreCheckpoint()) return;
		TestEqual("restoring town keeps loops off", Audio->GetScene(), EDungeonAudioScene::Silent);
		TestTrue("town restore does not restart the background", Scenes.IsEmpty());
	});

	It("stops an active dungeon loop on world teardown", [this]()
	{
		World.SetSingleHero(World.MakeHeroDefinition(20), FIntPoint(1, 2));
		MakeFloor(); Floor->bRequirePreparationConfirmation = true;
		if (!StartFloor()) return;
		TestEqual("ambience active", Audio->GetScene(), EDungeonAudioScene::Preparation);
		Scenes.Reset();
		World.Destroy(); Audio = nullptr; Battle = nullptr;
		TestTrue("teardown announced", !Scenes.IsEmpty());
		if (!Scenes.IsEmpty()) TestEqual("teardown silences loops", Scenes.Last(), EDungeonAudioScene::Silent);
	});
}

#endif
