#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Input/BattleSelectionComponent.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/UseAbilityAction.h"
#include "Data/UnitDefinition.h"
#include "Expedition/HeroRecord.h"
#include "Progression/HeroProgressionConfig.h"
#include "Progression/HeroProgressionRules.h"
#include "Save/DungeonSaveGame.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FRogueAbilitiesSpec, "Dungeon.Abilities.Rogue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FAbilityTestBed Bed;
	TStrongObjectPtr<UHeroProgressionConfig> Catalog;
	TStrongObjectPtr<UUnitDefinition> Definition;
	FHeroRecord Hero;
	FString Error;
	void Buy(const TCHAR* Direction, int32 Count)
	{
		for (int32 Step = 1; Step <= Count; ++Step)
		{
			TestTrue(TEXT("purchase upgrade"), FHeroProgressionRules::Purchase(Hero,
				FName(*FString::Printf(TEXT("Rogue.%s.%d"), Direction, Step)), Error));
		}
	}
	FResolvedAbility Equip(const TCHAR* Id)
	{
		TestTrue(TEXT("equip"), FHeroProgressionRules::SetLoadout(Hero, {FName(Id)}, Error));
		return FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
	}
	void ResetField(const TArray<FIntPoint>& Walls = {})
	{
		Bed.Init(Walls); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 3), 6);
	}
	FAbilityOutcome Cast(const FResolvedAbility& A, FIntPoint Tile, const FAbilityUseOptions& Options = {})
	{
		FAbilityCast C; FAbilityOutcome Preview, Actual;
		if (!TestTrue(TEXT("cast valid"), FAbilityRules::MakeCast(Bed.State, 1, A, Tile, C, Options))) { return Actual; }
		TestTrue(TEXT("preview valid"), FAbilityRules::Preview(Bed.State, A, C, Preview));
		FAbilityRules::Simulate(Bed.State, A, C, Actual);
		TestTrue(TEXT("preview equals execution"), FAbilityOutcome::StaticStruct()->CompareScriptStruct(&Preview, &Actual, 0));
		return Actual;
	}
END_DEFINE_SPEC(FRogueAbilitiesSpec)

