#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CrisisDoorHandleComponent.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class APawn;
class UCameraComponent;

/**
 * VR door handle for CRISIS VR doors.
 *
 * Put it on a door actor whose root component is the hinge (door leaf extends along local +Y, thickness along X).
 * Builds a lever on both faces of the leaf. The player grips (grip button) the lever, pulls it down (real hand movement), and only while
 * the lever is down and still held the door follows the hand (push or pull). The visible hand is snapped to the lever while holding and the
 * player body is tethered to a radius around the handle. Reports Opened / Closed / LockedTried to the owner through the Blueprint function
 * "DoorHandleEvent(int Kind)" (0 opened, 1 closed, 2 locked attempt) when it exists.
 */
UCLASS(ClassGroup = (Crisis), meta = (BlueprintSpawnableComponent))
class CRISISRUNTIMETOOLS_API UCrisisDoorHandleComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCrisisDoorHandleComponent();

	/** Called by the door on BeginPlay: swing angle (deg, sign = direction) and whether the door starts open. */
	UFUNCTION(BlueprintCallable, Category = "Crisis|Door")
	void Setup(float InOpenAngle, bool bStartOpen);

	UFUNCTION(BlueprintCallable, Category = "Crisis|Door")
	void SetDoorLocked(bool bNewLocked);

	/** The door is thrown open by pressure behind it (not by the player, so no player event is reported). */
	UFUNCTION(BlueprintCallable, Category = "Crisis|Door")
	void BlowOpen(float Speed = 420.f);

	/** Puts the leaf at an angle at once, without any event (a saved situation is restored). */
	void PlaceAt(float Angle);

	/** Somebody else (not the player) opens or closes the door; no player event is reported. A locked or held door does not move. */
	bool MoveByOther(bool bOpen);
	/** Squeeze of a hand on any supported controller, 0..1. */
	static float GripValue(UWorld* W, bool bRight);
	/** Floor point under the free edge of the leaf. */
	FVector GetFreeEdge() const;

	UFUNCTION(BlueprintPure, Category = "Crisis|Door")
	bool IsDoorLocked() const { return bLocked; }

	UFUNCTION(BlueprintPure, Category = "Crisis|Door")
	bool IsDoorOpen() const { return bOpenReported; }

	UFUNCTION(BlueprintPure, Category = "Crisis|Door")
	bool IsHeld() const { return HeldHand >= 0; }

	/** Current swing angle in degrees (0 = closed). */
	UFUNCTION(BlueprintPure, Category = "Crisis|Door")
	float GetDoorAngle() const { return DoorAngle; }

	// ------------------------------------------------------------ tuning
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Handle") float HandleHeight = 105.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Handle") float HandleInset = 11.f;       // from the free edge
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Handle") float LeverLength = 16.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Handle") float MaxLeverAngle = 38.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Handle") float DownTravel = 7.5f;         // cm of real hand drop for a fully pressed lever
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") float GrabRadius = 16.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") float GripThreshold = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") float HoverRadius = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") float MaxHandDistance = 110.f;      // real hand farther than this from the lever -> let go
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") float TetherRadius = 80.f;         // body (HMD) may not leave this radius around the handle
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") float TeleportReleaseDistance = 170.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") FVector HandOffset = FVector(-8.6f, 0.3f, 2.0f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grab") FRotator HandRotation = FRotator(0.f, -90.f, 0.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door") float SnapCloseAngle = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door") float MaxSwingSpeed = 720.f;       // held angular speed limit, deg/s
	// ---- door dynamics (1 DOF rigid body around the hinge; angles in degrees)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float HandSpring = 1600.f;       // stiffness of the hand "joint" (1/s^2)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float HandDamping = 80.f;       // critical damping of the hand joint (1/s)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float FreeDamping = 0.9f;       // air / hinge drag when nobody holds the door (1/s)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float HingeFriction = 9.f;      // deg/s^2 of constant friction
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float StopRestitution = 0.25f;  // bounce off the frame / wall stop
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float LatchSpeed = 55.f;        // slower than this (deg/s) the latch catches a closing door
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float LatchPull = 260.f;        // spring that pulls a nearly closed door into the latch
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float BodyPushRadius = 26.f;    // body / hands push an unlatched door
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float DoorHeight = 210.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics") float HandPushRadius = 8.f;      // a hand pushes the door only when it touches the leaf
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Handle") float TwistTravel = 28.f;         // deg of wrist twist for a fully pressed lever
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door") float OpenAngle = 90.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual") TObjectPtr<UMaterialInterface> HandleMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual") TObjectPtr<UMaterialInterface> HandleHoverMaterial;

	/** Test hooks: pretend the grip of that hand is squeezed (the real key state is OR-ed with them). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGripLeft = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGripRight = false;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	struct FHandRef
	{
		USceneComponent* Grip = nullptr;
		USceneComponent* Mesh = nullptr;
		bool bPrevGrip = false;
		FTransform SavedRelative;
		USceneComponent* SavedParent = nullptr;
	};

	void BuildVisuals();
	void ResolvePawn();
	float ReadGrip(bool bRight) const;
	void BeginHold(int32 Hand, int32 Side);
	void EndHold();
	void ApplyAngle();
	void StepDoor(float Dt, bool bDrive, float Want, APawn* Pawn);
	void FireEvent(int32 Kind);
	void Pulse(int32 Hand, float Amplitude, float Seconds);
	FVector LeverWorld(int32 Side) const;

	UPROPERTY(Transient) TObjectPtr<USceneComponent> Pivot[2];
	UPROPERTY(Transient) TObjectPtr<USceneComponent> GrabPoint[2];
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> LeverMeshes;

	TWeakObjectPtr<APawn> CachedPawn;
	TWeakObjectPtr<UCameraComponent> Camera;
	FHandRef Hands[2];   // 0 left, 1 right

	float DoorWidth = 100.f;
	float Thickness = 5.f;
	float ClosedYaw = 0.f;
	float DoorAngle = 0.f;
	float HandleAlpha = 0.f;
	float GrabHandZ = 0.f;
	int32 HeldHand = -1;
	int32 HeldSide = 0;
	bool bUnlatched = false;
	bool bLocked = false;
	bool bByOther = false;
	bool bOpenReported = false;
	bool bLockedReportedThisGrab = false;
	bool bVisualsBuilt = false;
	bool bSetupDone = false;
	bool bHover = false;
	double PulseEnd[2] = {0.0, 0.0};
	double LastDebugLog = 0.0;
	float Omega = 0.f;            // deg/s
	float PreviousDriveWant = 0.f;
	bool bWasDriven = false;
	FQuat GrabRelQuat = FQuat::Identity;   // grip rotation in door space at the moment of the grab
	bool bPinned = true;          // latched shut
	bool bHavePrev = false;
	FVector PrevPts[3];           // camera, left hand, right hand (world) of the previous tick
};
