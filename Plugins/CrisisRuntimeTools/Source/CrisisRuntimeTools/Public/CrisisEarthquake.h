#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisEarthquake.generated.h"
class UStaticMeshComponent; class UBoxComponent; class UNiagaraComponent; class UNiagaraSystem; class UAudioComponent; class USoundBase; class USpotLightComponent; class ULightComponent; class UMaterialInterface; class UStaticMesh;
UENUM(BlueprintType) enum class ECrisisQuakePhase:uint8 { Calm, InitialTremor, StrongShaking, Aftershock, PostEarthquake };
UENUM(BlueprintType) enum class ECrisisQuakeElementKind:uint8 { Sway, Falling, Topple, Collapse, Damage, WindowRisk, RouteRisk, Cover, Assembly, DoorJam, PhysicsDrop };
USTRUCT(BlueprintType) struct CRISISRUNTIMETOOLS_API FCrisisQuakePreset {
 GENERATED_BODY()
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Preset") FName PresetId;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Preset") FName SpawnId;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Preset") float Intensity=.6f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Preset") TArray<ECrisisQuakePhase> Phases;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Preset") TArray<float> Durations;
 /** Static scenario: one of these spawn tags is chosen at random per session (SpawnId is the fallback). */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Preset") TArray<FName> SpawnCandidates;
 /** Level 1 keeps the light on. */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Preset") bool bPowerFails=true;
};
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FQuakePhaseChanged,ECrisisQuakePhase,NewPhase);
UCLASS(Blueprintable) class CRISISRUNTIMETOOLS_API ACrisisEarthquakeController:public AActor {
 GENERATED_BODY()
public:
 ACrisisEarthquakeController();
 virtual void PostInitializeComponents() override; virtual void BeginPlay() override; virtual void Tick(float Dt) override; virtual void EndPlay(const EEndPlayReason::Type Reason) override;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake") TArray<FCrisisQuakePreset> Presets;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake") int32 StaticPresetIndex=0;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake") int32 AdaptivePresetIndex=0;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake") int32 ActivePresetIndex=0;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake") ECrisisQuakePhase Phase=ECrisisQuakePhase::Calm;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake") float Elapsed=0;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake") float PhaseElapsed=0;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake") bool bHapticsEnabled=true;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake") TObjectPtr<USoundBase> RumbleSound;
 UPROPERTY(BlueprintAssignable,Category="Earthquake") FQuakePhaseChanged OnPhaseChanged;
 /** Seconds into strong shaking when the mains supply fails (lights tagged MainPower flicker and go out, EmergencyPower lights come on). */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake|Power") float PowerFailDelay=5;
 /** Replaces every material of actors tagged MainPowerEmissive when the power fails (ceiling panels go dark). */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake|Power") TObjectPtr<UMaterialInterface> PowerOffMaterial;
 /** Mesh shown in the right hand once the flashlight was collected. */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake|Actions") TObjectPtr<UStaticMesh> TorchMesh;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake") FName ChosenSpawn;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake|Power") bool bPowerFailed=false;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake|Actions") bool bPowerIsolated=false;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake|Actions") bool bGasShutOff=false;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake|Actions") bool bFlashlight=false;
 /** First aid is an activity: stay close with a hand at the person. Seconds with / without a first-aid kit. */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake|Actions") float AidSecondsWithKit=8;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Earthquake|Actions") float AidSecondsWithoutKit=16;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake|Actions") bool bFirstAidKit=false;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake|Actions") float AidProgress=0;
 /** 0 press / listen, 1 bandage / turn on the side. */
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake|Actions") int32 AidStage=0;
 /** Calm phase: everyday errand items taken so far. The first one brings the tremor a few seconds later. */
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Earthquake|Actions") int32 ErrandItems=0;
 UFUNCTION(BlueprintCallable,Category="Earthquake|Power") void FailPower();
 UFUNCTION(BlueprintCallable,Category="Earthquake") void AdvancePhase();
 /** One more aftershock during the evacuation (at most twice per session). */
 UFUNCTION(BlueprintCallable,Category="Earthquake") bool StartExtraAftershock();
 UFUNCTION(BlueprintCallable,Category="Earthquake|Validation") void RebuildNavigation();
 UFUNCTION(BlueprintCallable,Category="Earthquake") void HandleAction(FName ActionId,AActor* SourceActor);
 UFUNCTION(BlueprintCallable,Category="Earthquake") void ReportEvent(FName EventId,AActor* SourceActor);
 UFUNCTION(BlueprintPure,Category="Earthquake") bool IsShaking() const;
 UFUNCTION(BlueprintPure,Category="Earthquake") bool IsRunning() const;
 UFUNCTION(BlueprintPure,Category="Earthquake") FName GetPresetId() const;
 UFUNCTION(BlueprintPure,Category="Earthquake") FName GetSpawnId() const;
 UFUNCTION(BlueprintCallable,Category="Earthquake") AActor* ChooseStart() const;
 UFUNCTION(BlueprintPure,Category="Earthquake") TArray<FName> GetActiveHazards() const;
 UFUNCTION(BlueprintPure,Category="Earthquake") TArray<FName> GetSafeExits() const;
 UFUNCTION(BlueprintPure,Category="Earthquake") bool IsCovered() const;
 FVector PlayerPoint() const;
 /** The first phase has been announced. */
 bool HasBegun() const { return bStarted; }
 void Remember(struct FCrisisMoment& Out) const;
 void Recall(const struct FCrisisMoment& In);
 float GetIntensity() const;
