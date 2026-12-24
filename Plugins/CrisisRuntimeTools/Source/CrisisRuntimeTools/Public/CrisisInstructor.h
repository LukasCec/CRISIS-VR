#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CrisisInstructor.generated.h"

class ACrisisDangerSystem;
class SWindow;

/** What the window of the instructor shows; taken from the running scenario a few times a second. */
struct FCrisisInstructorView
{
	struct FRoom
	{
		FVector2f Min, Max;
		int32 Storey = 0;
		float Smoke = 0.f, Gas = 0.f;
		bool bDark = false;
	};
	struct FMark
	{
		FVector2f At, To;
		int32 Storey = 0;
		/** 0 open door, 1 closed door, 2 fire, 3 person, 4 person who is out. */
		int32 Kind = 0;
	};
	TArray<FRoom> Rooms;
	TArray<FMark> Marks;
	FVector2f Player = FVector2f::ZeroVector;
	float Yaw = 0.f;
	int32 PlayerStorey = 0, Storeys = 1;
	bool bRunning = false;
	TArray<FString> Lines;
	FBox2f Area = FBox2f(ForceInit);
};

/**
 * A second window on the computer for whoever leads the training: the plan with smoke, gas, fires, people and the player,
 * the state of the player and a few buttons. The headset keeps its own picture. F9 or the menu opens and closes it.
 * During the experiment the window only watches, so that everybody gets the same conditions.
 */
UCLASS()
class CRISISRUNTIMETOOLS_API UCrisisInstructor : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "Instructor", meta = (WorldContext = "WorldContextObject")) static void ToggleInstructor(const UObject* WorldContextObject);
	UFUNCTION(BlueprintPure, Category = "Instructor") bool IsOpen() const { return Window.IsValid(); }
	/** 0 prepared event, 1 show the way, 2 "stay low", 3 "close the doors", 4 end. */
	UFUNCTION(BlueprintCallable, Category = "Instructor") bool Act(int32 Action);
	/** Picture of the window (tests). */
	UFUNCTION(BlueprintCallable, Category = "Instructor") bool SaveShot(const FString& File) const;

	bool MayAct() const;
	void Follow(int32 Storey) { Chosen = Storey; }
	int32 ShownStorey() const { return Chosen >= 0 ? Chosen : View.PlayerStorey; }
	const FCrisisInstructorView& GetView() const { return View; }

private:
	bool Tick(float Dt);
	void Toggle();
	void Refresh();
	ACrisisDangerSystem* FindDanger() const;

	TSharedPtr<SWindow> Window;
	FCrisisInstructorView View;
	FTSTicker::FDelegateHandle Handle;
	float Clock = 0.f;
	int32 Chosen = -1;
	bool bKey = false;
	FString Answer;
	float AnswerLeft = 0.f;
};
