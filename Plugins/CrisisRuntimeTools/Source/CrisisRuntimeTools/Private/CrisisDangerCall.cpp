// Emergency call: a short conversation with the dispatcher instead of a single button.
// What the player noticed decides how soon and how well the help arrives.
#include "CrisisLanguage.h"
#include "CrisisDanger.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "CrisisFireFX.h"
#include "CrisisGas.h"
#include "Components/AudioComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"

static const FColor CallPlain(255, 235, 190);
static const FColor CallPicked(90, 255, 150);
static constexpr float CallRow = 8.5f;           // cm between the answers
static constexpr float CallHalfWidth = 21.f;
static constexpr float CallDwell = 0.55f;        // seconds a hand has to stay on an answer
static constexpr float CallPatience = 25.f;      // seconds the dispatcher waits for an answer

int32 ACrisisDangerSystem::StoreyOf(float Z) const
{
	TArray<float> Floors;
	for (const FCrisisSpace& S : Spaces)
	{
		const float F = float(S.Min.Z);
		if (!Floors.ContainsByPredicate([F](float O) { return FMath::Abs(O - F) < 150.f; }))
		{
			Floors.Add(F);
		}
	}
	Floors.Sort();
	int32 R = 0;
	for (int32 i = 0; i < Floors.Num(); ++i)
	{
		if (Z >= Floors[i] - 30.f)
		{
			R = i;
		}
	}
	return R;
}

void ACrisisDangerSystem::PlacePanel(FVector Direction)
{
	if (!CallRoot)
	{
		CallRoot = NewObject<USceneComponent>(this);
		CallRoot->SetupAttachment(GetRootComponent());
		CallRoot->RegisterComponent();
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		for (int32 i = 0; i < 6; ++i)      // the question and up to five answers
		{
			UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
			T->SetupAttachment(CallRoot);
			T->RegisterComponent();
			T->SetHorizontalAlignment(EHTA_Center);
			T->SetVerticalAlignment(EVRTA_TextCenter);
			T->SetWorldSize(i == 0 ? 3.2f : 3.f);
			T->SetRelativeLocation(FVector(0.8, 0, i == 0 ? 11.0 : -CallRow * (i - 1)));
			T->SetCastShadow(false);
			if (NoticeMaterial)
			{
				T->SetTextMaterial(NoticeMaterial);
			}
			CallTexts.Add(T);
			UStaticMeshComponent* B = NewObject<UStaticMeshComponent>(this);
			B->SetupAttachment(CallRoot);
			B->RegisterComponent();
			B->SetStaticMesh(Cube);
			B->SetRelativeLocation(FVector(0, 0, i == 0 ? 11.0 : -CallRow * (i - 1)));
			B->SetRelativeScale3D(FVector(0.01, CallHalfWidth * 2 / 100.0, (i == 0 ? 11.0 : CallRow - 1.2) / 100.0));
			B->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			B->SetCastShadow(false);
			if (NoticeBackMaterial)
			{
				B->SetMaterial(0, NoticeBackMaterial);
			}
			CallBacks.Add(B);
		}
	}
	// within arm's reach, but never inside the wall that carries the phone
	const FVector Head = HeadPoint();
	const FVector Flat = Direction.GetSafeNormal2D();
	float Reach = 48.f;
	FHitResult Hit;
	FCollisionQueryParams Query(FName(TEXT("CrisisCall")), false, UGameplayStatics::GetPlayerPawn(this, 0));
	if (GetWorld()->LineTraceSingleByChannel(Hit, Head, Head + Flat * 70.f, ECC_Visibility, Query))
	{
		Reach = FMath::Clamp(Hit.Distance - 10.f, 25.f, Reach);
	}
	CallRoot->SetWorldLocationAndRotation(Head + Flat * Reach - FVector(0, 0, 16), (-Flat).Rotation());
}

void ACrisisDangerSystem::SetPanel(const FString& Question, const TArray<FString>& Options)
{
	CallOptions = Options;
	CallHover = INDEX_NONE;
	CallHoverTime = 0.f;
	bCallArmed = false;
	for (int32 i = 0; i < CallTexts.Num(); ++i)
	{
		const bool bUsed = i == 0 || CallOptions.IsValidIndex(i - 1);
		CallTexts[i]->SetVisibility(bUsed);
		CallBacks[i]->SetVisibility(bUsed);
		if (bUsed)
		{
			UCrisisLanguage::Write(CallTexts[i], i == 0 ? Question : CallOptions[i - 1]);
			CallTexts[i]->SetTextRenderColor(i == 0 ? FColor::White : CallPlain);
		}
	}
}

