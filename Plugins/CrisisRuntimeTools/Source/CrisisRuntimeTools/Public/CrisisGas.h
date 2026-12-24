#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisGas.generated.h"

class ACrisisDangerSystem;
class ACrisisPerson;
class UAudioComponent;
class UCrisisDoorHandleComponent;
class UMaterialInterface;
class UNiagaraSystem;
class UStaticMesh;
class UStaticMeshComponent;
class USoundAttenuation;
class USoundBase;

UENUM(BlueprintType)
enum class ECrisisGasPointKind : uint8
{
	StoveTap,       // quarter turn by hand: stops the leak of the appliance
	MainValve,      // quarter turn, needs the valve key: stops every leak
	Window,         // opens and lets the gas out
	LightSwitch,    // a spark
	Doorbell,       // a spark
	KnockDoor,      // knocking with the knuckles: no spark
	Thermostat      // a fridge or a boiler that switches by itself
};

/** One small thing of the building that matters while gas is escaping. The front is the local +X side. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisGasPoint : public AActor
{
	GENERATED_BODY()

public:
	ACrisisGasPoint();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") ECrisisGasPointKind Kind = ECrisisGasPointKind::LightSwitch;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") TObjectPtr<UStaticMesh> BaseMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") FTransform BaseOffset;
	/** The part that moves: turns around the local X axis, a window sash around Z. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") TObjectPtr<UStaticMesh> MoveMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") TObjectPtr<UMaterialInterface> MoveMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") FTransform MoveOffset;
	/** Where the hand takes hold, local. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") FVector Grip = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") float Radius = 14.f;
	/** Window: opening in square metres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") float Area = 1.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") float OpenYaw = 80.f;
	/** KnockDoor: the door and whoever lives behind it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") TObjectPtr<AActor> Door;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Point") TObjectPtr<ACrisisPerson> Resident;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Point") bool bDone = false;
	/** 0..90 degrees. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Point") float Turned = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Point") int32 Knocks = 0;
	/** Test hook, OR-ed with the real grips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGrip = false;

	FVector GripPoint() const { return GetActorTransform().TransformPosition(Grip); }
	/** Turns a tap or valve; at 80 degrees it counts as closed. */
	UFUNCTION(BlueprintCallable, Category = "Point") void TurnBy(float Degrees);
	/** Does what the point is for, as if a hand had done it. */
	UFUNCTION(BlueprintCallable, Category = "Point") void Use();
	UFUNCTION(BlueprintCallable, Category = "Point") void Knock();
	/** Switches the light of the room in front. */
	void SwitchLight();
	/** How far a hand has rolled around the front axis of the point. */
	float HandAngle(const USceneComponent* Hand) const;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void Shape();

	UPROPERTY(VisibleAnywhere, Category = "Point") TObjectPtr<UStaticMeshComponent> Base;
	UPROPERTY(VisibleAnywhere, Category = "Point") TObjectPtr<USceneComponent> Pivot;
	UPROPERTY(VisibleAnywhere, Category = "Point") TObjectPtr<UStaticMeshComponent> Moving;
	UPROPERTY(Transient) TObjectPtr<class ACrisisGasController> Gas;
	float Shown = 0.f, HoldTime = 0.f, LastAngle = 0.f, KnockPause = 0.f, Pressed = 0.f, SparkClock = 0.f, SparkDelay = 40.f;
	FVector LastHand[2] = {FVector::ZeroVector, FVector::ZeroVector};
	int32 Hand = -1;
	bool bTouching = false, bWarned = false, bLive = true;
	friend class ACrisisGasController;
};

