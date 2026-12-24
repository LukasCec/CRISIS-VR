#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisMoment.h"
#include "CrisisDanger.generated.h"

class ACrisisErrand;
class ACrisisFireSource;
class ACrisisGasController;
class ACrisisPerson;
class UAudioComponent;
class UCameraComponent;
class UNiagaraComponent;
class UExponentialHeightFogComponent;
class UPointLightComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInterface;
class ACrisisEarthquakeController;
class UNiagaraSystem;
class USoundAttenuation;
class USoundBase;

/** One room (or a segment of a long corridor). */
USTRUCT(BlueprintType)
struct FCrisisSpace
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Space") FName Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Space") FVector Min = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Space") FVector Max = FVector::ZeroVector;
	/** 0 = clear, 1 = completely filled. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Space") float Smoke = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Space") float Heat = 0.f;
};

/** Opening between two spaces. Without a door the opening is always open. B = -1 means outdoors. */
USTRUCT(BlueprintType)
struct FCrisisSpaceLink
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Link") int32 A = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Link") int32 B = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Link") TObjectPtr<AActor> Door;
	/** Opening area in square metres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Link") float Area = 2.f;
	/** B lies above A: smoke rises easily and hardly sinks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Link") bool bVertical = false;
};

/**
 * Simplified danger model shared by the scenarios (a training approximation, not a physical fire simulation):
 *  - smoke and heat spread between rooms through open doors, closed doors only leak,
 *  - the smoke layer hangs under the ceiling and sinks, crouching below it helps,
 *  - the player's exposure is expressed by breath, cough, heartbeat, haptics and vision, and ends in a collapse.
 */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisDangerSystem : public AActor
{
	GENERATED_BODY()

public:
	ACrisisDangerSystem();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spaces") TArray<FCrisisSpace> Spaces;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spaces") TArray<FCrisisSpaceLink> Links;
	/** Extra places a detour can lead over, for ways outside the rooms (an outdoor staircase). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spaces") TArray<FVector> DetourPoints;
	/** Multiplies the smoke produced by every fire. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread") float SmokeRate = 1.f;
	/** Share of the opening that still leaks when a door is closed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread") float ClosedLeak = 0.03f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread") int32 MaxSmokeEffects = 12;
	/** A room that stays at critical temperature this long throws its door open. Putting the fire out resets it. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread") float FlashoverSeconds = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread") float FlashoverSmoke = 2.5f;
	/** Head inside full smoke: things at this distance (cm) are half hidden. Below the layer the view clears. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread", meta = (ClampMin = "50")) float SmokeViewDistance = 220.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spread") FLinearColor SmokeViewColor = FLinearColor(0.035f, 0.034f, 0.033f);

	/** Seconds in full smoke until the player collapses / seconds of clean air for a full recovery. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Body") float SecondsToCollapse = 50.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Body") float SecondsToRecover = 70.f;
	/** 0..1 strength of the sensory effects (sound, vision, haptics); does not change the difficulty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Body", meta = (ClampMin = "0", ClampMax = "1")) float SensoryIntensity = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<UNiagaraSystem> CeilingSmoke;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<UNiagaraSystem> DenseSmoke;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> BreathSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> CoughSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> HeartSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> RingingSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> FireSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> SirenSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> CreakSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> BlastSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundAttenuation> WorldAttenuation;

	/** Seconds from the emergency call until the firefighters reach a player who waits behind a closed door. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shelter") float HelpSeconds = 150.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shelter") float ShelterMinSeconds = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shelter") TObjectPtr<USoundBase> KnockSound;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shelter") float HelpClock = -1.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shelter") float ShelterTime = 0.f;
	UFUNCTION(BlueprintPure, Category = "Shelter") bool IsSheltered() const;
	/** After this time the rescuers have searched the building and find the player: an unsuccessful end. 0 = no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shelter") float LimitSeconds = 720.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shelter") float RunSeconds = 0.f;

	/** Emergency call: -1 not started, 0..2 question, 3 finished. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Call") int32 CallStep = -1;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Call") TArray<FString> CallOptions;
	/** Seconds added to HelpSeconds by what the player told the dispatcher. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Call") float HelpDelay = 0.f;
	UFUNCTION(BlueprintCallable, Category = "Call") bool AnswerCall(int32 Option);
	/** Storey index (0 = ground floor) of a height. */
	UFUNCTION(BlueprintPure, Category = "Call") int32 StoreyOf(float Z) const;

	/** The exit opens a roll-call instead of ending the scenario (the exit event must not be a completion event then). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "People") bool bRollCall = false;
	/** -1 inside, 0 waiting for the commander, 1 question, 2 answered. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "People") int32 RollStep = -1;
	/** 0 = everyone is out, 1..3 = somebody on the ground / first / second floor, 4 = not known. */
	UFUNCTION(BlueprintCallable, Category = "People") bool AnswerRollCall(int32 Option);
	UFUNCTION(BlueprintPure, Category = "People") int32 CountPeople(bool bOut) const;
	bool IsPersonOut(const ACrisisPerson* P) const;
	void ReportPerson(FName EventId);
	bool IsRunning() const;
	/** An ordinary day: the player sorts folders, nothing burns yet. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Calm") bool bCalm = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Calm") float CalmSeconds = 0.f;
	/** The fire breaks out at the latest after this time, or as soon as this many folders are in the tray. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Calm") float CalmLimit = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Calm") int32 CalmFolders = 2;
	/** A second try starts in the middle of the action. */
	void SkipCalm() { bCalmChosen = true; }
	/** The air, the doors and the player every two seconds, for the review. */
	TArray<FCrisisAirSample> Air;
	/** The door leaves of the links, in the order of FCrisisAirSample::Doors. */
	TArray<FCrisisPlanPart> DoorPlan() const;
	/** A saved situation can be put back now. */
	bool CanRestore() const;
	/** The instructor at the computer starts the prepared event of this scenario: darkness, a faster leak or an aftershock. */
	UFUNCTION(BlueprintCallable, Category = "Director") bool StartEvent();
	/** Situations shortly before the mistakes of this run (at most four). */
	const TArray<FCrisisMoment>& GetMoments() const { return Moments; }
	UFUNCTION(BlueprintPure, Category = "Moments") int32 CountMoments() const { return Moments.Num(); }
	/** Puts the building, the people and the player back into that situation. */
	void Restore(const FCrisisMoment& M);
	/** The fire alarm of the building sounds. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Danger") bool bAlarmOn = false;
	/** Something out of the ordinary has begun: the first sign of the fire, or the explosion. */
	bool HasStarted() const;
	/** The light of this room has failed. */
	bool IsDark(const FVector& Point) const;
	bool FireWithin(const FVector& Point, float Radius) const;
	float DoorOpenness(const AActor* Door) const;
	FVector HeadPoint() const;
	void ShowNotice(const FString& Text, float Seconds);
	bool IsNoticeShown() const { return NoticeLeft > 0.f; }
	/** The player stands at a safe place outside. */
	void BeginRollCall();

	/** Pacing: after this many quiet seconds the next prepared event may start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Director") bool bDirector = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Director") float QuietMin = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Director") float QuietMax = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Director") TObjectPtr<UMaterialInterface> PanelOffMaterial;
	/** Rooms that go dark together. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Director") int32 LightsPerFailure = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<UMaterialInterface> NoticeMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<UMaterialInterface> NoticeBackMaterial;
	/** Immediate exit to the main menu (also: hold the menu button for two seconds). */
	UFUNCTION(BlueprintCallable, Category = "Danger") void LeaveToMenu();
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Director") float Tension = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Director") int32 DirectorEvents = 0;

	/** 0 = unaffected, 1 = collapse. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body") float Exposure = 0.f;
	/** Smoke at the player's head right now. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body") float HeadSmoke = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body") bool bCollapsed = false;

	/** Seconds left in which the escape hood filters the smoke. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Body") float HoodLeft = 0.f;
	void WearHood(float Seconds);
	/** A wet towel at the foot of a door stops most of the leak. */
	void SealDoor(const AActor* Door, bool bSealed);
	/** Sudden injury (falling object, electric shock): Amount 0..1. */
	UFUNCTION(BlueprintCallable, Category = "Body") void Hurt(float Amount);
	UFUNCTION(BlueprintPure, Category = "Spaces") int32 FindSpace(FVector Point) const;
	UFUNCTION(BlueprintPure, Category = "Spaces") float GetSmokeLayerZ(int32 Index) const;
	UFUNCTION(BlueprintPure, Category = "Spaces") float GetSmokeAt(FVector Point) const;
	/** Runs the spreading model without waiting (tests). */
	UFUNCTION(BlueprintCallable, Category = "Spaces") void Simulate(float Seconds);
	UFUNCTION(BlueprintCallable, Category = "Danger") void ResetSpread();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void StepSpread(float Dt);
	void UpdateBody(float Dt);
	void UpdateDoorHeat();
	void UpdateSmokeEffects();
	void UpdateSmokeView(float Dt);
	void Flashover(int32 Index);
	void UpdateWorldSound(float Dt);
	void Collapse();
	void BeginFlow();
	void UpdateFlow(float Dt);
	bool UpdateCalm(float Dt);
	void UpdateMoments(float Dt);
	void Capture(float Now);
	void KeepMoment(FName Mistake, float Now);
	void DarkenFailing();
	void SampleAir(float Dt);
	void UpdateSignal(float Dt);
	void UpdateShelter(float Dt);
	bool UpdateLimit(float Dt);
	void BeginCall(AActor* Phone);
	void AskCall(int32 Step);
	void EndCall(bool bComplete);
	void UpdateCall(float Dt);
	void UpdateRollCall(float Dt);
	void PlacePanel(FVector Direction);
	void SetPanel(const FString& Question, const TArray<FString>& Options);
	void HidePanel();
	int32 PollPanel(float Dt);
	void UpdateDirector(float Dt);
	bool StartLightFailure();
	void UpdateLights(float Dt);
	void UpdateQuit(float Dt);
	void FinishScenario(bool bSuccess);
	void FinishCollapse();
	void Report(FName EventId);
	UAudioComponent* Loop2D(TObjectPtr<UAudioComponent>& Slot, USoundBase* Sound, float Volume);

	UPROPERTY(Transient) TObjectPtr<AActor> Manager;
	UPROPERTY(Transient) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Breath;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Heart;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Ringing;
	UPROPERTY(Transient) TMap<int32, TObjectPtr<UNiagaraComponent>> CeilingFX;
	UPROPERTY(Transient) TMap<int32, TObjectPtr<UNiagaraComponent>> DenseFX;
	UPROPERTY(Transient) TObjectPtr<UExponentialHeightFogComponent> ViewFog;
	float ViewSmoke = 0.f;
	TArray<float> CriticalTime;
	TArray<bool> FlashedOver;
	TSet<TWeakObjectPtr<const AActor>> BlownDoors;
	bool bSimulating = false;
	UPROPERTY(Transient) TObjectPtr<UTextRenderComponent> NoticeText;
	UPROPERTY(Transient) TObjectPtr<ACrisisEarthquakeController> Quake;
	UPROPERTY(Transient) TObjectPtr<ACrisisGasController> Gas;
	TArray<TWeakObjectPtr<AActor>> Phones;
	UPROPERTY(Transient) TObjectPtr<USceneComponent> CallRoot;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextRenderComponent>> CallTexts;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> CallBacks;
	TWeakObjectPtr<AActor> CallPhone;
	float CallClock = 0.f, CallHoverTime = 0.f;
	int32 CallHover = -1, CallGood = 0, CallBad = 0;
	bool bCallArmed = false;
	float RollClock = 0.f;
	/** Placed corridor haze (actor tag FX_Base): runs only where the simulation has smoke. */
	TArray<TWeakObjectPtr<AActor>> Haze;
	TArray<TPair<TWeakObjectPtr<UPointLightComponent>, float>> FailingLights;
	TSet<int32> DarkSpaces;
	bool bFirstSign = false;
	UPROPERTY(Transient) TObjectPtr<ACrisisErrand> Errand;
	bool bCalmChosen = false, bReactionAdjusted = false, bRestored = false, bQuietLights = false;
	int32 CalmSpace = -1, SeenEvents = 0;
	TArray<FCrisisMoment> Moments, Ring;
	float MomentClock = 0.f, CaptureClock = 0.f, WalkedCm = 0.f, PeakExposure = 0.f;
	FVector LastHead = FVector::ZeroVector;
	TSet<TWeakObjectPtr<const AActor>> SealedDoors;
	TArray<TPair<TWeakObjectPtr<UPointLightComponent>, float>> BlinkLights;
	float BlinkClock = 0.f;
	TArray<int32> FailingSpaces;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> NoticeBack;
	float NoticeLeft = 0.f, KnockClock = -1.f, FireSeconds = 0.f, Recent = 0.f, Quiet = 0.f, NextQuiet = 30.f, FailClock = 0.f, QuitClock = 0.f;
	/** Outer windows (actor tag "Window"): from there a waving person can be seen. */
	TArray<FBox> Windows;
	FVector SignalHand[2] = {FVector::ZeroVector, FVector::ZeroVector};
	float SignalTravel = 0.f, AirClock = 2.f;
	bool bSignalled = false, bSignalHint = false;
	bool bShelterReported = false, bRescued = false, bQuitting = false, bSearchNoticed = false;
	UPROPERTY(Transient) TMap<TObjectPtr<AActor>, TObjectPtr<UAudioComponent>> WorldLoops;
	TArray<TWeakObjectPtr<ACrisisFireSource>> Fires;
	TArray<TWeakObjectPtr<AActor>> SmokeZones;
	TArray<TWeakObjectPtr<AActor>> Alarms;
	float SpreadClock = 0.f, SlowClock = 0.f, CoughClock = 6.f, PulseClock = 0.f, CreakClock = 25.f;
	bool bSevereReported = false, bDoorHeatReported = false, bVisionTouched = false;
	FTimerHandle CollapseTimer;
};
