#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/BattlePlayerController.h"
#include "Core/DungeonCollision.h"
#include "Data/UnitDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Grid/DungeonGridActor.h"
#include "HighResScreenshot.h"
#include "ImageUtils.h"
#include "Input/BattleSelectionComponent.h"
#include "ShaderCompiler.h"
#include "UI/ExpeditionFlowWidget.h"
#include "UI/UnitTooltipWidget.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

namespace Art05
{
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - Start > 120) { Test->AddError(TEXT("Skeleton capture timeout")); return true; }
		if (Now < Next || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) return false;
		Next = Now + 1.;
		if (!Pending.IsEmpty())
		{
			FScreenshotRequest::RequestScreenshot(Pending, true, false);
			Pending.Reset();
			return false;
		}
		if (Stage == 6)
		{
			Test->TestTrue(TEXT("Hidden after death clip"), Defeated.IsValid() && Defeated->IsHidden());
			const FString Path = FPaths::ProjectSavedDir() / TEXT("Screenshots/ART-05/wave");
			FImage Frame;
			if (!Test->TestTrue(TEXT("Wave capture"), FImageUtils::LoadImage(*(Path + TEXT(".png")), Frame)
				&& Frame.Format == ERawImageFormat::BGRA8)) return true;
			for (auto& Pixel : Frame.AsBGRA8())
			{
				const uint8 Y = FMath::RoundToInt(.2126*Pixel.R + .7152*Pixel.G + .0722*Pixel.B);
				Pixel = FColor(Y,Y,Y);
			}
			Test->TestTrue(TEXT("Save luma"), FImageUtils::SaveImageByExtension(*(Path + TEXT("-gray.png")), Frame));
			return true;
		}
		UWorld* World = GEngine->GameViewport->GetWorld();
		auto* Battle = World->GetSubsystem<UBattleSubsystem>();
		TArray<UUserWidget*> Widgets;
		if (!Battle->IsPlayerTurn())
		{
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UExpeditionFlowWidget::StaticClass());
			if (!Widgets.IsEmpty()) CastChecked<UExpeditionFlowWidget>(Widgets[0])->HandleAction(EExpeditionUIAction::Depart);
			return false;
		}
		auto* PC = CastChecked<ABattlePlayerController>(World->GetFirstPlayerController());
		PC->SetActorTickEnabled(false);
		const TCHAR* Shots[] = {TEXT("wave"), TEXT("Minion"), TEXT("Mage"), TEXT("Warrior"), TEXT("hit"), TEXT("death")};
		Pending = FPaths::ProjectSavedDir() / TEXT("Screenshots/ART-05") / (FString(Shots[Stage]) + TEXT(".png"));
		if (Stage == 0) { ++Stage; return false; }
		const FString Role = Shots[FMath::Min(Stage,3)];
		AMonsterUnit* Enemy = nullptr;
		for (auto Unit : Battle->GetUnits())
			if (Unit->GetClass()->GetName() == TEXT("BP_MonsterUnit_Skeleton") + Role + TEXT("_C"))
				Enemy = Cast<AMonsterUnit>(Unit);
		if (!Test->TestNotNull(Role, Enemy)) return true;
		auto* Mesh = Enemy->Mesh.Get();
		auto* Weapon = Enemy->Weapon.Get();
		const auto Tile = Enemy->GridPosition;
		if (Stage <= 3)
		{
			Test->TestEqual(TEXT("Target"), Enemy->Definition->GetName(), TEXT("DA_Monster_Skeleton") + Role + TEXT("_Target"));
			Test->TestEqual(TEXT("Model"), GetNameSafe(Mesh->GetSkeletalMeshAsset()), TEXT("Skeleton_") + Role);
			Test->TestTrue(TEXT("Idle"), Mesh->IsPlaying());
			Test->TestTrue(TEXT("Materials"), Mesh->GetMaterial(0) && Mesh->GetMaterial(1) && Weapon->GetMaterial(0) == Mesh->GetMaterial(0));
			const FVector Grip = Weapon->GetComponentTransform().InverseTransformPosition(Mesh->GetSocketLocation(TEXT("handslot_r")));
			Test->TestTrue(TEXT("Grip"), Mesh->DoesSocketExist(TEXT("handslot_r")) &&
				Weapon->GetAttachParent() == Mesh && Weapon->GetAttachSocketName() == TEXT("handslot_r") &&
				Grip.Size2D() < .1 && (Stage == 2 ? FMath::IsWithin(Grip.Z, -50., -30.) : FMath::Abs(Grip.Z) < .1));
			const TCHAR* Weapons[] = {TEXT("SM_Blade"), TEXT("SM_Staff"), TEXT("SM_Axe")};
			Test->TestEqual(TEXT("Weapon"), GetNameSafe(Weapon->GetStaticMesh()), FString(Weapons[Stage-1]));
			Test->AddInfo(Role + TEXT(" local grip ") + Grip.ToString());
		}
		else
		{
			// Stage a short line of fire, bypassing the turn economy in this disposable world.
			auto* Hero = Battle->GetHeroes().Last();
			if (Stage == 4)
			{
				for (FIntPoint Offset : {FIntPoint(1,0), FIntPoint(-1,0), FIntPoint(0,1), FIntPoint(0,-1)})
					if (Battle->MoveUnitInternal(Hero, Tile + Offset)) break;
			}
			FAbilityCast Shot;
			if (!Test->TestTrue(TEXT("Mage shot"), FAbilityRules::MakeCast(Battle->MakeSimState(), Hero->UnitId, Hero->GetAbilities()[0].Ability, Tile, Shot))) return true;
			Battle->ExecuteAbilityInternal(Hero, 0, Shot);
			Test->TestEqual(TEXT("Warrior HP"), Enemy->GetHealth(), Stage == 4 ? 2 : 1);
			if (Stage == 5)
			{
				Battle->ExecuteAbilityInternal(Hero, 0, Shot);
				Test->TestTrue(TEXT("Death"), !Enemy->IsAlive() && !Battle->GetGrid()->GetModel().IsOccupied(Tile));
				Defeated = Enemy;
			}
		}
		FVector2D Screen;
		FVector Origin, Direction;
		const FVector Aim = Stage == 5 ? Battle->GetGrid()->GridToWorld(Tile) : Enemy->GetActorLocation();
		if (!Test->TestTrue(TEXT("Camera ray"), PC->ProjectWorldLocationToScreen(Aim, Screen) &&
			PC->DeprojectScreenPositionToWorld(Screen.X, Screen.Y, Origin, Direction))) return true;
		FHitResult Hit;
		FCursorTarget Target;
		Target.bOnGrid = World->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * 100000., ECC_Grid)
			&& Battle->GetGrid()->WorldToGrid(Hit.ImpactPoint, Target.Tile);
		if (World->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * 100000., ECC_Unit))
			Target.Unit = Cast<ADungeonUnit>(Hit.GetActor());
		else if (const auto* Occupant = Battle->GetGrid()->GetModel().GetOccupant(Target.Tile))
			Target.Unit = Occupant->Unit;
		PC->Selection->HandleHover(Target);
		if (Stage == 5)
		{
			Test->TestTrue(TEXT("Free tile"), Target.bOnGrid && Target.Tile == Tile && !Target.Unit.IsValid());
			PC->Selection->HandleSelect(Target);
		}
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UUnitTooltipWidget::StaticClass(), false);
		if (!Test->TestEqual(TEXT("Tooltip count"), Widgets.Num(), 1)) return true;
		Test->TestTrue(TEXT("Tooltip target"), CastChecked<UUnitTooltipWidget>(Widgets[0])->GetUnit() == (Stage == 5 ? nullptr : Enemy));
		++Stage;
		return false;
	}
private:
	FAutomationTestBase* Test;
	TWeakObjectPtr<AMonsterUnit> Defeated;
	double Start = FPlatformTime::Seconds(), Next = 0;
	int32 Stage = 0;
	FString Pending;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArt05, "Dungeon.Art.Skeletons", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FArt05::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave")))
	{
		AddError(TEXT("Use L_Battle -game -DungeonNoSave with rendering"));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(Art05::FCapture(this));
	return true;
}
#endif

