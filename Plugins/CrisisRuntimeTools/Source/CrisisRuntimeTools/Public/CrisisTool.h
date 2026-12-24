#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisTool.generated.h"

class ACrisisDangerSystem;
class ACrisisGasController;
class ACrisisGasPoint;
class USoundBase;
class UCrisisDoorHandleComponent;
class UMaterialInterface;
class UStaticMeshComponent;
class UTextRenderComponent;

UENUM(BlueprintType)
enum class ECrisisToolKind : uint8
{
	/** Escape hood: held to the head it filters the smoke for a while. */
	Hood,
	/** Towel: soaked at a sink and laid at a closed door it stops the leak. */
	Towel,
	/** Gas detector: beeps faster the more gas is in the air. */
	GasDetector,
	/** Key for the main gas valve: put on and turned by a quarter. */
	ValveKey,
	/** Fire blanket: spread with both hands and laid over a small fire. */
	FireBlanket,
	/** Emergency hammer: breaks the marked glass near its edge. */
	EmergencyHammer
};

/** Safety glass in the outer wall that may be broken in an emergency. The middle gives way last, the edge first. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisBreakGlass : public AActor
{
	GENERATED_BODY()

public:
	ACrisisBreakGlass();

	/** Width along local Y and height, in cm. The origin is the middle of the lower edge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Glass") FVector2D Size = FVector2D(320, 300);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Glass") TObjectPtr<UMaterialInterface> GlassMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Glass") TObjectPtr<UMaterialInterface> TextMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Glass") TObjectPtr<UMaterialInterface> CrackMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Glass") TObjectPtr<class UStaticMesh> ShardMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Glass") TObjectPtr<USoundBase> HitSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Glass") TObjectPtr<USoundBase> BreakSound;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Glass") bool bBroken = false;
	/** 1 = gives way. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Glass") float Damage = 0.f;

	/** The tip of the hammer moved from one point to the other. Returns true when it struck the pane. */
	bool Strike(const FVector& From, const FVector& To, float Dt);
	UFUNCTION(BlueprintCallable, Category = "Glass") void Shatter(bool bQuiet = false);

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

private:
	void Shape();

	UPROPERTY(VisibleAnywhere, Category = "Glass") TObjectPtr<UStaticMeshComponent> Pane;
	UPROPERTY(VisibleAnywhere, Category = "Glass") TObjectPtr<UTextRenderComponent> Label;
	UPROPERTY(VisibleAnywhere, Category = "Glass") TObjectPtr<UStaticMeshComponent> ShardsIn;
	UPROPERTY(VisibleAnywhere, Category = "Glass") TObjectPtr<UStaticMeshComponent> ShardsOut;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Cracks;
	double LastHit = -10.0;
};

/** A small tool carried in one hand. It stays where it is let go. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisTool : public AActor
{
	GENERATED_BODY()

public:
	ACrisisTool();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") ECrisisToolKind Kind = ECrisisToolKind::Hood;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") float GrabRadius = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") float HoodSeconds = 75.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") TObjectPtr<UMaterialInterface> BodyMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") TObjectPtr<UMaterialInterface> DetailMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") TObjectPtr<UMaterialInterface> WetMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") TObjectPtr<UMaterialInterface> PlateMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") TObjectPtr<UMaterialInterface> TextMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tool") TObjectPtr<USoundBase> BeepSound;
	/** -1 free, 0 left, 1 right. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tool") int32 HeldHand = -1;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tool") bool bWet = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tool") bool bUsed = false;
	/** Test hooks, OR-ed with the real grips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGripLeft = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGripRight = false;

	UFUNCTION(BlueprintPure, Category = "Tool") FVector GetToolLocation() const;

	void Remember(struct FCrisisMoment& Out) const;
	void Recall(const struct FCrisisMoment& In);
	/** The blanket is held open between both hands. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tool") bool bSpread = false;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void Shape();
	void LetGo();
	void Pulse(int32 Hand, float Amplitude);
	bool SealDoor(const FVector& At);
	void UpdateDetector(float Dt);
	void UpdateKey(const USceneComponent* Hand);
	void UpdateBlanket(const FVector& Own, const FVector& Other, bool bBoth, float Dt);
	void UpdateHammer(float Dt);
	/** The blanket lies over what burned. */
	void Drape(const FTransform& At);
	bool bMoved = false, bTooBig = false;
	float CoverClock = 0.f;
	FVector LastTip = FVector::ZeroVector;
	UPROPERTY(Transient) TArray<TObjectPtr<ACrisisBreakGlass>> Panes;
	FVector BodySize() const;

	UPROPERTY(VisibleAnywhere, Category = "Tool") TObjectPtr<UStaticMeshComponent> Plate;
	UPROPERTY(VisibleAnywhere, Category = "Tool") TObjectPtr<UTextRenderComponent> Label;
	UPROPERTY(VisibleAnywhere, Category = "Tool") TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "Tool") TObjectPtr<UStaticMeshComponent> Detail;
	UPROPERTY(VisibleAnywhere, Category = "Tool") TObjectPtr<UTextRenderComponent> Screen;
	UPROPERTY(Transient) TObjectPtr<ACrisisDangerSystem> Danger;
	UPROPERTY(Transient) TObjectPtr<ACrisisGasController> Gas;
	UPROPERTY(Transient) TArray<TObjectPtr<ACrisisGasPoint>> Valves;
	UPROPERTY(Transient) TArray<TObjectPtr<UCrisisDoorHandleComponent>> Doors;
	TWeakObjectPtr<UCrisisDoorHandleComponent> Sealed;
	TArray<FVector> Sinks;
	bool bPrev[2] = {false, false};
	bool bHinted = false;
	float BeepClock = 0.f, KeyAngle = 0.f;
	bool bEngaged = false;
	float SoakClock = 0.f, PulseLeft = 0.f;
	int32 PulseHand = 0;
};
