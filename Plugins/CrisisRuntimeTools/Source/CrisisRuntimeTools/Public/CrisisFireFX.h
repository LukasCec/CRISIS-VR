#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisFireFX.generated.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class UDecalComponent;
class UStaticMesh;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ECrisisFireSize : uint8
{
	Small UMETA(DisplayName = "Small (bin / appliance)"),
	Medium UMETA(DisplayName = "Medium (desk / cabinet)"),
	Large UMETA(DisplayName = "Large (room corner)"),
	Intense UMETA(DisplayName = "Intense (hazard fire)")
};

UENUM(BlueprintType)
enum class ECrisisVFXQuality : uint8
{
	Low UMETA(DisplayName = "Low"),
	Medium UMETA(DisplayName = "Medium"),
	High UMETA(DisplayName = "High")
};

/** One soot / scorch decal belonging to a fire. Opacity grows with the burning time of the fire. */
USTRUCT(BlueprintType)
struct FCrisisDamageDecal
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") TObjectPtr<UMaterialInterface> Material;
	/** Relative to the fire actor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") FVector Location = FVector::ZeroVector;
	/** Decals project along their local +X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") FRotator Rotation = FRotator::ZeroRotator;
	/** X = projection depth, Y/Z = extent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") FVector Size = FVector(40.f, 100.f, 100.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") float Seed = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") float MaxOpacity = 0.8f;
	/** Seconds of burning before this decal starts to appear / until it is fully developed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") float StartSeconds = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") float FullSeconds = 90.f;
};

/**
 * One localized fire: Niagara flames (+embers), Niagara smoke plume, flickering unshadowed light and progressive soot / scorch decals.
 * If LinkedActor has a bool "bIsActive" (hazards / blockers) the fire follows it, so scenario presets show the right fires.
 * Burn damage (decals) grows with burning time in game; when the fire is switched off the soot stays (bPersistDamage).
 */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisFireSource : public AActor
{
	GENERATED_BODY()

public:
	ACrisisFireSource();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire") ECrisisFireSize Size = ECrisisFireSize::Medium;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire") float SizeScale = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire") int32 Seed = 1;
	/** 0..1 multiplies light and flame brightness; can be driven at runtime (fire growing / dying). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire", meta = (ClampMin = "0", ClampMax = "1")) float Intensity = 1.0f;
	/** Light only: lower it in levels with dimmer lamps, the flames stay the same. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire") float LightScale = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire") bool bSparks = false;
	/** Only one fire per room should cast shadows (engine limit on overlapping shadowed movable lights). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire") bool bCastLightShadows = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire") TObjectPtr<AActor> LinkedActor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire|Assets") TObjectPtr<UNiagaraSystem> FireSystem;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire|Assets") TObjectPtr<UNiagaraSystem> SmokeSystem;
	/** Real 3D flame geometry supplements Niagara sprites; it does not use sprite facing or Niagara renderer culling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire|Assets") TObjectPtr<UStaticMesh> FlameVolumeMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire|Assets") TObjectPtr<UMaterialInterface> FlameVolumeMaterial;
	/** Height above the actor where the smoke plume starts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire|Assets") float SmokeHeight = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") TArray<FCrisisDamageDecal> Damage;
	/** true: decals stay when the fire is switched off (soot persists). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") bool bPersistDamage = true;
	/** Burning time already elapsed when the game starts (static "established fire" state for presets). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") float InitialBurnSeconds = 0.f;
	/** Speed of the damage progression (1 = real time). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage") float DamageSpeed = 1.f;

	UFUNCTION(BlueprintCallable, Category = "Fire") void SetFireActive(bool bActive);
	/** Not part of this session; the linked hazard no longer lights it. */
	void Withdraw() { bExtinguished = true; bSuppressionFinalized = true; SuppressionProgress = 1.f; VisualFireStrength = 0.f; SetFireActive(false); }
	/** Already extinguished when a saved situation starts. */
	void PutOut() { bExtinguished = true; SuppressionProgress = 1.f; VisualFireStrength = 0.f; }
	/** Session-only training suppression. Does not modify preset defaults or award points. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Fire|Suppression") bool bExtinguished = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Fire|Suppression") float SuppressionProgress = 0.f;
	/** Smoothed remaining visible fire strength. Keeps the final dose from snapping visuals off. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Fire|Suppression") float VisualFireStrength = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire|Suppression", meta = (ClampMin = "0.1", ClampMax = "3")) float SuppressionResponseSeconds = 0.45f;
	UFUNCTION(BlueprintCallable, Category = "Fire|Suppression") void ApplyExtinguisherDose(float Amount);
	UFUNCTION(BlueprintPure, Category = "Fire") bool IsFireActive() const { return bFireActive; }
	UFUNCTION(BlueprintCallable, Category = "Fire") void SetQuality(ECrisisVFXQuality Quality);
	UFUNCTION(BlueprintPure, Category = "Fire") float GetBurnSeconds() const { return BurnSeconds; }

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
	virtual void BeginPlay() override;
	virtual void PostInitializeComponents() override;

private:
	void Build();
	void PollLink();
	void UpdateDecals();
	void FinishSuppression();

	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> FireFX;
	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> SmokeFX;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> FlameVolumes;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> FlameMIDs;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Light;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> FillLight;
	UPROPERTY(Transient) TArray<TObjectPtr<UDecalComponent>> Decals;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> DecalMIDs;

	bool bSuppressionFinalized = false;
	float BaseIntensity = 1000.f;
	float Clock = 0.f;
	float PollClock = 0.f;
	float BurnSeconds = 0.f;
	bool bFireActive = true;
	bool bBuilt = false;
	bool bFxLive = true;
	bool bFxSynced = false;
	ECrisisVFXQuality CurQuality = ECrisisVFXQuality::High;
};

/** Switches groups of FX actors (fire sources, Niagara actors, decals, lights) on/off following hazard / blocker actors (their bIsActive). */
USTRUCT(BlueprintType)
struct FCrisisFXLink
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FX") TObjectPtr<AActor> Source;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FX") TArray<TObjectPtr<AActor>> Targets;
	/** true: targets are shown while the source is INACTIVE. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FX") bool bInvert = false;
};

UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisFXDirector : public AActor
{
	GENERATED_BODY()

public:
	ACrisisFXDirector();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FX") TArray<FCrisisFXLink> Links;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FX") float PollSeconds = 0.4f;
	/** Global VFX scalability: Low = no embers / optional haze, Medium = no optional haze layers, High = everything. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FX") ECrisisVFXQuality Quality = ECrisisVFXQuality::High;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "FX") void Apply();
	UFUNCTION(BlueprintCallable, Category = "FX") void SetQuality(ECrisisVFXQuality NewQuality);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void ApplyQuality();
	/** An electrical panel is only a mistake while it stands in an active fire zone; elsewhere switching it off is neutral. */
	void UpdateElectricalPanels();
	TArray<TWeakObjectPtr<AActor>> ElectricalPanels;
	TArray<TWeakObjectPtr<AActor>> FireZones;
	TMap<TWeakObjectPtr<AActor>, bool> LastState;
	float Clock = 0.f;
};
