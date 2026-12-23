#include "CrisisComfort.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/TextBlock.h"
#include "CrisisLanguage.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Misc/ConfigCacheIni.h"
#include "UObject/UObjectIterator.h"

namespace
{
	const TCHAR* ComfortSection = TEXT("CrisisComfort");
	const TCHAR* ComfortKeys[] = {TEXT("bStepTurn"), TEXT("bShade"), TEXT("bSeated")};
	bool ComfortOn[] = {false, true, false};

	const float StepDegrees = 30.f;
	const float SeatHeight = 45.f;      // a seated head is about this much lower than a standing one
	const float DuckHeight = -35.f;     // low enough for clean air under the smoke and for the space under a table

	FNumericProperty* TurnRateOf(const APawn* Pawn)
	{
		return FindFProperty<FNumericProperty>(Pawn->GetClass(), TEXT("TurnRate"));
	}
}

void UCrisisComfortShade::ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings)
{
	if (Strength < 0.02f)
	{
		return;
	}
	float Value = FMath::Lerp(0.4f, 1.9f, Strength);
	// the danger effects darken the edges as well: the stronger one counts
	const AActor* Target = CameraOwner ? CameraOwner->GetViewTarget() : nullptr;
	const UCameraComponent* Camera = Target ? Target->FindComponentByClass<UCameraComponent>() : nullptr;
	if (Camera && Camera->PostProcessSettings.bOverride_VignetteIntensity)
	{
		Value = FMath::Max(Value, Camera->PostProcessSettings.VignetteIntensity);
	}
	PostProcessBlendWeight = 1.f;
	PostProcessSettings.bOverride_VignetteIntensity = true;
	PostProcessSettings.VignetteIntensity = Value;
}

bool UCrisisComfort::IsStepTurn()
{
	return ComfortOn[0];
}

bool UCrisisComfort::IsShade()
{
	return ComfortOn[1];
}

bool UCrisisComfort::IsSeated()
{
	return ComfortOn[2];
}

void UCrisisComfort::Toggle(int32 Which)
{
	if (Which < 0 || Which > 2)
	{
		return;
	}
	ComfortOn[Which] = !ComfortOn[Which];
	if (GConfig)
	{
		GConfig->SetBool(ComfortSection, ComfortKeys[Which], ComfortOn[Which], GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

void UCrisisComfort::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	for (int32 i = 0; i < 3; ++i)
	{
		if (GConfig)
		{
			GConfig->GetBool(ComfortSection, ComfortKeys[i], ComfortOn[i], GGameUserSettingsIni);
		}
	}
	TurnAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/EmergencySimulator/Input/Actions/IA_SmoothTurn.IA_SmoothTurn"));
	DuckAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/VR/Input/IA_SeatedCrouch.IA_SeatedCrouch"));
	Handle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UCrisisComfort::OnTick);
}

void UCrisisComfort::Deinitialize()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(Handle);
	Super::Deinitialize();
}

void UCrisisComfort::TurnAroundHead(APawn* Pawn, float Degrees)
{
	const UCameraComponent* Camera = Pawn ? Pawn->FindComponentByClass<UCameraComponent>() : nullptr;
	if (!Camera)
	{
		return;
	}
	const FVector Before = Camera->GetComponentLocation();
	const FRotator Add(0.f, Degrees, 0.f);
	if (AController* C = Pawn->GetController())
	{
		C->SetControlRotation(C->GetControlRotation() + Add);
	}
	Pawn->SetActorRotation(Pawn->GetActorRotation() + Add);
	FVector Shift = Before - Camera->GetComponentLocation();
	Shift.Z = 0.0;
	Pawn->AddActorWorldOffset(Shift, true);      // swept: a turn next to a wall must not push the body into it
}

