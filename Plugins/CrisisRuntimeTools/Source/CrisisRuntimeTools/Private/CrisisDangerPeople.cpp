// Roll-call at the assembly point: reaching the exit is not the end, the incident commander wants to know who is missing.
#include "CrisisDanger.h"

#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "CrisisPerson.h"
#include "Components/AudioComponent.h"
#include "CrisisGas.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UnrealType.h"

void ACrisisDangerSystem::ReportPerson(FName EventId)
{
	Report(EventId);
}

bool ACrisisDangerSystem::IsPersonOut(const ACrisisPerson* P) const
{
	return P && (FindSpace(P->GetActorLocation()) == INDEX_NONE
		|| (P->State == ECrisisPersonState::Following && FVector::Dist2D(P->GetActorLocation(), HeadPoint()) < 700.f && FMath::Abs(P->GetActorLocation().Z - HeadPoint().Z) < 250.f));
}

int32 ACrisisDangerSystem::CountPeople(bool bOut) const
{
	int32 N = 0;
	for (TActorIterator<ACrisisPerson> It(GetWorld()); It; ++It)
	{
		N += It->bTakesPart && IsPersonOut(*It) == bOut;
	}
	return N;
}

void ACrisisDangerSystem::BeginRollCall()
{
	if (!bRollCall || RollStep >= 0)
	{
		return;
	}
	if (CallStep >= 0 && CallStep < 3)
	{
		EndCall(false);
	}
	RollStep = 0;
	RollClock = 0.f;
	ShowNotice(TEXT("YOU ARE OUT.\nTHE INCIDENT COMMANDER IS COMING"), 3.f);
}

void ACrisisDangerSystem::UpdateRollCall(float Dt)
{
	if (!bRollCall || RollStep >= 2)
	{
		return;
	}
	if (RollStep < 0)
	{
		const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
		for (TActorIterator<AActor> It(GetWorld()); It && Pawn; ++It)
		{
			if (It->GetClass()->GetName() != TEXT("BP_SafeExit_C"))
			{
				continue;
			}
			const FBoolProperty* Active = FindFProperty<FBoolProperty>(It->GetClass(), TEXT("bIsActiveSafeExit"));
			const UBoxComponent* Box = It->FindComponentByClass<UBoxComponent>();
			if (!Active || !Active->GetPropertyValue_InContainer(*It) || !Box || !Box->IsOverlappingActor(Pawn))
			{
				continue;
			}
			BeginRollCall();
			return;
		}
		return;
	}
	RollClock += Dt;
	if (RollStep == 0)
	{
		// a moment for those who walk behind the player
		if (RollClock > 3.5f)
		{
			RollStep = 1;
			RollClock = 0.f;
			PlacePanel(Camera ? Camera->GetForwardVector() : FVector::ForwardVector);
			SetPanel(TEXT("ROLL-CALL.\nIS ANYONE STILL INSIDE?"), {TEXT("NO, EVERYONE IS OUT"), Gas ? TEXT("YES, IN THE BASEMENT") : TEXT("YES, GROUND FLOOR"), Gas ? TEXT("YES, GROUND FLOOR") : TEXT("YES, FIRST FLOOR"), Gas ? TEXT("YES, FIRST FLOOR") : TEXT("YES, SECOND FLOOR"), TEXT("I DO NOT KNOW")});
		}
		return;
	}
	const int32 Pick = PollPanel(Dt);
	if (Pick != INDEX_NONE)
	{
		AnswerRollCall(Pick);
	}
	else if (RollClock > 30.f)
	{
		AnswerRollCall(4);
	}
}

bool ACrisisDangerSystem::AnswerRollCall(int32 Option)
{
	if (RollStep != 1 || Option < 0 || Option > 4)
	{
		return false;
	}
	RollStep = 2;
	HidePanel();
	int32 Missing = 0;
	bool bFloorRight = false;
	for (TActorIterator<ACrisisPerson> It(GetWorld()); It; ++It)
	{
		if (!It->bTakesPart)
		{
			continue;
		}
		if (IsPersonOut(*It))
		{
			if (FindSpace(It->StartPoint) != INDEX_NONE)
			{
				Report(TEXT("PersonLedOut"));
			}
		}
		else
		{
			++Missing;
			bFloorRight |= StoreyOf(float(It->GetActorLocation().Z)) == Option - 1;
		}
	}
	// injured people cannot walk: they are always still inside
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->GetClass()->GetName() == TEXT("BP_QuakeInjuredPerson_C") && !It->IsHidden())
		{
			++Missing;
			bFloorRight |= StoreyOf(float(It->GetActorLocation().Z) + 30.f) == Option - 1;
		}
	}
	// informed counts, not heroic: an exact report about somebody left behind is as good as leading them out
	if (Option == 4)
	{
		Report(TEXT("RollCallUnknown"));
	}
	else
	{
		Report((Option == 0 ? Missing == 0 : bFloorRight) ? TEXT("RollCallAccurate") : TEXT("RollCallWrong"));
	}
	FinishScenario(true);
	return true;
}
