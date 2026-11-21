#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/UseAbilityAction.h"
#include "Data/UnitDefinition.h"
#include "Expedition/HeroRecord.h"
#include "Input/BattleSelectionComponent.h"
#include "Progression/HeroProgressionConfig.h"
#include "Progression/HeroProgressionRules.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FMageAbilitiesSpec, "Dungeon.Abilities.Mage",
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
			TestTrue(TEXT("purchase"), FHeroProgressionRules::Purchase(Hero,
				FName(*FString::Printf(TEXT("Mage.%s.%d"), Direction, Step)), Error));
		}
	}
	FResolvedAbility Equip(const TCHAR* Id)
	{
		TestTrue(TEXT("equip"), FHeroProgressionRules::SetLoadout(Hero, {FName(Id)}, Error));
		return FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
	}
	void ResetField(const TArray<FIntPoint>& Walls = {})
	{
		Bed.Init(Walls); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 3), 9);
	}
	void Object(int32 Id, FIntPoint Tile, int32 HP = 9, bool bDamageable = true)
	{
		FGridObjectOccupant Occupant; Occupant.ObjectId = Id;
		TestTrue(TEXT("place object"), Bed.State.Grid.PlaceObject(Occupant, Tile));
		FObjectiveObjectState O; O.ObjectId = Id; O.Position = Tile;
		O.Type = EObjectiveObjectType::Mechanism; O.Health = O.MaxHealth = HP; O.bDamageable = bDamageable;
		Bed.State.Objects.Add(O);
	}
	FAbilityOutcome Run(const FResolvedAbility& A, FIntPoint Tile, const FAbilityUseOptions& Options = {})
	{
		FAbilityCast C; FAbilityOutcome Preview, Actual;
		if (!TestTrue(TEXT("cast"), FAbilityRules::MakeCast(Bed.State, 1, A, Tile, C, Options))) { return Actual; }
		TestTrue(TEXT("preview"), FAbilityRules::Preview(Bed.State, A, C, Preview));
		FAbilityRules::Simulate(Bed.State, A, C, Actual);
		TestTrue(TEXT("preview equals execution"), FAbilityOutcome::StaticStruct()->CompareScriptStruct(&Preview, &Actual, 0));
		return Actual;
	}
END_DEFINE_SPEC(FMageAbilitiesSpec)