void ACrisisDangerSystem::HidePanel()
{
	for (int32 i = 0; i < CallTexts.Num(); ++i)
	{
		CallTexts[i]->SetVisibility(false);
		CallBacks[i]->SetVisibility(false);
	}
}

void ACrisisDangerSystem::BeginCall(AActor* Phone)
{
	if (!Phone || !Camera || CallStep >= 0)
	{
		return;
	}
	CallPhone = Phone;
	CallGood = CallBad = 0;
	HelpDelay = 0.f;
	if (Gas && Gas->GetGasAt(Phone->GetActorLocation() + FVector(0, 0, 120)) > 0.3f)
	{
		Report(TEXT("CalledFromGas"));
		if (Gas->Spark(Phone->GetActorLocation() + FVector(0, 0, 120), TEXT("IgnitionSourceActivated")))
		{
			return;
		}
	}
	PlacePanel(Phone->GetActorLocation() - HeadPoint());      // towards the phone, wherever the player happens to look
	AskCall(0);
}

void ACrisisDangerSystem::AskCall(int32 Step)
{
	CallStep = Step;
	CallClock = 0.f;
	if (Gas)
	{
		if (Step == 0)
		{
			SetPanel(TEXT("EMERGENCY LINE.\nWHAT HAPPENED?"), {TEXT("GAS IS ESCAPING"), TEXT("SOMETHING IS BURNING"), TEXT("I AM NOT SURE")});
		}
		else if (Step == 1)
		{
			SetPanel(TEXT("WHERE DOES THE\nGAS COME FROM?"), {TEXT("BASEMENT"), TEXT("GROUND FLOOR"), TEXT("FIRST FLOOR"), TEXT("I AM NOT SURE")});
		}
		else
		{
			SetPanel(TEXT("IS THE MAIN GAS\nVALVE CLOSED?"), {TEXT("YES, IT IS CLOSED"), TEXT("NO, IT IS OPEN"), TEXT("I AM NOT SURE")});
		}
		return;
	}
	static const TCHAR* Questions[] = {TEXT("EMERGENCY LINE.\nWHERE ARE YOU?"), TEXT("WHERE IS\nTHE FIRE?"), TEXT("CAN YOU GET OUT\nBY YOURSELF?")};
	if (Step < 2)
	{
		SetPanel(Questions[Step], {TEXT("GROUND FLOOR"), TEXT("FIRST FLOOR"), TEXT("SECOND FLOOR"), TEXT("I AM NOT SURE")});
	}
	else
	{
		SetPanel(Questions[Step], {TEXT("YES, I AM LEAVING"), TEXT("NO, I AM CUT OFF")});
	}
}

bool ACrisisDangerSystem::AnswerCall(int32 Option)
{
	if (CallStep < 0 || CallStep > 2 || !CallOptions.IsValidIndex(Option))
	{
		return false;
	}
	if (Gas)
	{
		const bool bUnsure = Option == (CallStep == 1 ? 3 : 2);
		const bool bRight = CallStep == 0 ? Option == 0 || (Option == 1 && Gas->ValveInFire()) : CallStep == 1 ? Option == Gas->LeakStorey() : (Option == 0) == Gas->bMainClosed;
		if (!bUnsure)
		{
			(bRight ? CallGood : CallBad)++;
		}
		CallStep < 2 ? AskCall(CallStep + 1) : EndCall(true);
		return true;
	}
	if (CallStep == 0)
	{
		// the crew goes where it was sent
		if (Option == 3)
		{
			HelpDelay += 45.f;
		}
		else if (CallPhone.IsValid() && Option == StoreyOf(CallPhone->GetActorLocation().Z + 30.f))
		{
			++CallGood;
		}
		else
		{
			++CallBad;
			HelpDelay += 90.f;
		}
	}
	else if (CallStep == 1)
	{
		bool bRight = false;
		for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
		{
			bRight |= F.IsValid() && F->IsFireActive() && StoreyOf(F->GetActorLocation().Z + 30.f) == Option;
		}
		// an honest "not sure" costs nothing; a wrong floor sends the hoses to the wrong place
		if (Option != 3)
		{
			(bRight ? CallGood : CallBad)++;
			HelpDelay += bRight ? -30.f : 40.f;
		}
	}
	else
	{
		HelpDelay += Option == 1 ? -20.f : 0.f;      // a trapped person goes first
		EndCall(true);
		return true;
	}
	AskCall(CallStep + 1);
	return true;
}

