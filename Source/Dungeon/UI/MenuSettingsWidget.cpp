#include "UI/MenuSettingsWidget.h"

#include "Audio/DungeonAudioSubsystem.h"
#include "Components/Button.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "InputCoreTypes.h"

void UMenuSettingsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (MasterSlider) MasterSlider->OnValueChanged.AddUniqueDynamic(this, &UMenuSettingsWidget::OnMasterChanged);
	if (MusicSlider) MusicSlider->OnValueChanged.AddUniqueDynamic(this, &UMenuSettingsWidget::OnMusicChanged);
	if (SFXSlider) SFXSlider->OnValueChanged.AddUniqueDynamic(this, &UMenuSettingsWidget::OnSFXChanged);
	if (UISlider) UISlider->OnValueChanged.AddUniqueDynamic(this, &UMenuSettingsWidget::OnUIChanged);
	if (AmbienceSlider) AmbienceSlider->OnValueChanged.AddUniqueDynamic(this, &UMenuSettingsWidget::OnAmbienceChanged);
	if (ResetButton) ResetButton->OnClicked.AddUniqueDynamic(this, &UMenuSettingsWidget::OnResetClicked);
	if (BackButton) BackButton->OnClicked.AddUniqueDynamic(this, &UMenuSettingsWidget::CloseSettings);
	RefreshVolumes();
}

void UMenuSettingsWidget::NativeDestruct()
{
	SaveVolumes();
	Super::NativeDestruct();
}

void UMenuSettingsWidget::FocusBackButton()
{
	if (BackButton) BackButton->SetKeyboardFocus();
}

void UMenuSettingsWidget::CloseSettings()
{
	SaveVolumes();
	UDungeonAudioSubsystem::Play(this, EDungeonSound::UICancel);
	OnClosed.Broadcast();
}

UDungeonAudioSubsystem* UMenuSettingsWidget::GetAudioSubsystem() const
{
	UGameInstance* Instance = GetGameInstance();
	return Instance ? Instance->GetSubsystem<UDungeonAudioSubsystem>() : nullptr;
}

void UMenuSettingsWidget::SaveVolumes()
{
	if (UDungeonAudioSubsystem* Audio = GetAudioSubsystem()) Audio->SaveVolumes();
}

void UMenuSettingsWidget::SetVolumeDisplay(float Value, USlider* Slider, UTextBlock* ValueLabel)
{
	TGuardValue<bool> Guard(bUpdatingControls, true);
	const float Volume = FMath::Clamp(Value, 0.f, 1.f);
	if (Slider) Slider->SetValue(Volume);
	if (ValueLabel)
	{
		FNumberFormattingOptions Format;
		Format.SetMaximumFractionalDigits(0);
		Format.SetMinimumFractionalDigits(0);
		ValueLabel->SetText(FText::AsPercent(Volume, &Format));
	}
}

void UMenuSettingsWidget::RefreshVolumes()
{
	const UDungeonAudioSubsystem* Audio = GetAudioSubsystem();
	const auto Refresh = [this, Audio](EDungeonAudioChannel Channel, USlider* Slider, UTextBlock* ValueLabel)
	{
		SetVolumeDisplay(Audio ? Audio->GetVolume(Channel) : 1.f, Slider, ValueLabel);
	};
	Refresh(EDungeonAudioChannel::Master, MasterSlider, MasterValue);
	Refresh(EDungeonAudioChannel::Music, MusicSlider, MusicValue);
	Refresh(EDungeonAudioChannel::SFX, SFXSlider, SFXValue);
	Refresh(EDungeonAudioChannel::UI, UISlider, UIValue);
	Refresh(EDungeonAudioChannel::Ambience, AmbienceSlider, AmbienceValue);
}

void UMenuSettingsWidget::SetChannelVolume(EDungeonAudioChannel Channel, float Value, USlider* Slider, UTextBlock* ValueLabel)
{
	if (bUpdatingControls) return;
	const float Volume = FMath::Clamp(Value, 0.f, 1.f);
	if (UDungeonAudioSubsystem* Audio = GetAudioSubsystem()) Audio->SetVolume(Channel, Volume);
	SetVolumeDisplay(Volume, Slider, ValueLabel);
}

void UMenuSettingsWidget::OnMasterChanged(float Value)
{
	SetChannelVolume(EDungeonAudioChannel::Master, Value, MasterSlider, MasterValue);
}

void UMenuSettingsWidget::OnMusicChanged(float Value)
{
	SetChannelVolume(EDungeonAudioChannel::Music, Value, MusicSlider, MusicValue);
}

void UMenuSettingsWidget::OnSFXChanged(float Value)
{
	SetChannelVolume(EDungeonAudioChannel::SFX, Value, SFXSlider, SFXValue);
}

void UMenuSettingsWidget::OnUIChanged(float Value)
{
	SetChannelVolume(EDungeonAudioChannel::UI, Value, UISlider, UIValue);
}

void UMenuSettingsWidget::OnAmbienceChanged(float Value)
{
	SetChannelVolume(EDungeonAudioChannel::Ambience, Value, AmbienceSlider, AmbienceValue);
}

void UMenuSettingsWidget::OnResetClicked()
{
	if (UDungeonAudioSubsystem* Audio = GetAudioSubsystem()) Audio->ResetVolumes();
	RefreshVolumes();
	UDungeonAudioSubsystem::Play(this, EDungeonSound::UIConfirm);
}

FReply UMenuSettingsWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	if (KeyEvent.GetKey() == EKeys::Escape || KeyEvent.GetKey() == EKeys::Gamepad_FaceButton_Right)
	{
		CloseSettings();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, KeyEvent);
}