void UCrisisComfort::OnTick(UWorld* World, ELevelTick Type, float Dt)
{
	if (!World || World->GetGameInstance() != GetGameInstance() || Type == LEVELTICK_TimeOnly)
	{
		return;
	}
	UpdateLabels(World);

	APlayerController* PC = World->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	FNumericProperty* Rate = Pawn ? TurnRateOf(Pawn) : nullptr;
	if (!Rate)
	{
		return;      // the main menu and the review have their own standing place
	}
	USceneComponent* Origin = nullptr;
	if (const UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>())
	{
		Origin = Camera->GetAttachParent();
	}
	if (Known != Pawn)
	{
		Known = Pawn;
		bDucked = false;
		SeatNow = 0.f;
		ShadeNow = 0.f;
		OriginZ = Origin ? float(Origin->GetRelativeLocation().Z) : 0.f;
	}

	float Turn = 0.f;
	bool bDuck = false;
	if (const ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		const UEnhancedInputLocalPlayerSubsystem* Sub = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		if (const UEnhancedPlayerInput* Input = Sub ? Sub->GetPlayerInput() : nullptr)
		{
			Turn = TurnAction ? Input->GetActionValue(TurnAction).Get<float>() : 0.f;
			bDuck = DuckAction && Input->GetActionValue(DuckAction).GetMagnitude() > 0.5f;
		}
	}

	// turning: the pawn turns smoothly by itself, so its speed is zero while steps are on
	void* RateAt = Rate->ContainerPtrToValuePtr<void>(Pawn);
	const float RateNow = float(Rate->GetFloatingPointPropertyValue(RateAt));
	if (IsStepTurn())
	{
		if (RateNow > 0.f)
		{
			SmoothRate = RateNow;
			Rate->SetFloatingPointPropertyValue(RateAt, 0.0);
		}
		if (bTurnReady && FMath::Abs(Turn) > 0.6f)
		{
			bTurnReady = false;
			TurnAroundHead(Pawn, Turn > 0.f ? StepDegrees : -StepDegrees);
		}
		else if (FMath::Abs(Turn) < 0.3f)
		{
			bTurnReady = true;
		}
	}
	else if (RateNow <= 0.f)
	{
		Rate->SetFloatingPointPropertyValue(RateAt, SmoothRate);
	}

	// darker edges
	const float Walk = FMath::Clamp(float(Pawn->GetVelocity().Size2D()) / 150.f, 0.f, 1.f);
	const float Spin = IsStepTurn() ? 0.f : FMath::Clamp(FMath::Abs(Turn), 0.f, 1.f);
	ShadeNow = FMath::FInterpConstantTo(ShadeNow, IsShade() ? FMath::Max(Walk * 0.8f, Spin) : 0.f, Dt, 4.f);
	if (APlayerCameraManager* Manager = PC->PlayerCameraManager)
	{
		UCrisisComfortShade* Shade = Cast<UCrisisComfortShade>(Manager->FindCameraModifierByClass(UCrisisComfortShade::StaticClass()));
		if (!Shade)
		{
			Shade = Cast<UCrisisComfortShade>(Manager->AddNewCameraModifier(UCrisisComfortShade::StaticClass()));
		}
		if (Shade)
		{
			Shade->Strength = ShadeNow;
		}
	}

	// seated: the whole tracked space goes up; the crouch button takes it down
	if (bDuck && bDuckReady && IsSeated())
	{
		bDucked = !bDucked;
	}
	bDucked = bDucked && IsSeated();
	bDuckReady = !bDuck;
	const float Want = !IsSeated() ? 0.f : bDucked ? DuckHeight : SeatHeight;
	if (Origin && SeatNow != Want)
	{
		SeatNow = FMath::FInterpConstantTo(SeatNow, Want, Dt, 260.f);
		FVector At = Origin->GetRelativeLocation();
		At.Z = OriginZ + SeatNow;
		Origin->SetRelativeLocation(At);
	}
}

void UCrisisComfort::UpdateLabels(UWorld* World) const
{
	if (!World->GetName().Contains(TEXT("MainMenu")))
	{
		return;
	}
	const UCrisisLanguage* Language = GetGameInstance()->GetSubsystem<UCrisisLanguage>();
	static const FName Buttons[] = {TEXT("Btn_StepTurn"), TEXT("Btn_Shade"), TEXT("Btn_Seated")};
	const FString Texts[] = {
		ComfortOn[0] ? TEXT("TURNING: IN STEPS") : TEXT("TURNING: SMOOTH"),
		ComfortOn[1] ? TEXT("DARKER EDGES: ON") : TEXT("DARKER EDGES: OFF"),
		ComfortOn[2] ? TEXT("PLAYING: SEATED") : TEXT("PLAYING: STANDING")};
	for (TObjectIterator<UTextBlock> It(RF_ClassDefaultObject | RF_ArchetypeObject); It; ++It)
	{
		const UUserWidget* Button = It->GetTypedOuter<UUserWidget>();
		const int32 i = Button ? int32(MakeArrayView(Buttons).Find(Button->GetFName())) : INDEX_NONE;
		if (i == INDEX_NONE || It->GetWorld() != World || !It->GetName().Contains(TEXT("TitleText")))
		{
			continue;
		}
		const FString Now = Language ? Language->Source(*It) : It->GetText().ToString();
		if (Now != Texts[i])
		{
			It->SetText(FText::FromString(Texts[i]));
		}
	}
}