void FRogueAbilitiesSpec::Define()
{
	BeforeEach([this]()
	{
		Catalog.Reset(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Rogue"));
		Definition.Reset(NewObject<UUnitDefinition>()); Definition->MaxHealth = 6;
		Definition->UnitClass = AHeroUnit::StaticClass(); Definition->Progression = Catalog.Get();
		Hero = {}; Hero.HeroId = FGuid::NewGuid(); Hero.Definition = Definition.Get(); Hero.Health = Hero.MaxHealth = 6;
		FHeroProgressionRules::Initialize(Hero); FHeroProgressionRules::AddExperience(Hero, 336); ResetField();
	});
	AfterEach([this]() { Bed.Reset(); Definition.Reset(); Catalog.Reset(); });
	It("dashes before damage and retains the path from the original position", [this]()
	{
		const FResolvedAbility A = Equip(TEXT("Lunge"));
		TestEqual(TEXT("starter range"), A.Targeting.MaxRange, 3); TestEqual(TEXT("starter cooldown"), A.Cooldown, 0);
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(3, 3), 6); Bed.AddUnit(3, EUnitTeam::Monster, FIntPoint(4, 3), 6);
		const FAbilityOutcome O = Cast(A, FIntPoint(4, 3));
		TestEqual(TEXT("stops before first unit"), Bed.State.FindUnit(1)->Position, FIntPoint(2, 3));
		TestEqual(TEXT("move is first event"), O.Events[0].Type, EAbilityEventType::SourceMove);
		TestEqual(TEXT("intercepting enemy damaged"), O.GetDamageTo(2), 1);
		TestEqual(TEXT("selected enemy remains in original path"), O.GetDamageTo(3), 1);
		TestEqual(TEXT("cast origin retained"), O.Cast.SourcePosition, FIntPoint(1, 3));
		ResetField({FIntPoint(3, 3)}); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 6);
		Cast(A, FIntPoint(4, 3)); TestEqual(TEXT("stops before wall"), Bed.State.FindUnit(1)->Position, FIntPoint(2, 3));
		ResetField(); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 6);
		FGridObjectOccupant Object; Object.ObjectId = 42; Bed.State.Grid.PlaceObject(Object, FIntPoint(3, 3));
		Cast(A, FIntPoint(4, 3)); TestEqual(TEXT("stops before object"), Bed.State.FindUnit(1)->Position, FIntPoint(2, 3));
		ResetField(); Bed.AddUnit(2, EUnitTeam::Hero, FIntPoint(2, 3), 6); Bed.AddUnit(3, EUnitTeam::Monster, FIntPoint(4, 3), 6);
		TestEqual(TEXT("path does not damage allies"), Cast(A, FIntPoint(4, 3)).GetDamageTo(2), 0);
	});
	It("intercepts hook with the first unit of either team and blocks on walls and objects", [this]()
	{
		Buy(TEXT("Trickster"), 1); const FResolvedAbility Hook = Equip(TEXT("Hook"));
		TestEqual(TEXT("hook cooldown"), Hook.Cooldown, 0);
		for (EUnitTeam Team : {EUnitTeam::Hero, EUnitTeam::Monster})
		{
			ResetField(); Bed.AddUnit(2, Team, FIntPoint(3, 3), 6); Bed.AddUnit(3, EUnitTeam::Monster, FIntPoint(4, 3), 6);
			const FAbilityOutcome O = Cast(Hook, FIntPoint(4, 3));
			TestEqual(TEXT("first unit intercepts"), O.Cast.TargetPoint, FIntPoint(3, 3));
			TestEqual(TEXT("first unit pulled"), Bed.State.FindUnit(2)->Position, FIntPoint(2, 3));
			TestEqual(TEXT("farther unit stays"), Bed.State.FindUnit(3)->Position, FIntPoint(4, 3));
			TestEqual(TEXT("no direct damage"), O.GetDamageTo(2), 0);
		}
		ResetField({FIntPoint(2, 3)}); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 6); FAbilityCast C;
		TestFalse(TEXT("wall blocks hook"), FAbilityRules::MakeCast(Bed.State, 1, Hook, FIntPoint(4, 3), C));
		ResetField(); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 6);
		FGridObjectOccupant Object; Object.ObjectId = 42; Bed.State.Grid.PlaceObject(Object, FIntPoint(2, 3));
		TestFalse(TEXT("object blocks hook"), FAbilityRules::MakeCast(Bed.State, 1, Hook, FIntPoint(4, 3), C));
	});
	It("protects only the pulled ally while other collision participants take normal damage", [this]()
	{
		Buy(TEXT("Trickster"), 3); const FResolvedAbility Hook = Equip(TEXT("Hook"));
		FAbilityUseOptions Options; Options.PushDistance = 2;
		for (EUnitTeam Team : {EUnitTeam::Hero, EUnitTeam::Monster})
		{
			ResetField(); Bed.AddUnit(2, Team, FIntPoint(3, 3), 6);
			const FAbilityOutcome O = Cast(Hook, FIntPoint(3, 3), Options);
			TestEqual(TEXT("collision stops pull"), Bed.State.FindUnit(2)->Position, FIntPoint(2, 3));
			TestEqual(TEXT("only ally protected"), O.GetDamageTo(2), Team == EUnitTeam::Hero ? 0 : 1);
			TestEqual(TEXT("other participant not protected"), O.GetDamageTo(1), 1);
		}
	});
	It("requires reachable stop choices and suppresses all lunge damage at distance two", [this]()
	{
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 6); FAbilityCast C; FAbilityUseOptions Options; Options.DashStopDistance = 2;
		TestFalse(TEXT("stop choice locked"), FAbilityRules::MakeCast(Bed.State, 1, Equip(TEXT("Lunge")), FIntPoint(4, 3), C, Options));
		Buy(TEXT("Trickster"), 4); Buy(TEXT("Duelist"), 2); const FResolvedAbility Lunge = Equip(TEXT("Lunge"));
		TestEqual(TEXT("range upgrade"), Lunge.Targeting.MaxRange, 4);
		Bed.State.FindUnit(2)->Health = 5;
		TestEqual(TEXT("no wounded or base damage at stop two"), Cast(Lunge, FIntPoint(4, 3), Options).GetDamageTo(2), 0);
		TestEqual(TEXT("stop two position"), Bed.State.FindUnit(1)->Position, FIntPoint(2, 3));
		ResetField(); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(5, 3), 5, 6); Options.DashStopDistance = 1;
		TestEqual(TEXT("stop one retains wounded damage at range four"), Cast(Lunge, FIntPoint(5, 3), Options).GetDamageTo(2), 2);
		TestEqual(TEXT("stop one position"), Bed.State.FindUnit(1)->Position, FIntPoint(4, 3));
		Options.DashStopDistance = 2;
		ResetField({FIntPoint(2, 3)}); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 6);
		TestFalse(TEXT("unreachable stop rejected"), FAbilityRules::MakeCast(Bed.State, 1, Lunge, FIntPoint(4, 3), C, Options));
		ResetField(); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 3), 6);
		TestFalse(TEXT("cannot stop behind origin"), FAbilityRules::MakeCast(Bed.State, 1, Lunge, FIntPoint(2, 3), C, Options));
	});
	It("checks wounds before each damage effect for both upgraded attacks", [this]()
	{
		Buy(TEXT("Duelist"), 3);
		for (const TCHAR* Id : {TEXT("Lunge"), TEXT("PreciseStrike")})
		{
			const FResolvedAbility A = Equip(Id); const int32 Base = A.Effects.Last().Amount;
			ResetField(); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 3), 6);
			TestEqual(TEXT("full health gets no bonus from same hit"), Cast(A, FIntPoint(2, 3)).GetDamageTo(2), Base);
			ResetField(); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 3), 5, 6);
			TestEqual(TEXT("preexisting wound gets bonus"), Cast(A, FIntPoint(2, 3)).GetDamageTo(2), Base + 1);
		}
	});
	It("allows followup only after a kill onto a free cardinal neighbor including the killed target tile", [this]()
	{
		Buy(TEXT("Duelist"), 4); const FResolvedAbility A = Equip(TEXT("PreciseStrike"));
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 3), 2);
		Bed.AddUnit(3, EUnitTeam::Hero, FIntPoint(1, 2), 6);
		FAbilityUseOptions Options; Options.bHasFollowUpTile = true; FAbilityCast C;
		for (FIntPoint Tile : {FIntPoint(1, 2), FIntPoint(2, 4), FIntPoint(3, 3), FIntPoint(-1, 3)})
		{
			Options.FollowUpTile = Tile;
			TestFalse(TEXT("occupied diagonal distant or outside rejected"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(2, 3), C, Options));
		}
		Options.FollowUpTile = FIntPoint(2, 3); Bed.State.FindUnit(2)->Health = Bed.State.FindUnit(2)->MaxHealth = 6;
		TestFalse(TEXT("nonlethal cannot retreat"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(2, 3), C, Options));
		Bed.State.FindUnit(2)->Health = 2;
		const FAbilityOutcome O = Cast(A, FIntPoint(2, 3), Options);
		TestTrue(TEXT("target killed"), O.IsKilled(2));
		TestEqual(TEXT("followup last event"), O.Events.Last().Type, EAbilityEventType::SourceMove);
		TestEqual(TEXT("killed target tile free"), Bed.State.FindUnit(1)->Position, Options.FollowUpTile);
	});
}

