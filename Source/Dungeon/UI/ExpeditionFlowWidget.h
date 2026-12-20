#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "ExpeditionFlowWidget.generated.h"

class UExpeditionFlowWidget;
class UUnitDefinition;
class UVerticalBox;
class UPanelWidget;
class UTextBlock;
class UFloorDefinition;

UENUM()
enum class EExpeditionUIAction : uint8 { Inspect, Hire, Move, Depart, ConfirmDeparture, CancelDeparture, Progression };

// Carries a stable record ID, never a battle actor or roster index.
UCLASS()
class UExpeditionChoiceButton : public UButton
{
	GENERATED_BODY()
public:
	UPROPERTY() TObjectPtr<UExpeditionFlowWidget> OwnerPanel;
	UPROPERTY() FGuid HeroId;
	UPROPERTY() TObjectPtr<UUnitDefinition> HireClass;
	EExpeditionUIAction Action = EExpeditionUIAction::Inspect;
	UFUNCTION() void Choose();
};

// Native UMG tree; no Blueprint bindings or art assets are required.
UCLASS()
class DUNGEON_API UExpeditionFlowWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void ShowTown();
	void ShowPreparation();
	void HandleAction(EExpeditionUIAction Action, const FGuid& Id = FGuid(), UUnitDefinition* HireClass = nullptr);
	FGuid GetInspectedHeroId() const { return InspectedHeroId; }
protected:
	virtual void NativeOnInitialized() override;
private:
	void Refresh();
	void Show(bool bTown);
	void BuildTown();
	void BuildPreparation();
	void Depart();
	UFloorDefinition* GetFirstFloor() const;
	UTextBlock* Text(UPanelWidget* Parent, const FString& Value, bool bHeading = false);
	UVerticalBox* Panel(UPanelWidget* Parent);
	UExpeditionChoiceButton* Button(UPanelWidget* Parent, const FString& Caption, EExpeditionUIAction Action,
		bool bEnabled = true, const FString& Reason = FString(), const UUnitDefinition* Portrait = nullptr);
	void HeroCard(UPanelWidget* Parent, const FGuid& Id);
	UPROPERTY() TObjectPtr<UVerticalBox> Rows;
	UPROPERTY() TObjectPtr<UExpeditionChoiceButton> StartButton;
	UPROPERTY() TObjectPtr<class UDungeonButtonHost> StartHost;
	FGuid InspectedHeroId;
	bool bTownScreen = true;
	bool bConfirmingDeparture = false;
	bool bProcessing = false;
	FString PartyError, HireError, DepartureError;
};
