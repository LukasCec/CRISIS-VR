#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CrisisComfort.generated.h"

class APawn;
class UInputAction;

/** Darkens the edges of the view while the player glides or turns with the stick. */
UCLASS()
class UCrisisComfortShade : public UCameraModifier
{
	GENERATED_BODY()

public:
	virtual void ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings) override;

	float Strength = 0.f;
};

/**
 * Comfort choices of the headset player: turning in steps, darker edges during artificial movement and playing seated.
 * They are changed in the settings of the main menu and kept in GameUserSettings.ini.
 */
UCLASS()
class CRISISRUNTIMETOOLS_API UCrisisComfort : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Comfort") static bool IsStepTurn();
	UFUNCTION(BlueprintPure, Category = "Comfort") static bool IsShade();
	UFUNCTION(BlueprintPure, Category = "Comfort") static bool IsSeated();
	/** 0 turning in steps, 1 darker edges, 2 seated. */
	UFUNCTION(BlueprintCallable, Category = "Comfort") static void Toggle(int32 Which);
	/** Turns the player on the spot around the head, not around the middle of the play area. */
	UFUNCTION(BlueprintCallable, Category = "Comfort") static void TurnAroundHead(APawn* Pawn, float Degrees);

	/** Strength of the darker edges right now, 0 to 1. */
	UPROPERTY(BlueprintReadOnly, Category = "Comfort") float ShadeNow = 0.f;
	/** Height added to a seated player, cm. */
	UPROPERTY(BlueprintReadOnly, Category = "Comfort") float SeatNow = 0.f;

private:
	void OnTick(UWorld* World, ELevelTick Type, float Dt);
	void UpdateLabels(UWorld* World) const;

	UPROPERTY() TObjectPtr<const UInputAction> TurnAction;
	UPROPERTY() TObjectPtr<const UInputAction> DuckAction;

	TWeakObjectPtr<APawn> Known;
	FDelegateHandle Handle;
	float SmoothRate = 90.f;       // the turning speed the player chose, while turning in steps is on
	float OriginZ = 0.f;
	bool bTurnReady = true, bDuckReady = true, bDucked = false;
};
