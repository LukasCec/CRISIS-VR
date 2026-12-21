#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CrisisHandColliderComponent.generated.h"

class USceneComponent;

/**
 * Keeps the visible VR hands from passing through the world. Each hand is swept (sphere) from its last visible position towards the tracked
 * controller; when something blocks it the visible hand stays on the surface (and slides along it) while the tracked position keeps moving,
 * so gameplay that reads the controller (interaction, door pushing) is not affected. Hands that are attached to something else
 * (e.g. the door handle) are left alone.
 * Put it on the VR pawn; it finds components named MotionControllerLeftGrip / MotionControllerRightGrip / HandLeft / HandRight.
 */
UCLASS(ClassGroup = (Crisis), meta = (BlueprintSpawnableComponent))
class CRISISRUNTIMETOOLS_API UCrisisHandColliderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCrisisHandColliderComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Collision") bool bCollisionEnabled = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Collision") float HandRadius = 5.f;
	/** Visible hand farther than this from the tracked one is snapped back (e.g. after a teleport). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Collision") float MaxOffset = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hand Collision") float ReturnSpeed = 30.f;

	/** Last blocked / visible offset of a hand (cm), for debugging. */
	UFUNCTION(BlueprintPure, Category = "Hand Collision") float GetHandOffset(bool bRight) const { return Hands[bRight ? 1 : 0].LastOffset; }

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	struct FHand
	{
		USceneComponent* Grip = nullptr;
		USceneComponent* Mesh = nullptr;
		FVector BaseRelLoc = FVector::ZeroVector;
		FVector Vis = FVector::ZeroVector;
		bool bInit = false;
		float LastOffset = 0.f;
	};

	void Resolve();
	FHand Hands[2];
	bool bResolved = false;
};
