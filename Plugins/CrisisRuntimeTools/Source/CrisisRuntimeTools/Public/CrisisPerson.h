#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "CrisisPerson.generated.h"

class ACrisisDangerSystem;
class ACrisisEarthquakeController;
class UCrisisDoorHandleComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInterface;

UENUM(BlueprintType)
enum class ECrisisPersonState : uint8
{
	Waiting,      // calm, joins as soon as the player comes close
	Frozen,       // does not react to words: needs a hand on the shoulder
	Following,
	Lost,         // cannot see the player any more, stays and calls
	Out,
	Stubborn,     // waits for the lift; a raised palm or a hand on the shoulder stops them
	InLift,
	Injured,      // cannot walk alone: a hand under the arm, then slowly and only side by side
	Hiding,       // a child behind a door: knocks, comes out only to somebody who kneels down
	Wheelchair,   // cannot use the stairs: pushed by the grips to a protected staircase
	InRefuge,     // waits there behind a closed door for the fire brigade
	Trapped,      // after the earthquake: under a fallen shelf, needs the crowbar
	Passerby      // lives their own life in the background and leaves alone; never missing at the roll-call
};

/** A colleague in the building. Deliberately simple: one need, one visible reaction. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisPerson : public ACharacter
{
	GENERATED_BODY()

public:
	ACrisisPerson();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") ECrisisPersonState State = ECrisisPersonState::Waiting;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") FString PersonName = TEXT("COLLEAGUE");
	/** Takes part only when the player starts on the same storey. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") bool bSameStoreyOnly = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") float FollowDistance = 170.f;
	/** Farther than this, or in thick smoke, the player is out of sight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") float SightDistance = 1100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") float SmokeSightDistance = 260.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") TObjectPtr<UMaterialInterface> SpeechMaterial;
	/** Stubborn: seconds from the first meeting until the lift takes them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") float LiftSeconds = 35.f;
	/** Set when an injured person is being supported. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Person") bool bSupported = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Person") bool bChild = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Person") bool bPushed = false;
	/** Tests without controllers: counts as a closed hand. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") bool bDebugGrip = false;
	/** Texts and events of a stubborn person (default: the lift; in the mall: the damaged escalator). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stubborn") FString WantLine = TEXT("THE LIFT IS COMING. IT IS FASTER.");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stubborn") FString AlmostLine = TEXT("IT IS ALMOST HERE.");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stubborn") FString GoneNotice = TEXT("THE LIFT STOPPED BETWEEN FLOORS.\nYOUR COLLEAGUE IS TRAPPED");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stubborn") FName StoppedEvent = TEXT("PersonStoppedAtLift");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stubborn") FName GoneEvent = TEXT("PersonTookLift");
	/** What they say when they notice the player / when they come along. Empty: the usual lines. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") FString FirstLine;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") FString JoinLine;
	/** Frozen people tremble; somebody who only does not hear does not. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") bool bTrembles = true;
	/** Stubborn: what they do makes a spark right where they stand, and they stay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Stubborn") bool bMakesSpark = false;
	/** Trapped: what lies on the person. Shown with them once the shaking is over. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Person") TObjectPtr<AActor> TrapActor;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Person") float LiftClock = -1.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Person") bool bTakesPart = true;
	/** Passerby: leaves when something happens (somebody in the street stays). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Passerby") bool bLeaves = true;
	/** How far they stroll from their place on an ordinary day. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Passerby") float Stroll = 450.f;
	/** 0 ordinary day, 1 startled, 2 leaving, 3 does not know where to go, 4 outside. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Passerby") int32 Step = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Person") bool bDucked = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Person") int32 SpokenLines = 0;
	/** Where the session found this person; whoever stood outside from the start was not led out. */
	FVector StartPoint = FVector::ZeroVector;
	/** Takes the person out of this session (another storey, or a situation that was not chosen). */
	void Withdraw();
	/** Saved situations of a fire session. */
	void Remember(struct FCrisisMomentPerson& Out) const;
	void Recall(const struct FCrisisMomentPerson& In);
	/** Somebody knocked: comes out to the player. */
	void Summon();

	/** A hand on the shoulder. */
	UFUNCTION(BlueprintCallable, Category = "Person") void Reassure();
	/** The crowbar has lifted the load. */
	UFUNCTION(BlueprintCallable, Category = "Person") void Free();
	UFUNCTION(BlueprintCallable, Category = "Person") void Say(const FString& Text, float Seconds = 3.5f);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void SetState(ECrisisPersonState New);
	/** Down on the floor with the arms over the head. */
	void Duck(bool bDown);
	/** Chooses what the body does and where the head turns. */
	void UpdateBody(const FVector& Head, float PlayerFloor);
	void UpdatePasserby(float Dt, const FVector& Head, float Flat, bool bLevel);
	bool IsStartled(const FVector& Head) const;
	void PlanWay(bool bBlind);
	void Bury(bool bVisible);
	bool HandOnShoulder() const;
	/** A hand held up in front of the player, who looks at this person. */
	bool PalmRaised(const class UCameraComponent* Cam) const;
	void UpdateStubborn(float Dt, const class UCameraComponent* Cam, float Flat, bool bLevel);
	void UpdateInjured(float Dt, const FVector& Head, float Flat, bool bLevel);
	void BuildWheelchair();
	bool bChair = false;
	void UpdateWheelchair(float Dt, const class UCameraComponent* Cam, float Flat, bool bLevel);
	void UpdateHiding(float Dt, const FVector& Head, float Flat, bool bLevel);
	bool SeesPlayer(const FVector& Head) const;
	bool ClearLine(const FVector& Head) const;
	/** True while the person has to wait for a door leaf. */
	bool HandleDoor(class AAIController* AI);
	void CloseBehind();

	UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> Speech;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> SpeechBack;
	TArray<FVector> Way;
	FVector LastSpot = FVector::ZeroVector;
	int32 WayAt = 0, Talked = 0, Tries = 0;
	float StepClock = 0.f, TalkClock = 0.f, StuckClock = 0.f, CoughIn = 3.f;
	bool bTurned = false;
	UPROPERTY(Transient) TObjectPtr<ACrisisDangerSystem> Danger;
	UPROPERTY(Transient) TObjectPtr<ACrisisEarthquakeController> Quake;
	UPROPERTY(Transient) TArray<TObjectPtr<UCrisisDoorHandleComponent>> Doors;
	TWeakObjectPtr<UCrisisDoorHandleComponent> Opened;
	FVector MeshBase = FVector::ZeroVector;
	float TrapLift = -1.f;
	FVector TrapBase = FVector::ZeroVector;
	float SpeechLeft = 0.f, Touch = 0.f, Think = 0.f, Unseen = 0.f, CallAgain = 0.f, Age = 0.f;
	bool bChecked = false, bGreeted = false, bDuckSaid = false;
};
