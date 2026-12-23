#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisAmbience.generated.h"

class UAudioComponent;
class USoundBase;

UENUM(BlueprintType)
enum class ECrisisAmbienceTime : uint8
{
	Always,
	Before,      // an ordinary day, until something happens
	After,       // from the first danger on
	Alarm        // while the fire alarm sounds
};

/** A sound that belongs to a place: music, hum, a telephone, birds. Mains sounds die with the electricity. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisAmbience : public AActor
{
	GENERATED_BODY()

public:
	ACrisisAmbience();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") TObjectPtr<USoundBase> Sound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") float Volume = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") float InnerRadius = 200.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") float Falloff = 1500.f;
	/** Walls and doors muffle the sound. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") bool bOccluded = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") bool bMains = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") ECrisisAmbienceTime Time = ECrisisAmbienceTime::Always;
	/** Seconds between single sounds; 0 = plays without a break. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") float EveryMin = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ambience") float EveryMax = 0.f;
	/** Test view: is it meant to sound now? */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ambience") bool bOn = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ambience") int32 Played = 0;

private:
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Audio;
	UPROPERTY(Transient) TObjectPtr<class ACrisisDangerSystem> Danger;
	UPROPERTY(Transient) TObjectPtr<class ACrisisEarthquakeController> Quake;
	float Wait = 0.f;
};
