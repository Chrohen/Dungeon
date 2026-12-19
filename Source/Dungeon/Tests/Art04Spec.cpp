#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Animation/AnimSequence.h"
#include "Battle/BattleSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ScrollBox.h"
#include "EngineUtils.h"
#include "Objectives/ObjectiveObject.h"
#include "Components/SkeletalMeshComponent.h"
#include "Data/UnitDefinition.h"
#include "Engine/Texture2D.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Grid/DungeonGridActor.h"
#include "HighResScreenshot.h"
#include "ShaderCompiler.h"
#include "UI/ExpeditionFlowWidget.h"
#include "Units/HeroUnit.h"
#include "Units/UnitHealthBarComponent.h"

namespace Art04
{
class FCapture : public IAutomationLatentCommand
{
public:
	explicit FCapture(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - Start > 120) { Test->AddError(TEXT("Hero capture timeout")); return true; }
		if (Now < Next || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) return false;
		Next = Now + 1.5;
		if (!Pending.IsEmpty())
		{
			FScreenshotRequest::RequestScreenshot(Pending, true, false);
			Pending.Reset();
			return false;
		}
		UWorld* World = GEngine->GameViewport->GetWorld();
		auto* Battle = World->GetSubsystem<UBattleSubsystem>();
		auto* PC = World->GetFirstPlayerController();
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots/ART-04");
		if (Stage == 0)
		{
			Pending = Dir / TEXT("town.png");
			++Stage;
			return false;
		}
		if (Stage == 1 && !Battle->IsPlayerTurn())
		{
			TArray<UUserWidget*> Flows;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Flows, UExpeditionFlowWidget::StaticClass());
			if (!Flows.IsEmpty() && !bCapturedHire)
			{
				Flows[0]->WidgetTree->ForEachWidget([](UWidget* Widget)
				{
					if (auto* Scroll = Cast<UScrollBox>(Widget)) Scroll->ScrollToEnd();
				});
				bCapturedHire = true;
				Pending = Dir / TEXT("hire.png");
				return false;
			}
			if (!Flows.IsEmpty()) CastChecked<UExpeditionFlowWidget>(Flows[0])->HandleAction(EExpeditionUIAction::Depart);
			return false;
		}
		if (Stage == 8) return true;
		const auto Heroes = Battle->GetHeroes();
		if (!Test->TestEqual(TEXT("Party"), Heroes.Num(), 3)) return true;
		PC->SetActorTickEnabled(false);
		const TCHAR* Shots[] = {TEXT("battle"), TEXT("front"), TEXT("side"), TEXT("back"), TEXT("hit"), TEXT("death"), TEXT("result")};
		Pending = Dir / (FString(Shots[Stage-1]) + TEXT(".png"));
		// Keep objective labels out of the lineup in this disposable world.
		if (Stage == 2 || Stage == 7)
		{
			for (TActorIterator<AObjectiveObject> It(World); It; ++It) It->SetActorHiddenInGame(Stage == 2);
		}
		for (int32 I = 0; I < Heroes.Num(); ++I)
		{
			auto* Hero = Heroes[I];
			auto* Mesh = Hero->Mesh.Get();
			if (Stage == 1)
			{
				const TCHAR* Models[] = {TEXT("Knight"), TEXT("Ranger"), TEXT("Mage")};
				const TCHAR* Classes[] = {TEXT("Knight"), TEXT("Rogue"), TEXT("Mage")};
				const FString Model = Models[I];
				Test->TestEqual(TEXT("Target"), Hero->Definition->GetName(), FString::Printf(TEXT("DA_Hero_%s_Target"), Classes[I]));
				Test->TestEqual(TEXT("Blueprint"), Hero->GetClass()->GetName(), TEXT("BP_HeroUnit_") + Model + TEXT("_C"));
				Test->TestEqual(TEXT("Portrait"), GetNameSafe(Hero->Definition->Icon.Get()), TEXT("T_Portrait_") + Model);
				Test->TestTrue(TEXT("Floor"), FMath::IsNearlyEqual(Mesh->GetComponentLocation().Z, Battle->GetGrid()->GridToWorld(Hero->GridPosition).Z));
				Test->TestTrue(TEXT("Idle playing"), Mesh->IsPlaying());
				Test->TestTrue(TEXT("Grip bones"), Mesh->DoesSocketExist(TEXT("handslot_l")) && Mesh->DoesSocketExist(TEXT("handslot_r")));
				Test->TestTrue(TEXT("Scale"), Mesh->GetRelativeScale3D().Equals(FVector(.7275), .0001));
				Test->TestTrue(TEXT("HP anchor"), Hero->HealthBar->GetAttachParent() == Hero->GetRootComponent() && Hero->HealthBar->IsVisible());
				Test->TestNotNull(TEXT("Material"), Mesh->GetMaterial(0));
				Test->AddInfo(FString::Printf(TEXT("%s mesh %s HP %s"), *Hero->GetName(), *Mesh->GetComponentLocation().ToString(), *Hero->HealthBar->GetComponentLocation().ToString()));
				continue;
			}
			const FRotator View = PC->PlayerCameraManager->GetCameraRotation();
			const FVector Right = FRotator(0, View.Yaw, 0).RotateVector(FVector::RightVector);
			const FVector Floor = (Battle->GetGrid()->GridToWorld({3,3}) + Battle->GetGrid()->GridToWorld({4,4})) * .5 - Right * 245.;
			Hero->SetActorLocation(Floor + Right * ((I-1)*160.) + FVector(0,0,90));
			Hero->SetActorRotation(FRotator(0, View.Yaw + 90 + (Stage == 3 ? 90 : Stage == 4 ? 180 : 0), 0));
			if (Stage == 5 || Stage == 6)
			{
				auto* Clip = LoadObject<UAnimSequence>(nullptr, Stage == 5 ? TEXT("/Game/Art/Heroes/AS_Hero_Hit_A.AS_Hero_Hit_A") : TEXT("/Game/Art/Heroes/AS_Hero_Death_A.AS_Hero_Death_A"));
				if (!Test->TestNotNull(TEXT("Clip"), Clip)) return true;
				Mesh->PlayAnimation(Clip, false);
				Mesh->SetPosition(Stage == 5 ? .16f : .79f, false);
				Mesh->Stop();
				if (Stage == 6) Hero->HealthBar->SetVisibility(false);
			}
			if (Stage == 7) { Hero->SetHealth(0); Hero->MarkDead(); }
		}
		if (Stage == 7) Battle->CheckBattleEnd();
		++Stage;
		return false;
	}
private:
	FAutomationTestBase* Test;
	double Start = FPlatformTime::Seconds(), Next = 0;
	int32 Stage = 0;
	bool bCapturedHire = false;
	FString Pending;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArt04, "Dungeon.Art.Heroes", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FArt04::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave")))
	{
		AddError(TEXT("Use L_Battle -game -DungeonNoSave with rendering"));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(Art04::FCapture(this));
	return true;
}
#endif