BEGIN_DEFINE_SPEC(FRogueBattleSpec, "Dungeon.Battle.Rogue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
END_DEFINE_SPEC(FRogueBattleSpec)

void FRogueBattleSpec::Define()
{
	BeforeEach([this]() { World.Create(); World.SetRules(1, 0.f); });
	AfterEach([this]() { World.Destroy(); });
	It("commits kill and retreat together without refunds or an intermediate save point", [this]()
	{
		TStrongObjectPtr<UHeroProgressionConfig> Catalog(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Rogue"));
		UUnitDefinition* Def = World.MakeHeroDefinition(6, {}); Def->Progression = Catalog.Get(); World.SetSingleHero(Def, FIntPoint(3, 3));
		FHeroRecord Hero; Hero.HeroId = FGuid::NewGuid(); Hero.Definition = Def; Hero.Health = Hero.MaxHealth = 6; FString Error;
		FHeroProgressionRules::Initialize(Hero); FHeroProgressionRules::AddExperience(Hero, 336);
		for (int32 Step = 1; Step <= 4; ++Step)
		{
			TestTrue(TEXT("duelist purchase"), FHeroProgressionRules::Purchase(Hero, FName(*FString::Printf(TEXT("Rogue.Duelist.%d"), Step)), Error));
		}
		TestTrue(TEXT("equip strike"), FHeroProgressionRules::SetLoadout(Hero, {TEXT("PreciseStrike")}, Error));
		UBattleSubsystem* Battle = World.GetBattle(); Battle->StartBattle(World.GetConfig(), World.GetGrid());
		AHeroUnit* Actor = Battle->GetHeroes()[0]; Actor->ApplyRecord(Hero); Actor->MarkMoved();
		AMonsterUnit* Target = World.SpawnMonster(FIntPoint(4, 3), 2); World.SpawnMonster(FIntPoint(7, 7), 8);
		TStrongObjectPtr<UBattleEventRecorder> Recorder(NewObject<UBattleEventRecorder>()); Recorder->Subscribe(*Battle);
		int32 SaveAttempts = 0;
		Recorder->UnitChangedHook = [&](ADungeonUnit*)
		{
			++SaveAttempts; UDungeonSaveGame* Save = NewObject<UDungeonSaveGame>(); FString SaveError;
			TestFalse(TEXT("cannot save during ability application"), Battle->CaptureSave(*Save, SaveError));
		};
		UUseAbilityAction* Action = NewObject<UUseAbilityAction>(); Action->Unit = Actor; Action->AbilityIndex = 0;
		Action->SelectedTile = Target->GridPosition; Action->Options.bHasFollowUpTile = true; Action->Options.FollowUpTile = FIntPoint(3, 4);
		TestEqual(TEXT("strike and retreat execute"), Battle->TryExecute(Action), EBattleActionResult::Success);
		Recorder->UnitChangedHook = nullptr;
		TestTrue(TEXT("save attempted during application"), SaveAttempts > 0);
		TestEqual(TEXT("retreat applied"), Actor->GridPosition, FIntPoint(3, 4));
		TestTrue(TEXT("action still spent"), Actor->TurnState.bHasActed); TestTrue(TEXT("movement still spent"), Actor->TurnState.bHasMoved);
		TestEqual(TEXT("cooldown still spent"), Actor->GetAbilities()[0].RemainingCooldown, 1);
		TestEqual(TEXT("no second action"), Battle->TryExecute(Action), EBattleActionResult::AlreadyActed);
		UDungeonSaveGame* Save = NewObject<UDungeonSaveGame>();
		TestTrue(TEXT("completed transaction can save"), Battle->CaptureSave(*Save, Error));
		TestTrue(TEXT("completed transaction restores"), Battle->RestoreSave(*Save, World.GetGrid(), Error));
		Actor = Battle->GetHeroes()[0]; TestEqual(TEXT("save contains retreat"), Actor->GridPosition, FIntPoint(3, 4));
		TestTrue(TEXT("save contains spent movement and action"), Actor->TurnState.bHasActed && Actor->TurnState.bHasMoved);
		TestEqual(TEXT("save contains cooldown"), Actor->GetAbilities()[0].RemainingCooldown, 1);
	});
	It("offers only legal retreat tiles and rejects a stale occupied retreat without spending the action", [this]()
	{
		TStrongObjectPtr<UHeroProgressionConfig> Catalog(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Rogue"));
		UUnitDefinition* Def = World.MakeHeroDefinition(6, {}); Def->Progression = Catalog.Get(); World.SetSingleHero(Def, FIntPoint(3,3));
		FHeroRecord Record; Record.HeroId = FGuid::NewGuid(); Record.Definition = Def; Record.Health = Record.MaxHealth = 6; FString Error;
		FHeroProgressionRules::Initialize(Record); FHeroProgressionRules::AddExperience(Record, 336);
		for (int32 Step = 1; Step <= 4; ++Step)
		{ TestTrue(TEXT("duelist upgrade"), FHeroProgressionRules::Purchase(Record, FName(*FString::Printf(TEXT("Rogue.Duelist.%d"), Step)), Error)); }
		TestTrue(TEXT("equip precise strike"), FHeroProgressionRules::SetLoadout(Record, {TEXT("PreciseStrike")}, Error));
		auto* B = World.GetBattle(); B->StartBattle(World.GetConfig(), World.GetGrid());
		auto* Actor = B->GetHeroes()[0]; Actor->ApplyRecord(Record);
		auto* Target = World.SpawnMonster(FIntPoint(4,3), 2); World.SpawnMonster(FIntPoint(7,7), 8);
		AActor* Owner = World.GetWorld()->SpawnActor<AActor>(); Owner->DispatchBeginPlay();
		auto* Selection = NewObject<UBattleSelectionComponent>(Owner); Selection->RegisterComponent();
		Selection->SelectHero(Actor); Selection->SelectAbility(0);
		FCursorTarget Cursor; Cursor.bOnGrid = true; Cursor.Tile = Target->GridPosition;
		Selection->HandleConfirm(Cursor);
		TestTrue(TEXT("retreat target staged"), Selection->HasAbilityTarget());
		TestTrue(TEXT("free cardinal neighbor offered"), Selection->GetAbilityChoiceTiles(true).Contains(FIntPoint(3,4)));
		TestFalse(TEXT("distant tile rejected"), Selection->ChooseAbilityTile(FIntPoint(6,6), true));
		TestTrue(TEXT("retreat selected"), Selection->ChooseAbilityTile(FIntPoint(3,4), true));
		World.SpawnMonster(FIntPoint(3,4), 8);
		TestFalse(TEXT("model disables stale confirmation"), Selection->CanConfirmAbilityTarget());
		Selection->ConfirmAbilityTarget();
		TestFalse(TEXT("stale choice spends no action"), Actor->TurnState.bHasActed);
		TestEqual(TEXT("stale choice deals no damage"), Target->Health, 2);
		TestTrue(TEXT("remove optional retreat"), Selection->SetAbilityUseOptions({}));
		Selection->ConfirmAbilityTarget();
		TestTrue(TEXT("strike still executes"), Actor->TurnState.bHasActed);
		TestEqual(TEXT("no optional retreat applied"), Actor->GridPosition, FIntPoint(3,3));
	});

}
#endif
