#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "DungeonAudioSubsystem.generated.h"

class UAudioComponent;
class USoundWave;
class USoundClass;
class USoundMix;

UENUM(BlueprintType)
enum class EDungeonAudioChannel : uint8
{
	Master, Music, SFX, UI, Ambience
};

UENUM(BlueprintType)
enum class EDungeonSound : uint8
{
	Footsteps, Swing, Impact, Block, UndeadDeath, HeroDeath, MagicPrepare, MagicSpell, NewWave, Mark, OpenDungeon,
	ObjectImpact, WaveWarning, Evacuation, UISelect, UIClick, UIConfirm, UICancel, UIReject
};

UENUM(BlueprintType)
enum class EDungeonAudioScene : uint8
{
	Silent, Preparation, Battle, Result
};

// Audio preferences belong to the player, not to a particular expedition.
UCLASS()
class DUNGEON_API UDungeonAudioSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category="Dungeon|Audio")
	float GetVolume(EDungeonAudioChannel Channel) const;

	UFUNCTION(BlueprintCallable, Category="Dungeon|Audio")
	void SetVolume(EDungeonAudioChannel Channel, float Value);

	UFUNCTION(BlueprintCallable, Category="Dungeon|Audio")
	void ResetVolumes();

	UFUNCTION(BlueprintCallable, Category="Dungeon|Audio")
	void SaveVolumes();

	UFUNCTION(BlueprintCallable, Category="Dungeon|Audio", meta=(WorldContext="WorldContextObject"))
	static void Play(const UObject* WorldContextObject, EDungeonSound Sound);

	UFUNCTION(BlueprintCallable, Category="Dungeon|Audio", meta=(WorldContext="WorldContextObject"))
	static void SetScene(const UObject* WorldContextObject, EDungeonAudioScene Scene);

private:
	void LoadVolumes();
	void ApplyMix(UWorld* World);
	void ReleaseWorld(UWorld* World, bool bSessionEnded, bool bCleanupResources);
	void PlayClip(UWorld* World, EDungeonSound Sound);
	void ChangeScene(UWorld* World, EDungeonAudioScene Scene);
	void UpdateLoop(UWorld* World, TObjectPtr<UAudioComponent>& Component, USoundWave* Wave, float Target);

	UPROPERTY(Transient)
	TMap<EDungeonAudioChannel, TObjectPtr<USoundClass>> Classes;

	UPROPERTY(Transient)
	TObjectPtr<USoundMix> Mix;

	UPROPERTY(Transient)
	TMap<EDungeonSound, TObjectPtr<USoundWave>> Clips;

	UPROPERTY(Transient)
	TObjectPtr<USoundWave> Music;

	UPROPERTY(Transient)
	TObjectPtr<USoundWave> Ambience;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> MusicLoop;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AmbienceLoop;

	TWeakObjectPtr<UWorld> ActiveWorld;
	TMap<EDungeonAudioChannel, float> Volumes;
	TMap<EDungeonSound, double> LastPlayed;
	FString SettingsFile;
	bool bDirty = false;
	EDungeonAudioScene CurrentScene = EDungeonAudioScene::Silent;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FDungeonAudioSettingsTest;
#endif
};