private:
 UPROPERTY(Transient) TObjectPtr<AActor> AidTarget;
 UPROPERTY(Transient) TObjectPtr<class UTextRenderComponent> AidText;
 UPROPERTY(Transient) TArray<TObjectPtr<AActor>> AidDone;
 UPROPERTY(Transient) TObjectPtr<class ACrisisDangerSystem> Danger;
 FVector AidHand[2]={FVector::ZeroVector,FVector::ZeroVector};
 TArray<TWeakObjectPtr<UTextRenderComponent>> InjuredLabels;
 bool bLabelsSearched=false;
 void CutPower(); void TurnOver(AActor* Person); void UpdateTorch(); bool bTorchKey=false,bTorchHint=false; float TorchFull=0.f; void UpdateAid(float Dt); bool HandNear(const FVector& Point,float Radius) const;
 UPROPERTY(Transient) TObjectPtr<AActor> Manager;
 UPROPERTY(Transient) TObjectPtr<AActor> CoverActor;
 UPROPERTY() TObjectPtr<UAudioComponent> Rumble;
 UPROPERTY(Transient) TObjectPtr<USpotLightComponent> Torch;
 UPROPERTY(Transient) TArray<TObjectPtr<ULightComponent>> MainLights;
 UPROPERTY(Transient) TArray<TObjectPtr<ULightComponent>> EmergencyLights;
 int32 Stage=0; bool bStarted=false,bStopped=false,bHadMainShock=false,bCoverExplicit=false; float CoverSeconds=0;
 int32 ExtraAftershocks=0; bool bExposureOpen=false,bFlickering=false; float FlickerClock=0;
 void UpdateExposure(bool Open);
 void ApplyPhase(); void StopEffects(); void GiveTorch(); void Collect(AActor* Source);
};
UCLASS(Blueprintable) class CRISISRUNTIMETOOLS_API ACrisisQuakeElement:public AActor {
 GENERATED_BODY()
public:
 ACrisisQuakeElement(); virtual void OnConstruction(const FTransform& T) override; virtual void BeginPlay() override; virtual void Tick(float Dt) override;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Components") TObjectPtr<UStaticMeshComponent> Visual;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Components") TObjectPtr<UStaticMeshComponent> Aftermath;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Components") TObjectPtr<UBoxComponent> Zone;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Components") TObjectPtr<UNiagaraComponent> Dust;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FName HazardId;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") ECrisisQuakeElementKind Kind=ECrisisQuakeElementKind::Sway;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") int32 PresetMask=15;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") ECrisisQuakePhase TriggerPhase=ECrisisQuakePhase::StrongShaking;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") float FallDelay=3;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") float FallDuration=1.4f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FVector InitialOffset=FVector::ZeroVector;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FVector FinalOffset=FVector::ZeroVector;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FRotator FinalRotation=FRotator::ZeroRotator;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FVector ZoneExtent=FVector(150,150,130);
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FVector ZoneOffset=FVector(0,0,100);
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bBlocksAfterFall=true;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bSafeExit=true;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bStartHidden=false;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") float ExposureThreshold=2;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") TObjectPtr<AActor> RelatedDoor;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") TObjectPtr<AActor> RelatedLight;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bEmergencyLight=false;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") TObjectPtr<USoundBase> ImpactSound;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") TObjectPtr<UNiagaraSystem> DustSystem;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Quake") bool bTriggered=false;
 /** Event reported instead of the kind's default (e.g. ElectricalHazardContact, GasLeakZoneEntered, PostQuakeFireApproached). */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FName EventOverride;
 /** Actors revealed / hidden when this element triggers (shards, rubble, sparks, dust, lights, glass panes, injured person). */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") TArray<TObjectPtr<AActor>> ShowOnTrigger;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") TArray<TObjectPtr<AActor>> HideOnTrigger;
 /** Not zero: the HideOnTrigger parts sag by this rotation during the main shock, around HangPivot (relative to this actor). */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FRotator HangRotation=FRotator::ZeroRotator;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") FVector HangPivot=FVector::ZeroVector;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") float HangDelay=10;
 /** Needs the gas supply: never triggers once the gas valve was closed. */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bRequiresGas=false;
 /** Needs mains power: the risk stops once the breaker was switched off. */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bRequiresPower=false;
 /** false: an already triggered risk (e.g. a fire) keeps going after the supply was isolated. */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bStopsWhenIsolated=true;
 /** false: minor dressing (small drops, glass) does not write trigger / warning / avoided events into the session log. */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bLogEvents=true;
 /** Lights in ShowOnTrigger crackle (random on/off) while the risk is active - sparking cables. */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") bool bFlickerLights=false;
 /** Sway kind: multiplier of the swing angle (1 = +-3 deg at full intensity). */
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Quake") float SwayAmplitude=1;
 /** Read by linked FX actors (ACrisisFireSource follows bIsActive). */
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Quake") bool bIsActive=false;
 UFUNCTION(BlueprintPure,Category="Quake") bool ContainsPlayer() const;
 UFUNCTION(BlueprintCallable,Category="Quake") void TriggerNow();
 UFUNCTION(BlueprintPure,Category="Quake") bool IsRiskActive() const;
 void Remember(struct FCrisisMomentElement& Out) const;
 void Recall(const struct FCrisisMomentElement& In);
private:
 UPROPERTY(Transient) TObjectPtr<ACrisisEarthquakeController> Controller;
 void Hang(); float FallClock=0,Exposure=0; bool bHanging=false,bWarned=false,bImpactLogged=false,bAvoided=false,bCompleted=false,bExitTried=false,bSuppressed=false,bIsolatedApplied=false;
 void Build(); bool Enabled() const; bool Isolated() const; void Reveal(bool bOn); FName EventName(const TCHAR* Default) const;
};
