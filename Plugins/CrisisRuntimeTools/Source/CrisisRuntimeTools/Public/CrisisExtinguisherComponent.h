#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CrisisExtinguisherComponent.generated.h"

class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class USceneComponent;
class UInputMappingContext;
class UInputAction;
class UNiagaraComponent;
class UNiagaraSystem;
class APawn;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UDecalComponent;
class UPrimitiveComponent;
struct FHitResult;

/** Two independent grips: tank handle and free nozzle. Gameplay events still go through GameManager. */
UCLASS(ClassGroup=(Crisis), meta=(BlueprintSpawnableComponent))
class CRISISRUNTIMETOOLS_API UCrisisExtinguisherComponent : public UActorComponent
{
 GENERATED_BODY()
public:
 UCrisisExtinguisherComponent();
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher") float GrabRadius=24.f;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher") float HoseLength=110.f;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher") float CapacitySeconds=45.f;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher") float SprayRange=330.f;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher") float SuppressionSeconds=5.f;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher") TObjectPtr<UNiagaraSystem> SpraySystem;
 /** Persistent powder on actual blocking surfaces. Runtime only; reset with the gameplay level. */
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher|Residue") TObjectPtr<UMaterialInterface> ResidueMaterial;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher|Residue") bool bLeaveResidue=true;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher|Residue", meta=(ClampMin="0.08")) float ResidueInterval=.16f;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extinguisher|Residue", meta=(ClampMin="1",ClampMax="128")) int32 MaxResiduePatches=64;
 UPROPERTY(BlueprintReadOnly, Category="Extinguisher") float RemainingSeconds=45.f;
 UPROPERTY(BlueprintReadOnly, Category="Extinguisher") bool bSpraying=false;
 UPROPERTY(BlueprintReadOnly, Category="Extinguisher") int32 BodyHand=-1;
 UPROPERTY(BlueprintReadOnly, Category="Extinguisher") int32 NozzleHand=-1;
 UFUNCTION(BlueprintCallable, Category="Extinguisher") bool TryGrab(int32 Hand, bool bNozzle);
 UFUNCTION(BlueprintCallable, Category="Extinguisher") void ReleaseHand(int32 Hand);
 UFUNCTION(BlueprintCallable, Category="Extinguisher") void SetSpray(bool bEnabled);
 UFUNCTION(BlueprintPure, Category="Extinguisher") FVector GetBodyGrabLocation() const;
 UFUNCTION(BlueprintPure, Category="Extinguisher") FVector GetNozzleLocation() const;
 UFUNCTION(BlueprintPure, Category="Extinguisher") FVector GetNozzleForward() const;
 UFUNCTION(BlueprintPure, Category="Extinguisher|Residue") int32 GetResiduePatchCount() const;
 /** Automation hook; uses exactly the same validated spray path as controller input. */
 UFUNCTION(BlueprintCallable, Category="Extinguisher|Testing") void SetTestInput(bool bEnabled, float LeftGrip, float RightGrip, float LeftTrigger, float RightTrigger);
protected:
 virtual void BeginPlay() override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;
 virtual void TickComponent(float Dt,ELevelTick Type,FActorComponentTickFunction* Fn) override;
private:
 void Build();
 bool ResolvePawn();
 bool IsRunning() const;
 bool IsHandFree(int32 Hand) const;
 void SnapHand(int32 Hand,USceneComponent* Target);
 void RestoreHand(int32 Hand);
 void UpdateToolInput();
 float ReadInput(int32 Hand,bool bTrigger) const;
 void UpdateHose();
 void ApplySpray(float Dt);
 void UpdateResidue(float Dt);
 void DepositResidue(const FHitResult& Hit);
 void Report(FName EventId);
 UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Body;
 UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Nozzle;
 UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Hose;
 UPROPERTY(Transient) TObjectPtr<USceneComponent> BodySocket;
 UPROPERTY(Transient) TObjectPtr<USceneComponent> NozzleSocket;
 UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> Spray;
 UPROPERTY(Transient) TObjectPtr<UInputMappingContext> GripContext;
 UPROPERTY(Transient) TObjectPtr<UInputMappingContext> ToolContext;
 UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> Actions;
 TWeakObjectPtr<APawn> Pawn;
 TWeakObjectPtr<AActor> Manager;
 TWeakObjectPtr<USceneComponent> Grips[2];
 TWeakObjectPtr<USceneComponent> Hands[2];
 FTransform HandRest[2];
 bool WasGrip[2]={false,false};
 bool bChecked=false;
 bool bTest=false;
 float TestInputs[4]={0,0,0,0};
 float HapticClock=0.f;
 float EventClock=0.f;
 TMap<TWeakObjectPtr<AActor>,float> Doses;
 struct FResiduePatch {
  TWeakObjectPtr<UStaticMeshComponent> Visual;
  TWeakObjectPtr<UMaterialInstanceDynamic> Material;
  TWeakObjectPtr<UPrimitiveComponent> Surface;
  FVector LocalPoint=FVector::ZeroVector;
  FVector LocalNormal=FVector::UpVector;
  float Coverage=.32f;
  float Radius=15.f;
 };
 TArray<FResiduePatch> ResiduePatches;
 float ResidueClock=0.f;
};
