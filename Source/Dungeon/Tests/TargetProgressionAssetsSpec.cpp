#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Abilities/AbilityParams.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/DungeonBattleGameMode.h"
#include "Core/DungeonMenuPlayerController.h"
#include "Data/AbilityDefinition.h"
#include "Data/BattlefieldConfig.h"
#include "Data/BattleRulesConfig.h"
#include "Data/ExpeditionDefinition.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "GameFramework/WorldSettings.h"
#include "Grid/DungeonGridActor.h"
#include "Progression/HeroProgressionConfig.h"
#include "Progression/HeroProgressionRules.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/UnitHealthBarComponent.h"
#include "UObject/UnrealType.h"

namespace TargetAssets
{
constexpr auto Root = TEXT("/Game/Data/TargetProgression/");
template<typename T> T* Load(const FString& Path) { return LoadObject<T>(nullptr, *Path); }
ADungeonBattleGameMode* Mode(const FString& Path)
{
	UClass* Class = LoadClass<ADungeonBattleGameMode>(nullptr, *(Path + TEXT(".") + FPaths::GetCleanFilename(Path) + TEXT("_C")));
	return Class ? Cast<ADungeonBattleGameMode>(Class->GetDefaultObject()) : nullptr;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTargetProgressionData, "Dungeon.TargetProgression.AssetsAndGDD",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTargetProgressionData::RunTest(const FString&)
{
	using namespace TargetAssets;
	for (int32 Depth = 1; Depth <= 7; ++Depth)
	{
		auto* Floor = Load<UFloorDefinition>(FString(Root) + FString::Printf(TEXT("DA_Floor_%d_Target"), Depth));
		if (!TestNotNull(TEXT("target floor"), Floor)) { continue; }
		TArray<FString> Errors;
		TestTrue(TEXT("valid authored floor"), Floor->ValidateConfiguration(Errors));
		for (const FString& Error : Errors) { AddError(Error); }
		TestEqual(TEXT("profile"), Floor->Profile, EDungeonDataProfile::TargetProgression);
		TestEqual(TEXT("gold by depth"), Floor->MainRewardGold, Depth == 2 ? 60 : Depth == 4 ? 90 : Depth == 7 ? 120 : 0);
		TestEqual(TEXT("normal cache chance"), Floor->CacheConfig.Chance, 0.1f);
		TestFalse(TEXT("normal cache is not forced"), Floor->CacheConfig.bForcePlacement);
		TestEqual(TEXT("finite waves"), Floor->Waves.Num(), 3);
		if (Floor->Waves.Num() == 3)
		{
			for (int32 I = 0; I < 3; ++I)
			{
				TestEqual(TEXT("wave round"), Floor->Waves[I].SpawnRound, I * 2);
				TestEqual(TEXT("wave composition size"), Floor->Waves[I].Monsters.Num(), I == 0 ? 3 : 2);
				for (const auto& Spawn : Floor->Waves[I].Monsters)
				{
					TestTrue(TEXT("target waves do not use S2 monsters"), Spawn.Monster && Spawn.Monster->GetPathName().StartsWith(Root));
				}
			}
		}
		if (!TestNotNull(TEXT("field"), Floor->Battlefield.Get())) { continue; }
		const auto* Field = Floor->Battlefield.Get();
		TestEqual(TEXT("8x8 width"), Field->Width, 8);
		TestEqual(TEXT("8x8 height"), Field->Height, 8);
		if (TestNotNull(TEXT("battle rules"), Field->Rules.Get())) { TestEqual(TEXT("collision damage"), Field->Rules->CollisionDamage, 1); }
		TestEqual(TEXT("three classes"), Field->HeroPlacements.Num(), 3);
		TSet<FName> Classes;
		for (const auto& Placement : Field->HeroPlacements)
		{
			const auto* Def = Placement.Hero.Get();
			if (!TestNotNull(TEXT("hero definition"), Def) || !TestNotNull(TEXT("catalog"), Def->Progression.Get())) { continue; }
			const auto* Catalog = Def->Progression.Get();
			Classes.Add(Catalog->ClassId);
			Errors.Reset(); TestTrue(TEXT("valid catalog"), Catalog->ValidateConfiguration(Errors));
			TestEqual(TEXT("base HP"), Def->MaxHealth, Catalog->ClassId == TEXT("Knight") ? 6 : Catalog->ClassId == TEXT("Rogue") ? 4 : 3);
			TestEqual(TEXT("movement"), Def->MovePoints, 5);
			TestEqual(TEXT("one starting ability"), Def->Abilities.Num(), 1);
			FHeroRecord Hero; Hero.Definition = const_cast<UUnitDefinition*>(Def); Hero.Health = Hero.MaxHealth = Def->MaxHealth;
			FHeroProgressionRules::Initialize(Hero);
			TestEqual(TEXT("one starting slot"), Hero.AbilitySlots.Num(), 1);
			TestEqual(TEXT("one learned ability"), Hero.LearnedAbilities.Num(), 1);
			if (!Hero.AbilitySlots.IsEmpty()) { TestEqual(TEXT("starter equipped"), Hero.AbilitySlots[0], Catalog->StartingAbilityId); }
			for (const auto& Ability : Catalog->Abilities)
			{
				if (!TestNotNull(TEXT("catalog ability"), Ability.Ability.Ability.Get())) { continue; }
				const auto* Definition = Ability.Ability.Ability.Get();
				const FString Id = Ability.AbilityId.ToString();
				const bool bOriginal = Id == TEXT("ShieldBash") || Id == TEXT("Lunge") || Id == TEXT("Fireball");
				const FString Folder = bOriginal ? TEXT("/Game/UI/") : TEXT("/Game/Art/Icons/");
				TestEqual(TEXT("catalog icon"), GetPathNameSafe(Definition->Icon.Get()),
					Folder + TEXT("T_Icon_") + Id + TEXT(".T_Icon_") + Id);
				TestFalse(TEXT("no placeholder label"), Definition->Description.ToString().Contains(TEXT("ЗАГЛУШКА ИКОНКИ")));
			}
		}
		TestEqual(TEXT("distinct classes"), Classes.Num(), 3);
	}
	for (const auto& Kind : {TEXT("Minion"), TEXT("Warrior"), TEXT("Mage")})
	{
		const bool Mage = FString(Kind) == TEXT("Mage"), Warrior = FString(Kind) == TEXT("Warrior");
		auto* Monster = Load<UMonsterDefinition>(FString(Root) + TEXT("DA_Monster_Skeleton") + Kind + TEXT("_Target"));
		if (!TestNotNull(TEXT("monster definition"), Monster)) { continue; }
		TestEqual(TEXT("monster portrait"), GetNameSafe(Monster->Icon.Get()), FString(TEXT("T_Portrait_Skeleton_")) + Kind);
		TestEqual(TEXT("monster HP"), Monster->MaxHealth, Mage ? 2 : Warrior ? 3 : 1);
		TestEqual(TEXT("monster movement"), Monster->MovePoints, Mage || Warrior ? 2 : 3);
		TestEqual(TEXT("monster XP"), Monster->ExperienceReward, Mage ? 2 : Warrior ? 3 : 1);
		const auto& P = Monster->BehaviorProfile;
		TestEqual(TEXT("primary category"), P.PrimaryTarget, Mage ? EAIPrimaryTarget::ProtectedObject : EAIPrimaryTarget::Hero);
		TestEqual(TEXT("hero damage weight"), P.DamageWeight, Mage ? 6.f : 10.f);
		TestEqual(TEXT("hero kill weight"), P.KillWeight, Mage ? 24.f : 30.f);
		TestEqual(TEXT("object damage weight"), P.ObjectDamageWeight, Mage ? 12.f : 4.f);
		TestEqual(TEXT("object kill weight"), P.ObjectKillWeight, Mage ? 24.f : 8.f);
		TestEqual(TEXT("adjacency"), P.AdjacencyMultiplier, 1.5f);
		TestEqual(TEXT("preferred distance"), P.PreferredDistance, Mage ? 3 : 1);
		TestEqual(TEXT("distance weight"), P.DistanceWeight, 1.f);
		if (TestEqual(TEXT("monster ability count"), Monster->Abilities.Num(), 1))
		{
			const auto* Strike = Monster->Abilities[0].Ability.Get();
			if (TestNotNull(TEXT("monster attack"), Strike))
			{
				if (TestEqual(TEXT("attack effect count"), Strike->Effects.Num(), 1))
				{ TestEqual(TEXT("attack damage"), Strike->Effects[0].Amount, Warrior ? 2 : 1); }
				TestEqual(TEXT("attack range"), Strike->Targeting.MaxRange, Mage ? 3 : 1);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTargetProgressionEntry, "Dungeon.TargetProgression.EntryAndRuntime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTargetProgressionEntry::RunTest(const FString&)
{
	using namespace TargetAssets;
	auto* Main = Mode(TEXT("/Game/Core/BP_DungeonBattleGameMode"));
	auto* Prototype = Mode(TEXT("/Game/Tests/ScenarioPrototype/BP_ScenarioPrototypeGameMode"));
	if (!TestNotNull(TEXT("main mode"), Main) || !TestNotNull(TEXT("comparison mode"), Prototype)) { return false; }
	TestTrue(TEXT("independent save slots"), Main->SaveSlotName != Prototype->SaveSlotName);
	TestEqual(TEXT("target save slot"), Main->SaveSlotName, FString(TEXT("Dungeon_TargetProgression")));
	if (!TestNotNull(TEXT("route"), Main->ExpeditionDefinition.Get()) || !TestNotNull(TEXT("floor"), Main->FloorDefinition.Get())) { return false; }
	TestEqual(TEXT("selected field matches floor"), Main->BattlefieldConfig.Get(), Main->FloorDefinition->Battlefield.Get());
	if (!TestEqual(TEXT("route length"), Main->ExpeditionDefinition->Floors.Num(), 3)) { return false; }
	TestEqual(TEXT("selected floor matches route"), Main->FloorDefinition.Get(), Main->ExpeditionDefinition->Floors[0].LoadSynchronous());
	TestEqual(TEXT("relic depth"), Main->ExpeditionDefinition->TargetDepth, 3);
	TestEqual(TEXT("relic delivery"), Main->ExpeditionDefinition->DeliveryRewardGold, 100);
	if (!TestNotNull(TEXT("comparison floor"), Prototype->FloorDefinition.Get())) { return false; }
	TestEqual(TEXT("comparison profile"), Prototype->FloorDefinition->Profile, EDungeonDataProfile::ScenarioPrototype);
	for (const auto& Placement : Prototype->FloorDefinition->Battlefield->HeroPlacements)
	{ TestNull(TEXT("comparison has no target catalog"), Placement.Hero->Progression.Get()); }
	auto* TargetMode = Mode(TEXT("/Game/Tests/TargetProgression/BP_TargetProgressionGameMode"));
	if (!TestNotNull(TEXT("target test mode"), TargetMode)) { return false; }
	for (const auto& Pair : {TPair<FString, UClass*>(TEXT("/Game/Maps/L_Battle"), Main->GetClass()),
		TPair<FString, UClass*>(TEXT("/Game/Tests/ScenarioPrototype/L_ScenarioPrototype"), Prototype->GetClass()),
		TPair<FString, UClass*>(TEXT("/Game/Tests/TargetProgression/L_TargetProgression"), TargetMode->GetClass())})
	{
		auto* Map = Load<UWorld>(Pair.Key);
		if (TestNotNull(TEXT("playable map"), Map)) { TestEqual(TEXT("map GameMode override"), Map->GetWorldSettings()->DefaultGameMode.Get(), Pair.Value); }
	}
	auto* MenuClass = LoadClass<ADungeonMenuPlayerController>(nullptr, TEXT("/Game/Core/BP_DungeonMenuPlayerController.BP_DungeonMenuPlayerController_C"));
	if (TestNotNull(TEXT("menu controller"), MenuClass))
	{ TestEqual(TEXT("menu save policy"), MenuClass->GetDefaultObject<ADungeonMenuPlayerController>()->BattleGameModeClass.Get(), Main->GetClass()); }
	FBattleTestWorld World; World.Create();
	TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>()); Instance->Init(); World.GetWorld()->SetGameInstance(Instance.Get());
	auto* Expedition = Instance->GetSubsystem<UExpeditionSubsystem>();
	FString Error;
	if (TestTrue(TEXT("new target roster"), Expedition->StartNewGame(*Main->BattlefieldConfig, Error)))
	{
		TestEqual(TEXT("paid additional hire"), Expedition->GetHirePrice(), 100);
		TArray<FGuid> Party; for (const auto& Hero : Expedition->GetHeroes()) { Party.Add(Hero.HeroId); }
		if (TestTrue(TEXT("start target expedition"), Expedition->StartExpedition(Party, *Main->ExpeditionDefinition, Error)))
		{
			World.GetGrid()->BuildFromConfig(Main->BattlefieldConfig);
			if (TestTrue(TEXT("start authored floor"), Expedition->StartFloor(*World.GetBattle(), Main->FloorDefinition, World.GetGrid(), Error)))
			{
				TestEqual(TEXT("three runtime heroes"), World.GetBattle()->GetHeroes().Num(), 3);
				for (auto* Hero : World.GetBattle()->GetHeroes())
				{
					TestEqual(TEXT("one runtime ability"), Hero->Abilities.Num(), 1);
					TestNotNull(TEXT("runtime hero mesh"), Hero->Mesh->GetSkeletalMeshAsset());
				}
			}
		}
	}
	World.Destroy(); Instance->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTargetProgressionPresentation, "Dungeon.TargetProgression.ModelsAndBindWidget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTargetProgressionPresentation::RunTest(const FString&)
{
	for (const auto& Name : {TEXT("HeroUnit_Knight"), TEXT("HeroUnit_Ranger"), TEXT("HeroUnit_Mage"),
		TEXT("MonsterUnit_SkeletonMinion"), TEXT("MonsterUnit_SkeletonWarrior"), TEXT("MonsterUnit_SkeletonMage")})
	{
		const FString Path = FString(TEXT("/Game/Units/BP_")) + Name + TEXT(".BP_") + Name + TEXT("_C");
		auto* Class = LoadClass<ADungeonUnit>(nullptr, *Path);
		if (!TestNotNull(TEXT("unit Blueprint"), Class)) { continue; }
		const auto* Unit = Class->GetDefaultObject<ADungeonUnit>();
		TestNotNull(Path + TEXT(" mesh"), Unit->Mesh->GetSkeletalMeshAsset());
		TestNotNull(Path + TEXT(" health bar class"), Unit->HealthBar->GetWidgetClass().Get());
		for (int32 I = 0; I < Unit->Mesh->GetNumMaterials(); ++I) { TestNotNull(TEXT("model material"), Unit->Mesh->GetMaterial(I)); }
	}
	FBattleTestWorld World; World.Create();
	auto* PC = World.GetWorld()->SpawnActorDeferred<APlayerController>(APlayerController::StaticClass(), FTransform::Identity);
	TStrongObjectPtr<ULocalPlayer> Player(NewObject<ULocalPlayer>(GEngine));
	PC->Player = Player.Get(); Player->PlayerController = PC; PC->SetAsLocalPlayerController(); World.GetWorld()->AddController(PC);
	int32 Bindings = 0;
	for (const auto& Name : {TEXT("AbilityButton"), TEXT("BattleHUD"), TEXT("BattleResult"), TEXT("HealthPips"),
		TEXT("HeroCard"), TEXT("HeroPanel"), TEXT("SquadPanel"), TEXT("TileLabel"), TEXT("UnitHealthBar"),
		TEXT("UnitTooltip"), TEXT("Menu/WBP_MainMenu"), TEXT("Menu/WBP_MenuSettings")})
	{
		FString Asset = FString(Name).StartsWith(TEXT("Menu/")) ? FString(TEXT("/Game/UI/")) + Name : FString(TEXT("/Game/UI/WBP_")) + Name;
		auto* Class = LoadClass<UUserWidget>(nullptr, *(Asset + TEXT(".") + FPaths::GetCleanFilename(Asset) + TEXT("_C")));
		if (!TestNotNull(Asset, Class)) { continue; }
		TStrongObjectPtr<UUserWidget> Widget(CreateWidget<UUserWidget>(PC, Class));
		if (!TestNotNull(TEXT("initialized widget"), Widget.Get())) { continue; }
		for (TFieldIterator<FObjectPropertyBase> It(Class); It; ++It)
		{
			if (!It->HasMetaData(TEXT("BindWidget"))) { continue; }
			++Bindings;
			UObject* Bound = It->GetObjectPropertyValue_InContainer(Widget.Get());
			TestNotNull(Asset + TEXT(".") + It->GetName(), Bound);
			if (Bound) { TestTrue(TEXT("binding type"), Bound->IsA(It->PropertyClass)); }
		}
	}
	TestTrue(TEXT("required widget bindings were inspected"), Bindings >= 50);
	AddInfo(FString::Printf(TEXT("Verified %d required BindWidget properties."), Bindings));
	World.Destroy();
	return true;
}
#endif