USTRUCT(BlueprintType)
struct FCrisisGasLeak
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leak") FVector At = FVector::ZeroVector;
	/** Cubic metres per second. Faster than a real leak, so that a session fits into a few minutes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leak") float Rate = 0.03f;
	/** The tap at the appliance stops this one; the main valve stops all of them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leak") bool bTap = false;
};

USTRUCT(BlueprintType)
struct FCrisisGasPreset
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset") FName PresetId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset") FName SpawnId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset") TArray<FCrisisGasLeak> Leaks;
	/** Shown when the session starts: why you are here and what is wrong. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset") FString Intro;
	/** The gas already burns next to the main valve: nobody may go near it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset") bool bValveInFire = false;
};

/**
 * Escaping gas (a training approximation, not a physical simulation). Uses the rooms and openings of the danger system:
 * the gas collects, rises, passes open doors and leaves through open windows. A spark in a rich mixture ends in an explosion.
 */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisGasController : public AActor
{
	GENERATED_BODY()

public:
	ACrisisGasController();

	/** 0 = the static session, 1..5 the levels of the adaptive mode. Actors with the tag "Gas:0,2" take part only in those presets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gas") TArray<FCrisisGasPreset> Presets;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gas") int32 ForcePresetIndex = -1;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Gas") int32 ActivePresetIndex = 0;
	/** Lower explosive limit of methane in per cent of the air. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gas") float ExplosiveLimit = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gas") float RateScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gas") float Exchange = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gas") float ClosedLeak = 0.06f;
	/** Seconds in a rich mixture until a fridge or boiler switches. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gas") float ThermostatSeconds = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Gas") TArray<FName> SafeExits;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> HissSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> ClickSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> BellSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> ValveSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> ExplosionSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundBase> KnockSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<USoundAttenuation> Attenuation;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<UNiagaraSystem> ShimmerEffect;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Assets") TObjectPtr<UNiagaraSystem> ExplosionEffect;

	/** Per cent of the air, one value per space of the danger system. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State") TArray<float> Gas;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State") bool bTapClosed = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State") bool bMainClosed = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State") bool bExploded = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State") float HeadGas = 0.f;

	UFUNCTION(BlueprintPure, Category = "Gas") float GetGasAt(FVector Point) const;
	UFUNCTION(BlueprintPure, Category = "Gas") bool IsLeaking() const;
	/** Storey of the first leak, counted from the lowest one. */
	UFUNCTION(BlueprintPure, Category = "Gas") int32 LeakStorey() const;
	UFUNCTION(BlueprintPure, Category = "Gas") FName GetPresetId() const;
	UFUNCTION(BlueprintPure, Category = "Gas") FName GetSpawnId() const;
	UFUNCTION(BlueprintPure, Category = "Gas") TArray<FName> GetActiveHazards() const;
	UFUNCTION(BlueprintPure, Category = "Gas") TArray<FName> GetSafeExits() const { return SafeExits; }
	UFUNCTION(BlueprintCallable, Category = "Gas") void Simulate(float Seconds);
	/** A spark. Returns true when the mixture went off. */
	UFUNCTION(BlueprintCallable, Category = "Gas") bool Spark(FVector At, FName EventId);
	void Remember(struct FCrisisMoment& Out) const;
	void Recall(const struct FCrisisMoment& In);
	bool ValveInFire() const { return Presets.IsValidIndex(ActivePresetIndex) && Presets[ActivePresetIndex].bValveInFire; }
	void CloseTap();
	void CloseMain();
	void WindowOpened();
	void PlayAt(USoundBase* Sound, const FVector& At, float Volume = 1.f, float Pitch = 1.f) const;
	ACrisisDangerSystem* GetDanger() const { return Danger; }

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void Step(float Dt);
	void Explode(int32 Space, const FVector& At);
	void UpdateSigns(float Dt);

	UPROPERTY(Transient) TObjectPtr<ACrisisDangerSystem> Danger;
	UPROPERTY(Transient) TArray<TObjectPtr<UAudioComponent>> Hiss;
	UPROPERTY(Transient) TArray<TObjectPtr<class UNiagaraComponent>> Shimmer;
	TArray<TWeakObjectPtr<ACrisisGasPoint>> Points;
	float Clock = 0.f, SignClock = 0.f, IntroClock = 0.f, FlashLeft = 0.f;
	int32 SmellStage = 0;
	bool bStarted = false, bValveWarned = false, bVented = false;
	UPROPERTY(Transient) TObjectPtr<class UPointLightComponent> Flash;
};