void ACrisisDangerSystem::EndCall(bool bComplete)
{
	CallStep = 3;
	HidePanel();
	if (!bComplete)
	{
		HelpDelay += 45.f;
	}
	HelpClock = 0.f;
	Report(!bComplete ? TEXT("EmergencyCallCutShort") : CallBad > 0 ? TEXT("EmergencyCallWrong") : CallGood == (Gas ? 3 : 2) ? TEXT("EmergencyCallAccurate") : TEXT("EmergencyCallVague"));
	if (Gas)
	{
		if (bComplete && CallPhone.IsValid() && FindSpace(CallPhone->GetActorLocation() + FVector(0, 0, 100)) == INDEX_NONE)
		{
			Report(TEXT("GasLeakReported"));
		}
		ShowNotice(TEXT("THE GAS SERVICE IS ON THE WAY\nGO TO THE ASSEMBLY POINT\nAND LET NOBODY BACK IN"), 8.f);
		return;
	}
	ShowNotice(TEXT("HELP IS ON THE WAY\nEXITS CUT OFF? ENTER A ROOM,\nCLOSE THE DOOR, STAY LOW"), 9.f);
}

void ACrisisDangerSystem::UpdateCall(float Dt)
{
	if (CallStep < 0 || CallStep > 2)
	{
		return;
	}
	CallClock += Dt;
	if (CallClock > CallPatience || !CallPhone.IsValid() || FVector::Dist2D(HeadPoint(), CallPhone->GetActorLocation()) > 260.f)
	{
		EndCall(false);      // walked away or said nothing: the line is dropped
		return;
	}
	const int32 Pick = PollPanel(Dt);
	if (Pick != INDEX_NONE)
	{
		AnswerCall(Pick);
	}
}

/** The answer chosen in this frame (a hand held on it, or a number key), otherwise INDEX_NONE. */
int32 ACrisisDangerSystem::PollPanel(float Dt)
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	static const FKey Digits[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five};
	for (int32 i = 0; PC && i < CallOptions.Num(); ++i)
	{
		if (PC->WasInputKeyJustPressed(Digits[i]))
		{
			return i;
		}
	}
	int32 Over = INDEX_NONE;
	bool bLeft = false;
	if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
	{
		TArray<USceneComponent*> Parts;
		Pawn->GetComponents(Parts);
		for (const USceneComponent* C : Parts)
		{
			const FString Name = C->GetName();
			const bool bLeftHand = Name == TEXT("MotionControllerLeftGrip");
			if (!bLeftHand && Name != TEXT("MotionControllerRightGrip"))
			{
				continue;
			}
			const FVector P = CallRoot->GetComponentTransform().InverseTransformPosition(C->GetComponentLocation());
			if (FMath::Abs(P.X) > 13.0 || FMath::Abs(P.Y) > CallHalfWidth)
			{
				continue;
			}
			const int32 Row = FMath::RoundToInt32(float(-P.Z) / CallRow);
			if (P.Z < CallRow * 0.5 && CallOptions.IsValidIndex(Row))
			{
				Over = Row;
				bLeft = bLeftHand;
			}
		}
	}
	if (Over == INDEX_NONE)
	{
		bCallArmed = true;      // the hand left the panel once since the question appeared
	}
	if (!bCallArmed)
	{
		return INDEX_NONE;
	}
	if (Over != CallHover)
	{
		for (int32 i = 0; i < CallOptions.Num(); ++i)
		{
			CallTexts[i + 1]->SetTextRenderColor(i == Over ? CallPicked : CallPlain);
		}
		CallHover = Over;
		CallHoverTime = 0.f;
		return INDEX_NONE;
	}
	if (Over == INDEX_NONE)
	{
		return INDEX_NONE;
	}
	CallHoverTime += Dt;
	if (CallHoverTime >= CallDwell)
	{
		if (PC)
		{
			PC->PlayDynamicForceFeedback(0.5f, 0.12f, bLeft, bLeft, !bLeft, !bLeft);
		}
		return Over;
	}
	return INDEX_NONE;
}
