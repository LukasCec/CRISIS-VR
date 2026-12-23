#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisCrowbar.generated.h"

class ACrisisDangerSystem;
class UCrisisDoorHandleComponent;
class UMaterialInterface;
class UStaticMeshComponent;
class UTextRenderComponent;

/** A crowbar on a wall plate. Held at the free edge of a jammed door and worked with both hands, it frees the door after a few heaves. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisCrowbar : public AActor
{
	GENERATED_BODY()

public:
	ACrisisCrowbar();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowbar") float GrabRadius = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowbar") int32 HeavesNeeded = 3;
	/** Travel of the hands (cm) that counts as one heave. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowbar") float HeaveTravel = 18.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowbar") TObjectPtr<UMaterialInterface> BarMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowbar") TObjectPtr<UMaterialInterface> PlateMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowbar") TObjectPtr<UMaterialInterface> TextMaterial;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Crowbar") int32 Heaves = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Crowbar") bool bInserted = false;
	/** -1 free, 0 left, 1 right. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Crowbar") int32 HeldHand = -1;
	/** Test hooks, OR-ed with the real grips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGripLeft = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGripRight = false;

	UFUNCTION(BlueprintPure, Category = "Crowbar") FVector GetBarLocation() const;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void Pulse(float Amplitude);
	UCrisisDoorHandleComponent* JammedDoorAtTip(FVector& Edge) const;

	UPROPERTY(VisibleAnywhere, Category = "Crowbar") TObjectPtr<UStaticMeshComponent> Plate;
	UPROPERTY(VisibleAnywhere, Category = "Crowbar") TObjectPtr<UTextRenderComponent> Label;
	UPROPERTY(VisibleAnywhere, Category = "Crowbar") TObjectPtr<UStaticMeshComponent> Bar;
	UPROPERTY(VisibleAnywhere, Category = "Crowbar") TObjectPtr<UStaticMeshComponent> Claw;
	UPROPERTY(Transient) TObjectPtr<ACrisisDangerSystem> Danger;
	UPROPERTY(Transient) TArray<TObjectPtr<UCrisisDoorHandleComponent>> Doors;

	/** Somebody under a fallen shelf within reach of the bar. */
	class ACrisisPerson* TrappedAtTip() const;
	TWeakObjectPtr<UCrisisDoorHandleComponent> Working;
	TWeakObjectPtr<class ACrisisPerson> Rescue;
	FVector HeaveStart = FVector::ZeroVector;
	bool bPrev[2] = {false, false};
	bool bPushedOut = false, bHinted = false;
	float PulseLeft = 0.f;
};
