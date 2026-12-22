#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MenuSettingsWidget.generated.h"

class UButton;
class USlider;
class UTextBlock;
class UDungeonAudioSubsystem;
enum class EDungeonAudioChannel : uint8;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnMenuSettingsClosed);

// Set the layout in WBP_MenuSettings.
UCLASS(Abstract, Blueprintable)
class DUNGEON_API UMenuSettingsWidget : public UUserWidget
{

	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Menu")
	FOnMenuSettingsClosed OnClosed;

	UFUNCTION(BlueprintCallable, Category = "Menu")
	void FocusBackButton();

	UFUNCTION(BlueprintCallable, Category = "Menu")
	void CloseSettings();

	UFUNCTION(BlueprintCallable, Category = "Menu|Audio")
	void RefreshVolumes();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<USlider> MasterSlider;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<USlider> MusicSlider;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<USlider> SFXSlider;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<USlider> UISlider;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<USlider> AmbienceSlider;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<UTextBlock> MasterValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<UTextBlock> MusicValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<UTextBlock> SFXValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<UTextBlock> UIValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu|Audio")
	TObjectPtr<UTextBlock> AmbienceValue;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
	TObjectPtr<UButton> ResetButton;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
	TObjectPtr<UButton> BackButton;

private:
	UDungeonAudioSubsystem* GetAudioSubsystem() const;
	void SaveVolumes();
	void SetChannelVolume(EDungeonAudioChannel Channel, float Value, USlider* Slider, UTextBlock* ValueLabel);
	void SetVolumeDisplay(float Value, USlider* Slider, UTextBlock* ValueLabel);
	bool bUpdatingControls = false;

	UFUNCTION()
	void OnMasterChanged(float Value);

	UFUNCTION()
	void OnMusicChanged(float Value);

	UFUNCTION()
	void OnSFXChanged(float Value);

	UFUNCTION()
	void OnUIChanged(float Value);

	UFUNCTION()
	void OnAmbienceChanged(float Value);

	UFUNCTION()
	void OnResetClicked();
};