void FMageAbilitiesSpec::Define()
{
	BeforeEach([this]()
	{
		Catalog.Reset(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Mage"));
		Definition.Reset(NewObject<UUnitDefinition>()); Definition->MaxHealth = 9;
		Definition->UnitClass = AHeroUnit::StaticClass(); Definition->Progression = Catalog.Get();
		Hero = {}; Hero.HeroId = FGuid::NewGuid(); Hero.Definition = Definition.Get(); Hero.Health = Hero.MaxHealth = 9;
		FHeroProgressionRules::Initialize(Hero); FHeroProgressionRules::AddExperience(Hero, 336); ResetField();
	});
	AfterEach([this]() { Bed.Reset(); Definition.Reset(); Catalog.Reset(); });
	It("hits the first unit of either team and stops at objects without damaging them", [this]()
	{
		const FResolvedAbility A = Equip(TEXT("MagicProjectile"));
		TestEqual(TEXT("range"), A.Targeting.MaxRange, 4); TestEqual(TEXT("cooldown"), A.Cooldown, 0);
		for (EUnitTeam Team : {EUnitTeam::Hero, EUnitTeam::Monster})
		{
			ResetField(); Bed.AddUnit(2, Team, FIntPoint(3, 3), 9); Bed.AddUnit(3, EUnitTeam::Monster, FIntPoint(5, 3), 9);
			const FAbilityOutcome O = Run(A, FIntPoint(5, 3));
			TestEqual(TEXT("first unit intercepts"), O.Cast.TargetPoint, FIntPoint(3, 3));
			TestEqual(TEXT("first unit damaged"), O.GetDamageTo(2), 1); TestEqual(TEXT("farther unit safe"), O.GetDamageTo(3), 0);
		}
		ResetField(); Object(7, FIntPoint(2, 3)); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 9);
		const FAbilityOutcome O = Run(A, FIntPoint(4, 3));
		TestEqual(TEXT("object intercepts"), O.Cast.TargetPoint, FIntPoint(2, 3));
		TestEqual(TEXT("object unaffected"), O.GetDamageTo(FBattleTargetRef::Object(7)), 0);
		TestEqual(TEXT("unit behind object safe"), O.GetDamageTo(2), 0);
		ResetField({FIntPoint(2, 3)});
		TestEqual(TEXT("wall intercepts"), Run(A, FIntPoint(4, 3)).Cast.TargetPoint, FIntPoint(2, 3));
	});
	It("unlocks mutually exclusive projectile modes and preserves mixed damage upgrades", [this]()
	{
		Bed.AddUnit(2, EUnitTeam::Hero, FIntPoint(3, 3), 9); FAbilityCast C; FAbilityUseOptions Options; Options.ModeId = TEXT("Push");
		TestFalse(TEXT("push locked"), FAbilityRules::MakeCast(Bed.State, 1, Equip(TEXT("MagicProjectile")), FIntPoint(3, 3), C, Options));
		Buy(TEXT("Kinetic"), 2); Buy(TEXT("Pyromancer"), 2); const FResolvedAbility A = Equip(TEXT("MagicProjectile"));
		const FAbilityOutcome Push = Run(A, FIntPoint(3, 3), Options);
		TestEqual(TEXT("push without direct damage"), Push.GetDamageTo(2), 0);
		TestEqual(TEXT("push along flight"), Bed.State.FindUnit(2)->Position, FIntPoint(4, 3));
		Options.ModeId = TEXT("Damage"); const FAbilityOutcome Damage = Run(A, FIntPoint(4, 3), Options);
		TestEqual(TEXT("upgraded damage"), Damage.GetDamageTo(2), 2);
		TestEqual(TEXT("damage without push"), Bed.State.FindUnit(2)->Position, FIntPoint(4, 3));
		Options.ModeId = TEXT("Pull"); TestFalse(TEXT("projectile cannot pull"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(4, 3), C, Options));
		Options.ModeId = TEXT("Push"); Options.PushDistance = 2;
		TestFalse(TEXT("projectile cannot choose distance"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(4, 3), C, Options));
	});
	It("uses a clear line through units but rejects walls objects diagonal empty and distant targets", [this]()
	{
		Buy(TEXT("Kinetic"), 1); const FResolvedAbility A = Equip(TEXT("Impulse"));
		TestEqual(TEXT("separate trajectory"), A.Targeting.Trajectory, ETrajectory::ClearLine);
		TestEqual(TEXT("cooldown"), A.Cooldown, 1);
		Bed.AddUnit(2, EUnitTeam::Hero, FIntPoint(2, 3), 9); Bed.AddUnit(3, EUnitTeam::Monster, FIntPoint(4, 3), 9);
		const FAbilityOutcome O = Run(A, FIntPoint(4, 3));
		TestEqual(TEXT("selected unit pushed"), Bed.State.FindUnit(3)->Position, FIntPoint(5, 3));
		TestEqual(TEXT("intermediate unit stays"), Bed.State.FindUnit(2)->Position, FIntPoint(2, 3));
		TestEqual(TEXT("no direct damage"), O.GetDamageTo(3), 0);
		FAbilityCast C;
		for (FIntPoint Tile : {FIntPoint(1, 3), FIntPoint(3, 3), FIntPoint(5, 3), FIntPoint(2, 2)})
		{ TestFalse(TEXT("invalid selection"), FAbilityRules::MakeCast(Bed.State, 1, A, Tile, C)); }
		ResetField({FIntPoint(3, 3)}); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 9);
		TestFalse(TEXT("wall blocks"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(4, 3), C));
		ResetField(); Object(7, FIntPoint(3, 3)); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 9);
		TestFalse(TEXT("object blocks"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(4, 3), C));
	});
	It("accepts only acquired impulse direction and distance options", [this]()
	{
		Buy(TEXT("Kinetic"), 1); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 9);
		FAbilityCast C; FAbilityUseOptions Options; Options.ModeId = TEXT("Pull");
		TestFalse(TEXT("pull locked"), FAbilityRules::MakeCast(Bed.State, 1, Equip(TEXT("Impulse")), FIntPoint(4, 3), C, Options));
		for (int32 Step = 2; Step <= 3; ++Step)
		{ TestTrue(TEXT("purchase"), FHeroProgressionRules::Purchase(Hero, FName(*FString::Printf(TEXT("Mage.Kinetic.%d"), Step)), Error)); }
		Run(Equip(TEXT("Impulse")), FIntPoint(4, 3), Options);
		TestEqual(TEXT("pull one"), Bed.State.FindUnit(2)->Position, FIntPoint(3, 3));
		Options.PushDistance = 2;
		TestFalse(TEXT("two locked"), FAbilityRules::MakeCast(Bed.State, 1, Equip(TEXT("Impulse")), FIntPoint(3, 3), C, Options));
		TestTrue(TEXT("specialize"), FHeroProgressionRules::Purchase(Hero, TEXT("Mage.Kinetic.4"), Error));
		const FResolvedAbility A = Equip(TEXT("Impulse"));
		for (const TCHAR* Mode : {TEXT("Push"), TEXT("Pull")})
		{
			ResetField(); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 9); Options.ModeId = Mode;
			Run(A, FIntPoint(4, 3), Options);
			TestEqual(TEXT("two cells"), Bed.State.FindUnit(2)->Position, FIntPoint(Options.ModeId == TEXT("Push") ? 6 : 2, 3));
		}
		Options.ModeId = TEXT("Damage"); TestFalse(TEXT("no damage mode"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(2, 3), C, Options));
		Options.ModeId = TEXT("Push"); Options.PushDistance = 3;
		TestFalse(TEXT("no distance three"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(2, 3), C, Options));
	});
	It("applies acquired fireball center and edge damage to both teams and vulnerable objects without burning", [this]()
	{
		for (int32 Step = 1; Step <= 4; ++Step)
		{
			TestTrue(TEXT("purchase"), FHeroProgressionRules::Purchase(Hero, FName(*FString::Printf(TEXT("Mage.Pyromancer.%d"), Step)), Error));
			const FResolvedAbility A = Equip(TEXT("Fireball")); const int32 Center = Step >= 3 ? 3 : 2; const int32 Edge = Step >= 4 ? 2 : 1;
			TestEqual(TEXT("range"), A.Targeting.MaxRange, 8); TestEqual(TEXT("cooldown"), A.Cooldown, 1);
			TestEqual(TEXT("damage effects only"), A.Effects.Num(), 2);
			for (const FAbilityEffect& E : A.Effects) { TestEqual(TEXT("no status effect"), E.Type, EAbilityEffectType::Damage); }
			ResetField(); Object(7, FIntPoint(3, 3)); Object(8, FIntPoint(3, 2)); Object(9, FIntPoint(3, 4), 9, false);
			Bed.AddUnit(2, EUnitTeam::Hero, FIntPoint(4, 3), 9);
			FAbilityOutcome O = Run(A, FIntPoint(5, 3));
			TestEqual(TEXT("object centers explosion"), O.Cast.TargetPoint, FIntPoint(3, 3));
			TestEqual(TEXT("object center"), O.GetDamageTo(FBattleTargetRef::Object(7)), Center);
			TestEqual(TEXT("object edge"), O.GetDamageTo(FBattleTargetRef::Object(8)), Edge);
			TestEqual(TEXT("invulnerable object"), O.GetDamageTo(FBattleTargetRef::Object(9)), 0);
			TestEqual(TEXT("ally edge"), O.GetDamageTo(2), Edge);
			ResetField(); Bed.AddUnit(2, EUnitTeam::Hero, FIntPoint(2, 3), 9); Bed.AddUnit(3, EUnitTeam::Monster, FIntPoint(2, 4), 9);
			O = Run(A, FIntPoint(5, 3));
			TestEqual(TEXT("ally center"), O.GetDamageTo(2), Center); TestEqual(TEXT("enemy edge"), O.GetDamageTo(3), Edge);
			TestEqual(TEXT("source excluded"), O.GetDamageTo(1), 0);
			TestFalse(TEXT("source outside area"), O.Cast.Area.GetAllTiles().Contains(FIntPoint(1, 3)));
		}
	});
}

