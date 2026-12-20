#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Abilities/AbilityParams.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/MoveAction.h"
#include "Battle/UseAbilityAction.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/BattlePlayerController.h"
#include "Data/AbilityDefinition.h"
#include "Data/UnitDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Grid/DungeonGridActor.h"
#include "HighResScreenshot.h"
#include "Input/BattleSelectionComponent.h"
#include "Progression/HeroProgressionConfig.h"
#include "Save/DungeonSaveGame.h"
#include "UI/ExpeditionFlowWidget.h"
#include "Units/HeroUnit.h"

namespace Anim02
{
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		auto* World = GEngine->GameViewport->GetWorld();
		auto* Battle = World->GetSubsystem<UBattleSubsystem>();
		if (FPlatformTime::Seconds() - Start > 100) { Test->AddError(TEXT("Timeout")); return true; }
		if (World->GetTimeSeconds() < Next) return false;
		Next = World->GetTimeSeconds() + .12;
		if (!Battle->IsPlayerTurn())
		{
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UExpeditionFlowWidget::StaticClass());
			if (Widgets.Num()) CastChecked<UExpeditionFlowWidget>(Widgets[0])->HandleAction(EExpeditionUIAction::Depart);
			Next += .8;
			return false;
		}
		const TCHAR* Cases[] = {TEXT("ShieldBash"), TEXT("Lunge"), TEXT("MagicProjectile"), TEXT("ForceSweep"),
			TEXT("HeavyStrike"), TEXT("Hook"), TEXT("PreciseStrike"), TEXT("Impulse"), TEXT("Fireball")};
		const FName Id(Cases[Index]);
		const bool Object = Id == TEXT("Fireball");
		auto* Selection = CastChecked<ABattlePlayerController>(World->GetFirstPlayerController())->Selection.Get();
		auto* Grid = Battle->GetGrid();
		if (!Stage)
		{
			FString Error;
			if (!Save)
			{
				Save.Reset(NewObject<UDungeonSaveGame>());
				if (!Battle->CaptureSave(*Save, Error)) { Test->AddError(Error); return true; }
			}
			else if (!Battle->RestoreSave(*Save, Grid, Error)) { Test->AddError(Error); return true; }
			for (auto Unit : Battle->GetUnits())
			{
				if (auto* H = Cast<AHeroUnit>(Unit))
				{
					if (H->Definition->Progression->FindAbility(Id)) Hero = H;
				}
				else if (Unit->Health == 3) Enemy = Unit;
			}
			if (!Test->TestTrue(TEXT("Actors"), Hero.IsValid() && Enemy.IsValid())) return true;
			const auto& Entry = Hero->Definition->Progression->FindAbility(Id)->Ability;
			// Equip the catalog entry in the disposable projection only.
			Hero->Abilities[0].Ability = FAbilityParams::Resolve(Entry.Ability, Entry.Overrides, Entry.Level);
			const int32 Range = Object ? 2 : Hero->Abilities[0].Ability.Targeting.MaxRange;
			bool Ready = false;
			for (int32 Y : {6, 3, 1, 4, 2, 5})
			{
				const FIntPoint From = Object ? FIntPoint(4,2) : FIntPoint(1,Y);
				Target = Object ? FIntPoint(4,4) : From + FIntPoint(Range,0);
				if (Hero->GridPosition != From && !Battle->MoveUnitInternal(Hero.Get(), From)) continue;
				if (!Object && Enemy->GridPosition != Target && !Battle->MoveUnitInternal(Enemy.Get(), Target)) continue;
				FAbilityOutcome Preview;
				if (Battle->PreviewAbility(Hero.Get(), 0, Target, Preview) && Preview.Cast.TargetPoint == Target)
				{
					Ready = true;
					break;
				}
			}
			if (!Test->TestTrue(Id.ToString(), Ready && Battle->FindObjectById(2))) return true;
			Selection->SelectHeroFromCard(Hero.Get());
			Selection->SelectAbility(0);
			Test->TestTrue(TEXT("Aiming"), Selection->GetState() == ESelectionState::Aiming);
			Next += .4;
		}
		auto Clip = [&]() { return GetNameSafe(Hero->Mesh->GetSingleNodeInstance()->GetCurrentAsset()); };
		auto HP = [&]() { return Object ? Battle->FindObjectById(2)->Health : Enemy->Health; };
		if (Stage == 2)
		{
			Selection->HandleCancel();
			Test->TestTrue(TEXT("Cancelled"), Hero->CanAct() && Clip() == TEXT("AS_Hero_Idle_A") &&
				Selection->GetState() == ESelectionState::HeroSelected);
			Expected = HP();
		}
		if (Stage == 3)
		{
			auto* Use = NewObject<UUseAbilityAction>();
			Use->Unit = Hero.Get();
			Use->AbilityIndex = 0;
			Use->SelectedTile = Target;
			FAbilityOutcome Preview;
			if (!Test->TestTrue(TEXT("Preview"), Battle->PreviewAbility(Hero.Get(), 0, Target, Preview))) return true;
			for (const auto& Event : Preview.Events)
				if (Event.Type == EAbilityEventType::Damage && Event.GetTarget().Id == (Object ? 2 : Enemy->UnitId)
					&& Event.GetTarget().Kind == (Object ? EBattleTargetKind::Object : EBattleTargetKind::Unit)) Expected -= Event.Amount;
			if (!Test->TestTrue(TEXT("Use"), Battle->TryExecute(Use) == EBattleActionResult::Success)) return true;
			Test->TestEqual(TEXT("Contact"), Clip(), FString(TEXT("AS_Hero_")) + Id.ToString());
			Test->AddInfo(FString::Printf(TEXT("%s target %s HP %d"), *Id.ToString(), *Target.ToString(), HP()));
			Next = World->GetTimeSeconds();
		}
		if (Stage >= 3) Test->TestEqual(TEXT("Once"), HP(), Expected);
		if (Stage == 4)
		{
			const FVector Direction = (Grid->GridToWorld(Target) - Grid->GridToWorld(Hero->GridPosition)).GetSafeNormal();
			Test->TestTrue(TEXT("Facing target"), Hero->Mesh->GetRightVector().Dot(Direction) > .99);
			int32 Equipment = 0;
			bool bMarked = false;
			for (auto* Part : TInlineComponentArray<UStaticMeshComponent*>(Hero.Get()))
			{
				if (!Part->IsVisible()) continue;
				if (Part->GetFName() == TEXT("ContactTile"))
					bMarked = Part->GetComponentLocation().Equals(Grid->GridToWorld(Target) + FVector(0,0,3), .1);
				if (Part->GetAttachParent() == Hero->Mesh)
				{
					++Equipment;
					Test->TestTrue(TEXT("Grip"), Part->GetStaticMesh() && Part->GetComponentLocation().Equals(
						Hero->Mesh->GetSocketLocation(Part->GetAttachSocketName()), .1));
				}
			}
			const FName ClassId = Hero->Definition->Progression->ClassId;
			Test->TestTrue(TEXT("Impact tile"), bMarked);
			Test->TestEqual(TEXT("Equipment"), Equipment, ClassId == TEXT("Knight") ? 2 : ClassId == TEXT("Rogue") ? 1 : 0);
		}
		if (Stage == 5)
		{
			if (!Index) Selection->HandleCancel();
			else Next += .65;
		}
		if (Stage == 6)
		{
			Test->TestEqual(TEXT("Idle"), Clip(), FString(TEXT("AS_Hero_Idle_A")));
			Test->TestFalse(TEXT("Spent"), Hero->CanAct());
			auto* Move = NewObject<UMoveAction>();
			Move->Unit = Hero.Get();
			TArray<FIntPoint> Neighbors;
			Grid->GetModel().GetNeighbors4(Hero->GridPosition, Neighbors);
			bool Moved = false;
			for (auto Tile : Neighbors)
			{
				Move->Target = Tile;
				if (Battle->TryExecute(Move) == EBattleActionResult::Success) { Moved = true; break; }
			}
			Test->TestTrue(TEXT("Next move"), Moved);
			Stage = 0;
			return ++Index == UE_ARRAY_COUNT(Cases);
		}
		if (Stage)
		{
			const FString File = FString::Printf(TEXT("Screenshots/ANIM-02/%d/%s-%d.png"),
				GEngine->GameViewport->Viewport->GetSizeXY().X, Cases[Index], Stage);
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / File, true, false);
		}
		++Stage;
		return false;
	}
private:
	FAutomationTestBase* Test;
	TStrongObjectPtr<UDungeonSaveGame> Save;
	TWeakObjectPtr<AHeroUnit> Hero;
	TWeakObjectPtr<ADungeonUnit> Enemy;
	FIntPoint Target;
	int32 Stage = 0, Index = 0, Expected = 0;
	double Start = FPlatformTime::Seconds(), Next = 0;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnim02, "Dungeon.Art.HeroActions", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FAnim02::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave"))) return false;
	ADD_LATENT_AUTOMATION_COMMAND(Anim02::FCapture(this));
	return true;
}
#endif
