#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Styling/SlateTypes.h"
#include "DungeonUITheme.generated.h"

USTRUCT(BlueprintType)
struct DUNGEON_API FDungeonUIStyle
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Background = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Panel = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Raised = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Border = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Accent = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor OnAccent = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Text = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Secondary = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor HeroHP = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor MonsterHP = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Threat = FLinearColor::Transparent;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FLinearColor Area = FLinearColor::Transparent;

	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FSlateBrush Surface;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FSlateBrush Frame;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FSlateBrush SelectionFrame;

	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FSlateFontInfo Body;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FSlateFontInfo Caption;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FSlateFontInfo Heading;

	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FButtonStyle Primary;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FButtonStyle Standard;

	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FMargin PanelPadding;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	FMargin ButtonPadding;

	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	float MinButtonSize = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	float TransitionSeconds = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Dungeon|Theme")
	float Gap = 0.f;
};

UCLASS()
class DUNGEON_API UDungeonUITheme : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Pass UWidgetLayoutLibrary::GetViewportScale on construction and DPI changes.
	UFUNCTION(BlueprintPure, Category="Dungeon|Theme")
	static FDungeonUIStyle DarkFantasy(float ViewportScale = 1.f);
};