BEGIN_DEFINE_SPEC(FMageBattleSpec, "Dungeon.Battle.Mage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
END_DEFINE_SPEC(FMageBattleSpec)

void FMageBattleSpec::Define()
{
	BeforeEach([this]() { World.Create(); World.SetRules(1, 0.f); });
	AfterEach([this]() { World.Destroy(); });
	It("equips both new spells without a hidden projectile and skips the next turn at cooldown one", [this]()
	{
		TStrongObjectPtr<UHeroProgressionConfig> Catalog(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Mage"));
		UUnitDefinition* Def = World.MakeHeroDefinition(30, {}); Def->Progression = Catalog.Get(); World.SetSingleHero(Def, FIntPoint(1, 3));
		FHeroRecord Record; Record.HeroId = FGuid::NewGuid(); Record.Definition = Def; Record.Health = Record.MaxHealth = 30; FString Error;
		FHeroProgressionRules::Initialize(Record); FHeroProgressionRules::AddExperience(Record, 336);
		TestTrue(TEXT("learn impulse"), FHeroProgressionRules::Purchase(Record, TEXT("Mage.Kinetic.1"), Error));
		TestTrue(TEXT("learn fireball"), FHeroProgressionRules::Purchase(Record, TEXT("Mage.Pyromancer.1"), Error));
		TestTrue(TEXT("equip both new spells"), FHeroProgressionRules::SetLoadout(Record, {TEXT("Impulse"), TEXT("Fireball")}, Error));
		UBattleSubsystem* Battle = World.GetBattle(); Battle->StartBattle(World.GetConfig(), World.GetGrid());
		AHeroUnit* Hero = Battle->GetHeroes()[0]; Hero->ApplyRecord(Record);
		TestEqual(TEXT("exactly two spells"), Hero->GetAbilities().Num(), 2);
		World.SpawnMonster(FIntPoint(3, 3), 30); World.SpawnMonster(FIntPoint(7, 7), 30);
		UUseAbilityAction* Impulse = NewObject<UUseAbilityAction>(); Impulse->Unit = Hero; Impulse->AbilityIndex = 0; Impulse->SelectedTile = FIntPoint(3, 3);
		UUseAbilityAction* Fireball = NewObject<UUseAbilityAction>(); Fireball->Unit = Hero; Fireball->AbilityIndex = 1; Fireball->SelectedTile = FIntPoint(4, 3);
		TestEqual(TEXT("impulse on turn one"), Battle->TryExecute(Impulse), EBattleActionResult::Success);
		TestEqual(TEXT("shared action prevents second spell"), Battle->TryExecute(Fireball), EBattleActionResult::AlreadyActed);
		Battle->EndPlayerTurn(); Impulse->SelectedTile = FIntPoint(4, 3);
		TestEqual(TEXT("impulse skips turn two"), Battle->TryExecute(Impulse), EBattleActionResult::OnCooldown);
		TestEqual(TEXT("fireball on turn two"), Battle->TryExecute(Fireball), EBattleActionResult::Success);
		Battle->EndPlayerTurn();
		TestEqual(TEXT("fireball skips turn three"), Battle->TryExecute(Fireball), EBattleActionResult::OnCooldown);
		TestEqual(TEXT("impulse returns turn three"), Battle->TryExecute(Impulse), EBattleActionResult::Success);
		Battle->EndPlayerTurn();
		TestEqual(TEXT("fireball returns turn four"), Battle->TryExecute(Fireball), EBattleActionResult::Success);
	});
	It("selects projectile mode before confirmation and spends the common action even at cooldown zero", [this]()
	{
		TStrongObjectPtr<UHeroProgressionConfig> Catalog(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Mage"));
		UUnitDefinition* Def = World.MakeHeroDefinition(9, {}); Def->Progression = Catalog.Get(); World.SetSingleHero(Def, FIntPoint(1, 3));
		FHeroRecord Record; Record.HeroId = FGuid::NewGuid(); Record.Definition = Def; Record.Health = Record.MaxHealth = 9; FString Error;
		FHeroProgressionRules::Initialize(Record); FHeroProgressionRules::AddExperience(Record, 336);
		for (int32 Step = 1; Step <= 2; ++Step)
		{ TestTrue(TEXT("purchase"), FHeroProgressionRules::Purchase(Record, FName(*FString::Printf(TEXT("Mage.Kinetic.%d"), Step)), Error)); }
		UBattleSubsystem* Battle = World.GetBattle(); Battle->StartBattle(World.GetConfig(), World.GetGrid());
		AHeroUnit* Hero = Battle->GetHeroes()[0]; Hero->ApplyRecord(Record);
		AMonsterUnit* Target = World.SpawnMonster(FIntPoint(3, 3), 9); World.SpawnMonster(FIntPoint(7, 7), 9);
		AActor* Owner = World.GetWorld()->SpawnActor<AActor>(); Owner->DispatchBeginPlay();
		UBattleSelectionComponent* Selection = NewObject<UBattleSelectionComponent>(Owner); Selection->RegisterComponent();
		Selection->SelectHero(Hero); Selection->SelectAbility(0);
		FAbilityUseOptions Options; Options.ModeId = TEXT("Push");
		TestTrue(TEXT("choose before confirming"), Selection->SetAbilityUseOptions(Options));
		TestEqual(TEXT("choosing does not act"), Hero->TurnState.bHasActed, false);
		FCursorTarget Cursor; Cursor.bOnGrid = true; Cursor.Tile = FIntPoint(3, 3); Cursor.Unit = Target;
		Selection->HandleHover(Cursor); Selection->HandleConfirm(Cursor);
		TestTrue(TEXT("target locked for options"), Selection->HasAbilityTarget());
		TestFalse(TEXT("target selection spends no action"), Hero->TurnState.bHasActed);
		Selection->ConfirmAbilityTarget();
		TestEqual(TEXT("push committed"), Target->GridPosition, FIntPoint(4, 3)); TestEqual(TEXT("no direct damage"), Target->GetHealth(), 9);
		TestTrue(TEXT("action spent"), Hero->TurnState.bHasActed); TestEqual(TEXT("zero cooldown"), Hero->GetAbilities()[0].RemainingCooldown, 0);
		UUseAbilityAction* Action = NewObject<UUseAbilityAction>(); Action->Unit = Hero; Action->AbilityIndex = 0; Action->SelectedTile = Target->GridPosition;
		TestEqual(TEXT("no second action"), Battle->TryExecute(Action), EBattleActionResult::AlreadyActed);
	});
}
#endif
