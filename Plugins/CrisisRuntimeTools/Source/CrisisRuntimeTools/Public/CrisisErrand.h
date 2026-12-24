#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisErrand.generated.h"

class ACrisisDangerSystem;
class UMaterialInterface;
class UStaticMeshComponent;

/** An ordinary job at the start of the fire scenario: folders lying around the room belong into a tray. The fire interrupts it. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisErrand : public AActor
{
	GENERATED_BODY()

public:
	ACrisisErrand();

	/** Where the folders lie, relative to the tray (= the actor). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Errand") TArray<FTransform> Folders;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Errand") TArray<TObjectPtr<UMaterialInterface>> FolderMaterials;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Errand") TObjectPtr<UMaterialInterface> PaperMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Errand") TObjectPtr<UMaterialInterface> TrayMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Errand") float GrabRadius = 24.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Errand") int32 Done = 0;
	/** Test hooks, OR-ed with the real grips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGripLeft = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bDebugGripRight = false;

	UFUNCTION(BlueprintPure, Category = "Errand") FVector GetFolderLocation(int32 Index) const;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void Build();
	void LetGo(int32 Hand);
	void Pulse(int32 Hand, float Amplitude);

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Covers;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient) TObjectPtr<ACrisisDangerSystem> Danger;
	TArray<bool> InTray;
	int32 Held[2] = {-1, -1};
	bool bPrev[2] = {false, false};
	float PulseLeft[2] = {0.f, 0.f};
};
