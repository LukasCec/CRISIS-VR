#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisTutorial.generated.h"

class UMaterialInterface;
class USoundBase;
class UStaticMeshComponent;
class UTextRenderComponent;

UENUM(BlueprintType)
enum class ECrisisTutorialKind : uint8
{
	Reach,        // walk into the area
	OpenDoor,     // Target: a door, opened by the player
	Crouch,       // head below the smoke inside the area
	TouchDoor,    // Target: a door that has to be felt with the hand
	Person,       // Target: a person who has to be won over
	Sort,         // Target: folders and a tray (CrisisErrand), everything in the tray
	Press,        // Target: something to point at and press; Unlocks may be a light
	Spray         // Target: an extinguisher; the jet has to meet the area
};

USTRUCT(BlueprintType)
struct FCrisisTutorialStep
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Step") ECrisisTutorialKind Kind = ECrisisTutorialKind::Reach;
	/** "|" breaks the line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Step") FString Text;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Step") FTransform Board;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Step") FVector AreaMin = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Step") FVector AreaMax = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Step") TObjectPtr<AActor> Target;
	/** Unlocked when the step is done. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Step") TObjectPtr<AActor> Unlocks;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Step") float Seconds = 0.5f;
};

/** Leads a new player through the basic skills, one board at a time. The next door stays locked until the skill has been shown. */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisTutorial : public AActor
{
	GENERATED_BODY()

public:
	ACrisisTutorial();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tutorial") TArray<FCrisisTutorialStep> Steps;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tutorial") FName NextLevel = TEXT("/Game/MainMenu/Levels/L_MainMenu");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tutorial") TObjectPtr<UMaterialInterface> TextMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tutorial") TObjectPtr<UMaterialInterface> BackMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tutorial") TObjectPtr<USoundBase> DoneSound;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tutorial") int32 Current = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tutorial") bool bFinished = false;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void ShowBoard(int32 Index, bool bDone);
	bool IsDoing(const FCrisisTutorialStep& S, const FVector& Head, float Dt) const;
	static void SetLocked(AActor* Door, bool bLocked);
	/** Whatever a later step needs stays quiet until its turn. */
	static void SetReady(AActor* Target, bool bReady);

	UPROPERTY(Transient) TArray<TObjectPtr<UTextRenderComponent>> Texts;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Backs;
	float Held = 0.f, Leave = -1.f, Start = 0.f;
};
