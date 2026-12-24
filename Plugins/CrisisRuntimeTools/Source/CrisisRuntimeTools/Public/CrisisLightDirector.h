#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisLightDirector.generated.h"

class USkyLightComponent;
class USpotLightComponent;

/** Shadows where the player is: only the ceiling lights around the head cast them. The soft ambient light sinks in rooms without electricity. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisLightDirector : public AActor
{
	GENERATED_BODY()

public:
	ACrisisLightDirector();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Light") int32 Casters = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Light") float Reach = 1100.f;
	/** Share of the ambient light that stays in the dark. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Light") float DarkAmbient = 0.3f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Light") int32 CastingNow = 0;

private:
	UPROPERTY(Transient) TArray<TObjectPtr<USpotLightComponent>> Lamps;
	UPROPERTY(Transient) TObjectPtr<USkyLightComponent> Sky;
	UPROPERTY(Transient) TObjectPtr<class ACrisisDangerSystem> Danger;
	UPROPERTY(Transient) TObjectPtr<class ACrisisEarthquakeController> Quake;
	UPROPERTY(Transient) TObjectPtr<class UMaterialParameterCollection> Shades;
	float SkyFull = 1.f, Ambient = 0.f, SkyNow = 1.f, Think = 0.f;
	bool bSmoky = false;
};
