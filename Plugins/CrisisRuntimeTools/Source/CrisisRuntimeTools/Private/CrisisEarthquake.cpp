#include "CrisisEarthquake.h"
#include "CrisisLanguage.h"
#include "CrisisMoment.h"
#include "CrisisDanger.h"
#include "CrisisProfile.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/AudioComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "NavigationSystem.h"
#include "Components/LightComponent.h"
#include "EngineUtils.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "InputCoreTypes.h"
#include "Components/SpotLightComponent.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
namespace {
bool Bool(UObject* O,const TCHAR* N,bool D=false){auto* P=O?FindFProperty<FBoolProperty>(O->GetClass(),N):nullptr;return P?P->GetPropertyValue_InContainer(O):D;}
int32 Int(UObject* O,const TCHAR* N,int32 D=0){if(!O)return D;auto* P=O->GetClass()->FindPropertyByName(N);if(auto* E=CastField<FEnumProperty>(P))return E->GetUnderlyingProperty()->GetSignedIntPropertyValue(E->ContainerPtrToValuePtr<void>(O));if(auto* V=CastField<FNumericProperty>(P))return V->GetSignedIntPropertyValue(V->ContainerPtrToValuePtr<void>(O));return D;}
void SetInt(UObject* O,const TCHAR* N,int32 V){if(!O)return;auto* P=O->GetClass()->FindPropertyByName(N);if(auto* E=CastField<FEnumProperty>(P))E->GetUnderlyingProperty()->SetIntPropertyValue(E->ContainerPtrToValuePtr<void>(O),int64(V));else if(auto* I=CastField<FNumericProperty>(P))I->SetIntPropertyValue(I->ContainerPtrToValuePtr<void>(O),int64(V));}
void SetBool(UObject* O,const TCHAR* N,bool V){if(auto* P=O?FindFProperty<FBoolProperty>(O->GetClass(),N):nullptr)P->SetPropertyValue_InContainer(O,V);}
void SetReal(UObject* O,const TCHAR* N,double V){if(auto* P=O?FindFProperty<FNumericProperty>(O->GetClass(),N):nullptr)if(P->IsFloatingPoint())P->SetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(O),V);}
void LockDoor(AActor* Door){if(!Door)return;if(auto* F=Door->FindFunction(TEXT("SetLocked"))){FStructOnScope Args(F);for(TFieldIterator<FBoolProperty>P(F);P;++P)if(P->HasAnyPropertyFlags(CPF_Parm))P->SetPropertyValue_InContainer(Args.GetStructMemory(),true);Door->ProcessEvent(F,Args.GetStructMemory());}}
}
ACrisisEarthquakeController::ACrisisEarthquakeController(){SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));Rumble=CreateDefaultSubobject<UAudioComponent>(TEXT("Rumble"));Rumble->SetupAttachment(RootComponent);Rumble->bAutoActivate=false;PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.1f;}
void ACrisisEarthquakeController::PostInitializeComponents(){Super::PostInitializeComponents();if(!GetWorld()->IsGameWorld())return;auto* GI=GetGameInstance();SetInt(GI,TEXT("SelectedScenario"),3);SetBool(GI,TEXT("bScenarioSelectionValid"),true);UCrisisProfile::ApplyGroupMode(GI);if(Int(GI,TEXT("SelectedMode"))==0)SetInt(GI,TEXT("SelectedMode"),1);SetBool(GI,TEXT("bModeSelectionValid"),true);if(auto*Prof=GI?GI->GetSubsystem<UCrisisProfile>():nullptr){const int32 I=UCrisisProfile::PresetForLevel(3,Prof->GetLevel(3));if(Presets.IsValidIndex(I))AdaptivePresetIndex=I;}ActivePresetIndex=Int(GI,TEXT("SelectedMode"))==2?AdaptivePresetIndex:StaticPresetIndex;if(Bool(GI,TEXT("bRetryPresetValid")))ActivePresetIndex=Int(GI,TEXT("RetryPresetIndex"),ActivePresetIndex);ActivePresetIndex=FMath::Clamp(ActivePresetIndex,0,FMath::Max(0,Presets.Num()-1));SetBool(GI,TEXT("bRetryPresetValid"),false);if(Presets.IsValidIndex(ActivePresetIndex)){const auto&P=Presets[ActivePresetIndex];ChosenSpawn=P.SpawnCandidates.Num()?P.SpawnCandidates[FMath::RandRange(0,P.SpawnCandidates.Num()-1)]:P.SpawnId;}}
void ACrisisEarthquakeController::BeginPlay(){Super::BeginPlay();Rumble->SetSound(RumbleSound);Phase=ECrisisQuakePhase::Calm;
 // Mains / emergency circuits are found by actor tag; emergency lights stay dark until the mains fail.
 for(TActorIterator<AActor>It(GetWorld());It;++It){const bool Main=It->ActorHasTag(TEXT("MainPower")),Emerg=It->ActorHasTag(TEXT("EmergencyPower"));if(!Main&&!Emerg)continue;TArray<ULightComponent*>Ls;It->GetComponents(Ls);for(ULightComponent*L:Ls){(Main?MainLights:EmergencyLights).Add(L);if(Emerg)L->SetVisibility(false);}}}
bool ACrisisEarthquakeController::IsShaking()const{return Phase==ECrisisQuakePhase::InitialTremor||Phase==ECrisisQuakePhase::StrongShaking||Phase==ECrisisQuakePhase::Aftershock;}
bool ACrisisEarthquakeController::IsRunning()const{return Manager&&Bool(Manager,TEXT("bScenarioRunning"))&&!bStopped;}
float ACrisisEarthquakeController::GetIntensity()const{float K=Presets.IsValidIndex(ActivePresetIndex)?Presets[ActivePresetIndex].Intensity:.6f;return Phase==ECrisisQuakePhase::StrongShaking?K:Phase==ECrisisQuakePhase::Aftershock?K*.65f:Phase==ECrisisQuakePhase::InitialTremor?K*.2f:0;}
FName ACrisisEarthquakeController::GetPresetId()const{return Presets.IsValidIndex(ActivePresetIndex)?Presets[ActivePresetIndex].PresetId:NAME_None;}
FName ACrisisEarthquakeController::GetSpawnId()const{if(!ChosenSpawn.IsNone())return ChosenSpawn;return Presets.IsValidIndex(ActivePresetIndex)?Presets[ActivePresetIndex].SpawnId:NAME_None;}
AActor* ACrisisEarthquakeController::ChooseStart()const{for(TActorIterator<APlayerStart> It(GetWorld());It;++It)if(It->ActorHasTag(GetSpawnId()))return *It;return nullptr;}
TArray<FName> ACrisisEarthquakeController::GetActiveHazards()const{TArray<FName> Out;for(TActorIterator<ACrisisQuakeElement>It(GetWorld());It;++It)if((It->PresetMask&(1<<ActivePresetIndex))&&It->Kind!=ECrisisQuakeElementKind::Cover&&It->Kind!=ECrisisQuakeElementKind::Assembly)Out.Add(It->HazardId);return Out;}
TArray<FName> ACrisisEarthquakeController::GetSafeExits()const{TArray<FName> Out;for(TActorIterator<ACrisisQuakeElement>It(GetWorld());It;++It)if((It->PresetMask&(1<<ActivePresetIndex))&&It->Kind==ECrisisQuakeElementKind::Assembly&&It->bSafeExit)Out.Add(It->HazardId);return Out;}
FVector ACrisisEarthquakeController::PlayerPoint()const{APawn* P=UGameplayStatics::GetPlayerPawn(this,0);if(!P)return FVector(0,0,-100000);if(auto*C=P->FindComponentByClass<UCameraComponent>())return C->GetComponentLocation();return P->GetActorLocation();}
bool ACrisisEarthquakeController::IsCovered()const{if(CoverActor&&bCoverExplicit){const FVector D=PlayerPoint()-CoverActor->GetActorLocation();if(D.Size2D()<180&&FMath::Abs(D.Z)<200)return true;}for(TActorIterator<ACrisisQuakeElement>It(GetWorld());It;++It)if(It->Kind==ECrisisQuakeElementKind::Cover&&It->ContainsPlayer())return true;return false;}
void ACrisisEarthquakeController::ReportEvent(FName Id,AActor* Source){if(!IsRunning())return;UFunction* F=Manager->FindFunction(TEXT("ReportInteractionEvent"));if(!F)return;FStructOnScope Args(F);for(TFieldIterator<FProperty>P(F);P;++P){if(!P->HasAnyPropertyFlags(CPF_Parm))continue;if(auto*N=CastField<FNameProperty>(*P))N->SetPropertyValue_InContainer(Args.GetStructMemory(),Id);else if(auto*O=CastField<FObjectPropertyBase>(*P))O->SetObjectPropertyValue_InContainer(Args.GetStructMemory(),P->GetName()==TEXT("SourceActor")?Source:UGameplayStatics::GetPlayerPawn(this,0));}Manager->ProcessEvent(F,Args.GetStructMemory());
 // the body feels what the log records
 if(!Danger)for(TActorIterator<ACrisisDangerSystem>It(GetWorld());It;++It){Danger=*It;break;}
 if(Danger){if(Id==TEXT("FallingObjectImpact"))Danger->Hurt(.35f);else if(Id==TEXT("ElectricalHazardContact"))Danger->Hurt(.45f);else if(Id==TEXT("DangerousWindowApproached"))Danger->Hurt(.15f);}}
bool ACrisisEarthquakeController::HandNear(const FVector& Point,float Radius)const{APawn*P=UGameplayStatics::GetPlayerPawn(this,0);if(!P)return false;TArray<USceneComponent*>Cs;P->GetComponents(Cs);for(const USceneComponent*C:Cs){const FString N=C->GetName();if((N==TEXT("MotionControllerLeftGrip")||N==TEXT("MotionControllerRightGrip"))&&FVector::Dist(C->GetComponentLocation(),Point)<Radius)return true;}return false;}
// Helping someone takes time and closeness; leaving or another tremor interrupts it, progress is kept.
// Bleeding: press with both hands, then wind the bandage. Unconscious (actor tag "Unconscious"): listen to the breathing, then turn on the side.
void ACrisisEarthquakeController::UpdateAid(float Dt)
{
	if (!AidTarget)
	{
		return;
	}
	const FVector At = AidTarget->GetActorLocation(), Head = PlayerPoint(), To = Head - At;
	const bool bUnconscious = AidTarget->ActorHasTag(TEXT("Unconscious"));
	if (!AidText)
	{
		AidText = NewObject<UTextRenderComponent>(this);
		AidText->SetupAttachment(RootComponent);
		AidText->RegisterComponent();
		AidText->SetWorldSize(7);
		AidText->SetHorizontalAlignment(EHTA_Center);
		AidText->SetTextRenderColor(FColor(255, 190, 90));
		if (Danger && Danger->NoticeMaterial)
		{
			AidText->SetTextMaterial(Danger->NoticeMaterial);      // readable after the power cut
		}
	}
	AidText->SetVisibility(To.Size() < 500);
	AidText->SetWorldLocationAndRotation(At + FVector(0, 0, 66) - FVector(To.GetSafeNormal2D()) * 25, FRotator(0, To.Rotation().Yaw, 0));
	if (IsShaking())
	{
		UCrisisLanguage::Write(AidText, TEXT("TAKE COVER FIRST"));
		return;
	}
	APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	int32 Hands = 0;
	float Travel = 0;
	if (P)
	{
		TArray<USceneComponent*> Cs;
		P->GetComponents(Cs);
		for (const USceneComponent* C : Cs)
		{
			const FString N = C->GetName();
			const int32 h = N == TEXT("MotionControllerLeftGrip") ? 0 : N == TEXT("MotionControllerRightGrip") ? 1 : -1;
			if (h < 0)
			{
				continue;
			}
			const FVector H = C->GetComponentLocation();
			if (FVector::Dist(H, At + FVector(0, 0, 40)) < 95)
			{
				++Hands;
				Travel = FMath::Max(Travel, float(FMath::Min(FVector::Dist(H, AidHand[h]), 25.0)));
			}
			AidHand[h] = H;
		}
	}
	const bool bLow = To.Size2D() < 190 && To.Z < 135 && To.Z > -50;
	float Step = 0;
	FString Todo;
	if (!bLow)
	{
		Todo = TEXT("KNEEL DOWN");
	}
	else if (bUnconscious && AidStage == 0)
	{
		const bool bListening = To.Size() < 105;
		Step = bListening ? Dt / 4.f : 0.f;
		Todo = bListening ? TEXT("LISTEN TO THE BREATHING") : TEXT("LEAN CLOSE AND LISTEN");
	}
	else if (bUnconscious)
	{
		Step = Hands == 2 ? Travel / 70.f : 0.f;
		Todo = Hands == 2 ? TEXT("PULL TOWARDS YOU, ONTO THE SIDE") : TEXT("BOTH HANDS ON THE SHOULDER AND HIP");
	}
	else if (AidStage == 0)
	{
		Step = Hands ? Dt / FMath::Max(1.f, bFirstAidKit ? AidSecondsWithKit : AidSecondsWithoutKit) * (Hands == 2 ? 1.f : 0.4f) : 0.f;
		Todo = Hands == 2 ? TEXT("KEEP PRESSURE") : TEXT("PRESS WITH BOTH HANDS");
	}
	else
	{
		Step = Hands ? Travel / 220.f : 0.f;
		Todo = TEXT("WIND THE BANDAGE AROUND");
	}
	AidProgress = FMath::Min(1.f, AidProgress + Step);
	if (Step > 0 && bHapticsEnabled)
	{
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
		{
			const float A = FMath::Fmod(Elapsed, 1.f) < .18f ? .3f : 0;
			PC->SetHapticsByValue(.3f, A, EControllerHand::Left);
			PC->SetHapticsByValue(.3f, A, EControllerHand::Right);
		}
	}
	UCrisisLanguage::Write(AidText, AidProgress > 0 && bLow ? FString::Printf(TEXT("%s  %d %%"), *UCrisisLanguage::Translate(Todo), FMath::RoundToInt(AidProgress * 100)) : Todo);
	if (AidProgress < 1)
	{
		return;
	}
	AidProgress = 0;
	if (AidStage == 0)
	{
		AidStage = 1;
		return;
	}
	AActor* Done = AidTarget;
	AidDone.Add(Done);
	AidTarget = nullptr;
	AidText->SetVisibility(false);
	if (bUnconscious)
	{
		TurnOver(Done);
		ReportEvent(TEXT("RecoveryPosition"), Done);
	}
	ReportEvent(TEXT("InjuredPersonAssisted"), Done);
	if (bFirstAidKit && !bUnconscious)
	{
		ReportEvent(TEXT("FirstAidKitUsed"), Done);
	}
}
void ACrisisEarthquakeController::HandleAction(FName Id,AActor* Source){if(!Source||!IsRunning())return;if(Id==TEXT("Cover")){if(FVector::Dist2D(PlayerPoint(),Source->GetActorLocation())>180)return;const bool Already=CoverActor==Source&&bCoverExplicit;CoverActor=Already?nullptr:Source;bCoverExplicit=!Already;ReportEvent(Already?TEXT("CoverReleased"):TEXT("AccessibleCoverSelected"),Source);}else if(Id==TEXT("Elevator"))ReportEvent(Phase==ECrisisQuakePhase::Calm?TEXT("ElevatorInspected"):TEXT("ElevatorUsedDuringEarthquake"),Source);else if(Id==TEXT("Phone"))ReportEvent(Phase==ECrisisQuakePhase::Calm?TEXT("EmergencyPhoneInspected"):TEXT("EarthquakeEmergencyReported"),Source);else if(Id==TEXT("Supply"))ReportEvent(TEXT("EmergencySuppliesInspected"),Source);else if(Id==TEXT("GasValve")){if(Phase==ECrisisQuakePhase::Calm)ReportEvent(TEXT("GasValveInspected"),Source);else if(!bGasShutOff){bGasShutOff=true;ReportEvent(TEXT("GasSupplyShutOff"),Source);}}else if(Id==TEXT("Breaker")){if(Phase==ECrisisQuakePhase::Calm)ReportEvent(TEXT("ElectricalPanelInspected"),Source);else if(!bPowerIsolated){bPowerIsolated=true;FailPower();ReportEvent(TEXT("PowerIsolated"),Source);}}else if(Id==TEXT("Flashlight")){if(!bFlashlight){bFlashlight=true;GiveTorch();Collect(Source);ReportEvent(TEXT("FlashlightCollected"),Source);}}else if(Id==TEXT("GoBag")){Collect(Source);ReportEvent(TEXT("EmergencyKitCollected"),Source);}else if(Id==TEXT("Errand")){if(Phase!=ECrisisQuakePhase::Calm)return;Collect(Source);++ErrandItems;ReportEvent(TEXT("ErrandItemTaken"),Source);if(ErrandItems==1&&Presets.IsValidIndex(ActivePresetIndex)&&Presets[ActivePresetIndex].Durations.IsValidIndex(Stage))PhaseElapsed=FMath::Max(PhaseElapsed,Presets[ActivePresetIndex].Durations[Stage]-FMath::FRandRange(5.f,11.f));}else if(Id==TEXT("FirstAid")){bFirstAidKit=true;Collect(Source);ReportEvent(TEXT("FirstAidKitCollected"),Source);}else if(Id==TEXT("Injured")){if(IsShaking())ReportEvent(TEXT("InjuredPersonApproachedDuringShaking"),Source);else if(!AidDone.Contains(Source)&&AidTarget!=Source){AidTarget=Source;AidProgress=0;AidStage=0;ReportEvent(TEXT("InjuredAidStarted"),Source);}}else if(Id==TEXT("Alarm"))ReportEvent(Phase==ECrisisQuakePhase::Calm?TEXT("AlarmPanelInspected"):TEXT("EvacuationAlarmRaised"),Source);else ReportEvent(TEXT("EarthquakeInformationRead"),Source);}
void ACrisisEarthquakeController::Collect(AActor* Source){if(!Source)return;Source->SetActorHiddenInGame(true);Source->SetActorEnableCollision(false);SetBool(Source,TEXT("bInteractionEnabled"),false);}
// Hand torch: follows the right aim controller (falls back to the HMD camera).
void ACrisisEarthquakeController::GiveTorch(){APawn*P=UGameplayStatics::GetPlayerPawn(this,0);if(!P||Torch)return;USceneComponent*At=nullptr;TArray<USceneComponent*>Cs;P->GetComponents(Cs);for(USceneComponent*C:Cs)if(C->GetName().Contains(TEXT("RightAim"))){At=C;break;}if(!At)for(USceneComponent*C:Cs)if(C->GetName().Contains(TEXT("MotionControllerRight"))){At=C;break;}if(!At)At=P->FindComponentByClass<UCameraComponent>();if(!At)At=P->GetRootComponent();Torch=NewObject<USpotLightComponent>(P,TEXT("QuakeTorch"));Torch->SetMobility(EComponentMobility::Movable);Torch->SetupAttachment(At);Torch->SetRelativeLocation(FVector(14,0,0));Torch->SetIntensityUnits(ELightUnits::Lumens);Torch->SetIntensity(1100);Torch->SetAttenuationRadius(1600);Torch->SetInnerConeAngle(9);Torch->SetOuterConeAngle(24);Torch->SetLightColor(FLinearColor(1,.95,.86));Torch->SetCastShadows(true);Torch->RegisterComponent();if(TorchMesh){UStaticMeshComponent*M=NewObject<UStaticMeshComponent>(P,TEXT("QuakeTorchMesh"));M->SetMobility(EComponentMobility::Movable);M->SetStaticMesh(TorchMesh);M->SetCollisionEnabled(ECollisionEnabled::NoCollision);M->SetupAttachment(At);M->SetRelativeLocation(FVector(-6,0,-2));M->RegisterComponent();}}
// Mains failure: flicker happens in Tick; afterwards emergency circuits only.
void ACrisisEarthquakeController::FailPower(){if(bPowerFailed)return;CutPower();ReportEvent(TEXT("PowerFailure"),this);}
void ACrisisEarthquakeController::CutPower(){bPowerFailed=true;bFlickering=false;for(ULightComponent*L:MainLights)if(L)L->SetVisibility(false);for(ULightComponent*L:EmergencyLights)if(L)L->SetVisibility(true);if(PowerOffMaterial)for(TActorIterator<AActor>It(GetWorld());It;++It)if(It->ActorHasTag(TEXT("MainPowerEmissive"))){TArray<UMeshComponent*>Ms;It->GetComponents(Ms);for(UMeshComponent*M:Ms)for(int32 i=0;i<M->GetNumMaterials();++i)M->SetMaterial(i,PowerOffMaterial);}}
void ACrisisEarthquakeController::TurnOver(AActor* Person)
{
	if (UStaticMeshComponent* Body = Person->FindComponentByClass<UStaticMeshComponent>())
	{
		// the figure lies along its own X axis, 75 cm wide
		Body->SetRelativeRotation(Body->GetRelativeRotation().Quaternion() * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(75.f)));
		Body->AddWorldOffset(FVector(0, 0, 26));
	}
}
// The B button (or T on the keyboard) switches the collected torch.
void ACrisisEarthquakeController::UpdateTorch()
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!Torch || !PC)
	{
		return;
	}
	if (!bTorchHint && Danger && PhaseElapsed > 1.f)
	{
		bTorchHint = true;
		Danger->ShowNotice(TEXT("B SWITCHES THE TORCH ON AND OFF"), 4.f);
	}
	static const FKey Keys[] = {FKey(TEXT("OculusTouch_Right_B_Click")), FKey(TEXT("ValveIndex_Right_B_Click")), FKey(TEXT("PICO_Right_B_Click")), EKeys::T};
	bool bDown = false;
	for (const FKey& K : Keys)
	{
		bDown |= K.IsValid() && PC->IsInputKeyDown(K);
	}
	if (bDown && !bTorchKey)
	{
		Torch->SetVisibility(!Torch->IsVisible());
	}
	bTorchKey = bDown;
	// a wall right in front must not turn into a white spot
	FHitResult Hit;
	const FVector From = Torch->GetComponentLocation();
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, From, From + Torch->GetForwardVector() * 700.f, ECC_Visibility, FCollisionQueryParams(FName(TEXT("Torch")), false, PC->GetPawn()));
	const float Reach = FMath::Square((bHit ? Hit.Distance : 700.f) / 450.f);
	if (TorchFull <= 0.f)
	{
		TorchFull = Torch->Intensity;
	}
	Torch->SetIntensity(FMath::FInterpTo(Torch->Intensity, TorchFull * FMath::Clamp(Reach, 0.03f, 1.f), GetWorld()->GetDeltaSeconds(), 10.f));
}
void ACrisisEarthquakeController::Remember(FCrisisMoment& Out) const
{
	Out.Spawn = ChosenSpawn;
	Out.Stage = Stage;
	Out.Phase = uint8(Phase);
	Out.Elapsed = Elapsed;
	Out.PhaseElapsed = PhaseElapsed;
	Out.Aftershocks = ExtraAftershocks;
	Out.bPowerFailed = bPowerFailed;
	Out.bPowerIsolated = bPowerIsolated;
	Out.bGasShut = bGasShutOff;
	Out.bTorch = bFlashlight;
	Out.bKit = bFirstAidKit;
	Out.AidStage = AidStage;
	Out.AidProgress = AidProgress;
	Out.AidTarget = AidTarget ? AidTarget->GetFName() : NAME_None;
	for (const AActor* A : AidDone)
	{
		if (A)
		{
			Out.Aided.Add(A->GetFName());
		}
	}
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (const ACrisisQuakeElement* E = Cast<ACrisisQuakeElement>(*It))
		{
			E->Remember(Out.Elements.Add(E->GetFName()));
		}
		else if (It->IsHidden() && It->GetClass()->GetName().StartsWith(TEXT("BP_Quake")))
		{
			Out.Taken.Add(It->GetFName());
		}
	}
}
void ACrisisEarthquakeController::Recall(const FCrisisMoment& In)
{
	Stage = In.Stage;
	Phase = ECrisisQuakePhase(In.Phase);
	Elapsed = In.Elapsed;
	PhaseElapsed = In.PhaseElapsed;
	ExtraAftershocks = In.Aftershocks;
	bHadMainShock = Phase != ECrisisQuakePhase::Calm && Phase != ECrisisQuakePhase::InitialTremor;
	bPowerIsolated = In.bPowerIsolated;
	bGasShutOff = In.bGasShut;
	bFirstAidKit = In.bKit;
	AidStage = In.AidStage;
	AidProgress = In.AidProgress;
	if (In.bPowerFailed && !bPowerFailed)
	{
		CutPower();
	}
	if (In.bTorch && !bFlashlight)
	{
		bFlashlight = true;
		GiveTorch();
	}
	for (TActorIterator<ACrisisQuakeElement> It(GetWorld()); It; ++It)
	{
		if (const FCrisisMomentElement* E = In.Elements.Find(It->GetFName()))
		{
			It->Recall(*E);
		}
	}
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const FName Name = It->GetFName();
		if (In.Taken.Contains(Name))
		{
			Collect(*It);
		}
		if (In.Aided.Contains(Name))
		{
			AidDone.Add(*It);
			if (It->ActorHasTag(TEXT("Unconscious")))
			{
				TurnOver(*It);
			}
		}
		if (Name == In.AidTarget && !In.AidTarget.IsNone())
		{
			AidTarget = *It;
		}
	}
	if (IsShaking() && RumbleSound)
	{
		Rumble->Play();
		Rumble->SetVolumeMultiplier(GetIntensity() * .5f);
	}
}
void ACrisisQuakeElement::Remember(FCrisisMomentElement& Out) const
{
	Out.bTriggered = bTriggered;
	Out.bHanging = bHanging;
	Out.bWarned = bWarned;
	Out.bImpact = bImpactLogged;
	Out.bAvoided = bAvoided;
	Out.bSuppressed = bSuppressed;
	Out.Visual = Visual->GetComponentTransform();
}
/** Everything that had come down lies there again, without falling once more. */
void ACrisisQuakeElement::Recall(const FCrisisMomentElement& In)
{
	bWarned = In.bWarned;
	bImpactLogged = In.bImpact;
	bAvoided = In.bAvoided;
	bSuppressed = In.bSuppressed;
	if (In.bHanging && !bHanging && !In.bTriggered)
	{
		Hang();
	}
	if (!In.bTriggered || bTriggered)
	{
		return;
	}
	bTriggered = bHanging = true;
	FallClock = 100.f;
	Reveal(true);
	if (RelatedDoor)
	{
		LockDoor(RelatedDoor);
	}
	if (ULightComponent* L = RelatedLight ? RelatedLight->FindComponentByClass<ULightComponent>() : nullptr)
	{
		L->SetVisibility(bEmergencyLight);
	}
	Visual->SetVisibility(true);
	if (Kind == ECrisisQuakeElementKind::PhysicsDrop)
	{
		Visual->SetWorldTransform(In.Visual, false, nullptr, ETeleportType::TeleportPhysics);
		Visual->SetSimulatePhysics(true);
	}
}
void ACrisisEarthquakeController::ApplyPhase(){PhaseElapsed=0;CoverSeconds=0;if(Phase==ECrisisQuakePhase::StrongShaking){bHadMainShock=true;for(TActorIterator<AActor>It(GetWorld());It;++It)if(It->GetClass()->GetName()==TEXT("BP_QuakeErrandItem_C"))Collect(*It);}const TCHAR* Name=Phase==ECrisisQuakePhase::Calm?TEXT("EarthquakeCalm"):Phase==ECrisisQuakePhase::InitialTremor?TEXT("InitialTremorStarted"):Phase==ECrisisQuakePhase::StrongShaking?TEXT("StrongShakingStarted"):Phase==ECrisisQuakePhase::Aftershock?TEXT("AftershockStarted"):TEXT("ShakingStopped");ReportEvent(Name,this);if(IsShaking()){if(RumbleSound){Rumble->Play();Rumble->SetVolumeMultiplier(GetIntensity()*.5f);}}else Rumble->Stop();OnPhaseChanged.Broadcast(Phase);}
void ACrisisEarthquakeController::AdvancePhase(){if(!Presets.IsValidIndex(ActivePresetIndex))return;const auto& P=Presets[ActivePresetIndex];if(Stage+1<P.Phases.Num()){++Stage;Phase=P.Phases[Stage];ApplyPhase();}}
bool ACrisisEarthquakeController::StartExtraAftershock(){if(Phase!=ECrisisQuakePhase::PostEarthquake||ExtraAftershocks>=2||!Presets.IsValidIndex(ActivePresetIndex))return false;const int32 I=Presets[ActivePresetIndex].Phases.Find(ECrisisQuakePhase::Aftershock);if(I==INDEX_NONE)return false;++ExtraAftershocks;Stage=I;Phase=ECrisisQuakePhase::Aftershock;ApplyPhase();return true;}
void ACrisisEarthquakeController::RebuildNavigation(){if(auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))Nav->Build();}
void ACrisisEarthquakeController::UpdateExposure(bool Open){if(Open==bExposureOpen)return;bExposureOpen=Open;APawn* P=UGameplayStatics::GetPlayerPawn(this,0);if(!P)return;TArray<UActorComponent*> Comps;P->GetComponents(Comps);for(UActorComponent* C:Comps)if(C->GetClass()->GetName()==TEXT("AC_PlayerTelemetry_C")){UFunction* F=C->FindFunction(Open?TEXT("RegisterHazardEnter"):TEXT("RegisterHazardExit"));if(!F)continue;FStructOnScope Args(F);for(TFieldIterator<FNameProperty>N(F);N;++N)if(N->HasAnyPropertyFlags(CPF_Parm))N->SetPropertyValue_InContainer(Args.GetStructMemory(),N->GetName()==TEXT("Kind")?FName("Earthquake"):FName("UnprotectedDuringShaking"));C->ProcessEvent(F,Args.GetStructMemory());}}
void ACrisisEarthquakeController::StopEffects(){UpdateExposure(false);bStopped=true;Rumble->Stop();if(auto*PC=UGameplayStatics::GetPlayerController(this,0)){PC->SetHapticsByValue(0,0,EControllerHand::Left);PC->SetHapticsByValue(0,0,EControllerHand::Right);}}
void ACrisisEarthquakeController::EndPlay(const EEndPlayReason::Type R){StopEffects();Super::EndPlay(R);}
void ACrisisEarthquakeController::Tick(float Dt){Super::Tick(Dt);if(!Manager){for(TActorIterator<AActor>It(GetWorld());It;++It)if(It->GetClass()->GetName()==TEXT("BP_GameManager_C")){Manager=*It;break;}}if(!IsRunning()){if(bStarted&&!bStopped)StopEffects();return;}if(!bStarted){bStarted=true;Stage=0;ApplyPhase();for(TActorIterator<AActor>It(GetWorld());It;++It)if(It->GetClass()->GetName()==TEXT("BP_QuakeErrandItem_C")&&!It->ActorHasTag(GetSpawnId()))Collect(*It);if(APawn*P=UGameplayStatics::GetPlayerPawn(this,0)){TArray<UActorComponent*>Cs;P->GetComponents(Cs);for(auto*C:Cs)if(C->GetClass()->GetName()==TEXT("AC_PlayerTelemetry_C"))SetReal(C,TEXT("FloorHeight"),420);}if(auto*Prop=FindFProperty<FObjectPropertyBase>(Manager->GetClass(),TEXT("EventLoggerRef")))SetReal(Prop->GetObjectPropertyValue_InContainer(Manager),TEXT("FloorHeight"),420);}
 Elapsed+=Dt;PhaseElapsed+=Dt;if(Presets.IsValidIndex(ActivePresetIndex)){const auto&P=Presets[ActivePresetIndex];if(P.Durations.IsValidIndex(Stage)&&PhaseElapsed>=P.Durations[Stage])AdvancePhase();}
 if(!bPowerFailed&&(!Presets.IsValidIndex(ActivePresetIndex)||Presets[ActivePresetIndex].bPowerFails)&&Phase==ECrisisQuakePhase::StrongShaking&&PhaseElapsed>=PowerFailDelay){bFlickering=true;FlickerClock+=Dt;const bool On=FMath::FRand()>.35f+FlickerClock*.2f;for(ULightComponent*L:MainLights)if(L)L->SetVisibility(On);if(FlickerClock>2.5f)FailPower();}
 const bool Covered=IsCovered();UpdateExposure(IsShaking()&&!Covered);if(IsShaking()&&Covered){CoverSeconds+=Dt;if(CoverSeconds>=.8f&&CoverSeconds-Dt<.8f)ReportEvent(TEXT("ProtectiveCoverTaken"),CoverActor?CoverActor:this);if(Phase==ECrisisQuakePhase::StrongShaking&&CoverSeconds>=6&&CoverSeconds-Dt<6)ReportEvent(TEXT("ProtectedDuringMainShock"),CoverActor?CoverActor:this);}else CoverSeconds=0;
 if(bHapticsEnabled&&(IsShaking()||Phase==ECrisisQuakePhase::PostEarthquake&&PhaseElapsed<.3f)){if(auto*PC=UGameplayStatics::GetPlayerController(this,0)){const float A=GetIntensity()*(.10f+.04f*FMath::Sin(Elapsed*5));PC->SetHapticsByValue(.3f,A,EControllerHand::Left);PC->SetHapticsByValue(.3f,A,EControllerHand::Right);}}
 UpdateAid(Dt);
 UpdateTorch();
 // the sign above an injured person turns to the player and makes room for the first-aid steps
 for(TActorIterator<AActor>It(GetWorld(),AActor::StaticClass());!bLabelsSearched&&It;++It)if(It->GetClass()->GetName().Contains(TEXT("InjuredPerson")))if(auto*L=It->FindComponentByClass<UTextRenderComponent>()){InjuredLabels.Add(L);if(Danger&&Danger->NoticeMaterial){L->SetTextMaterial(Danger->NoticeMaterial);L->SetTextRenderColor(FColor(255,190,90));}}
 bLabelsSearched=true;
 for(const TWeakObjectPtr<UTextRenderComponent>&L:InjuredLabels)if(L.IsValid()){L->SetVisibility(L->GetOwner()!=AidTarget&&!AidDone.Contains(L->GetOwner()));L->SetWorldRotation(FRotator(0,(PlayerPoint()-L->GetComponentLocation()).Rotation().Yaw,0));}
}
ACrisisQuakeElement::ACrisisQuakeElement(){SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));Visual=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Visual"));Visual->SetupAttachment(RootComponent);Visual->SetMobility(EComponentMobility::Movable);Aftermath=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Aftermath"));Aftermath->SetupAttachment(RootComponent);Aftermath->SetMobility(EComponentMobility::Movable);Aftermath->SetVisibility(false);Zone=CreateDefaultSubobject<UBoxComponent>(TEXT("ImpactZone"));Zone->SetupAttachment(RootComponent);Zone->SetCollisionEnabled(ECollisionEnabled::NoCollision);Dust=CreateDefaultSubobject<UNiagaraComponent>(TEXT("Dust"));Dust->SetupAttachment(RootComponent);Dust->SetAutoActivate(false);PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.05f;}
void ACrisisQuakeElement::Build(){Zone->SetBoxExtent(ZoneExtent);Zone->SetRelativeLocation(ZoneOffset);Visual->SetRelativeLocation(InitialOffset);Visual->SetRelativeRotation(FRotator::ZeroRotator);const bool Solid=Kind==ECrisisQuakeElementKind::Topple||Kind==ECrisisQuakeElementKind::PhysicsDrop||Kind==ECrisisQuakeElementKind::Cover;Visual->SetCollisionProfileName(Solid?TEXT("BlockAllDynamic"):TEXT("NoCollision"));Visual->SetVisibility(!bStartHidden);Aftermath->SetCollisionEnabled(ECollisionEnabled::NoCollision);Aftermath->SetVisibility(false);Dust->SetAsset(DustSystem);}
void ACrisisQuakeElement::OnConstruction(const FTransform&T){Super::OnConstruction(T);Build();}
void ACrisisQuakeElement::BeginPlay(){Super::BeginPlay();Build();if(RelatedLight&&bEmergencyLight)if(auto*L=RelatedLight->FindComponentByClass<ULightComponent>())L->SetVisibility(false);for(TActorIterator<ACrisisEarthquakeController>It(GetWorld());It;++It){Controller=*It;break;}Reveal(false);}
FName ACrisisQuakeElement::EventName(const TCHAR* Default)const{return EventOverride.IsNone()?FName(Default):EventOverride;}
bool ACrisisQuakeElement::Isolated()const{return Controller&&((bRequiresGas&&Controller->bGasShutOff)||(bRequiresPower&&Controller->bPowerIsolated));}
bool ACrisisQuakeElement::IsRiskActive()const{return bTriggered&&!bSuppressed&&!(bStopsWhenIsolated&&Isolated());}
// Shown actors appear with collision (rubble blocks), particles start and lights switch on; hidden actors do the opposite.
void ACrisisQuakeElement::Reveal(bool On){auto Apply=[](AActor*A,bool V){if(!A)return;A->SetActorHiddenInGame(!V);A->SetActorEnableCollision(V);TArray<UActorComponent*>Cs;A->GetComponents(Cs);for(UActorComponent*C:Cs){if(auto*N=Cast<UNiagaraComponent>(C)){if(V)N->Activate(true);else N->DeactivateImmediate();}else if(auto*L=Cast<ULightComponent>(C))L->SetVisibility(V);}SetBool(A,TEXT("bInteractionEnabled"),V);};for(auto&A:ShowOnTrigger)Apply(A,On);for(auto&A:HideOnTrigger)Apply(A,!On);}
bool ACrisisQuakeElement::Enabled()const{return Controller&&(PresetMask&(1<<Controller->ActivePresetIndex));}
bool ACrisisQuakeElement::ContainsPlayer()const{if(!Controller)return false;const FVector P=Zone->GetComponentTransform().InverseTransformPosition(Controller->PlayerPoint());return FMath::Abs(P.X)<ZoneExtent.X&&FMath::Abs(P.Y)<ZoneExtent.Y&&FMath::Abs(P.Z)<ZoneExtent.Z;}
void ACrisisQuakeElement::TriggerNow(){if(bTriggered||bSuppressed||!Enabled())return;if(bRequiresGas&&Controller->bGasShutOff){bSuppressed=true;return;}bTriggered=true;if(!HangRotation.IsNearlyZero()&&ContainsPlayer()){bImpactLogged=true;Controller->ReportEvent(TEXT("FallingObjectImpact"),this);}FallClock=0;Reveal(true);if(RelatedDoor)LockDoor(RelatedDoor);if(RelatedLight)if(auto*L=RelatedLight->FindComponentByClass<ULightComponent>())L->SetVisibility(bEmergencyLight);Visual->SetVisibility(true);if(Kind==ECrisisQuakeElementKind::PhysicsDrop){Visual->SetSimulatePhysics(true);Visual->SetMassOverrideInKg(NAME_None,3);Visual->AddImpulse(FVector(FMath::FRandRange(-70.f,70.f),FMath::FRandRange(-70.f,70.f),FMath::FRandRange(15.f,55.f)),NAME_None,true);Visual->AddAngularImpulseInDegrees(FVector(FMath::FRandRange(-200.f,200.f),FMath::FRandRange(-200.f,200.f),0),NAME_None,true);}if(DustSystem)Dust->Activate(true);if(ImpactSound)UGameplayStatics::PlaySoundAtLocation(this,ImpactSound,GetActorLocation(),.4f);if(bLogEvents)Controller->ReportEvent(TEXT("EnvironmentalDamageTriggered"),this);}
// The parts sag around the wall edge (this actor) after the main shock and come down with the next tremor.
void ACrisisQuakeElement::Hang(){bHanging=true;const FQuat Q=HangRotation.Quaternion();const FVector Pivot=GetActorLocation()+HangPivot;for(auto&A:HideOnTrigger)if(A){if(USceneComponent*R=A->GetRootComponent())R->SetMobility(EComponentMobility::Movable);A->SetActorLocationAndRotation(Pivot+Q.RotateVector(A->GetActorLocation()-Pivot),Q*A->GetActorQuat());}if(ImpactSound)UGameplayStatics::PlaySoundAtLocation(this,ImpactSound,GetActorLocation(),.35f);}
void ACrisisQuakeElement::Tick(float Dt){Super::Tick(Dt);if(!Enabled()||!Controller->IsRunning())return;
 if(!bHanging&&!bTriggered&&!HangRotation.IsNearlyZero()&&Controller->Phase==ECrisisQuakePhase::StrongShaking&&Controller->PhaseElapsed>HangDelay)Hang();const bool Inside=ContainsPlayer();const bool MovingPhase=Controller->IsShaking();bIsActive=IsRiskActive();
 if(bFlickerLights&&bIsActive)for(auto&A:ShowOnTrigger)if(A){TArray<ULightComponent*>Ls;A->GetComponents(Ls);const bool On=FMath::FRand()<.45f;for(ULightComponent*L:Ls)L->SetVisibility(On);}
 if(bTriggered&&bStopsWhenIsolated&&!bIsolatedApplied&&Isolated()){bIsolatedApplied=true;for(auto&A:ShowOnTrigger)if(A){TArray<UActorComponent*>Cs;A->GetComponents(Cs);for(UActorComponent*C:Cs){if(auto*N=Cast<UNiagaraComponent>(C))N->Deactivate();else if(auto*L=Cast<ULightComponent>(C))L->SetVisibility(false);}}}
 if(Kind==ECrisisQuakeElementKind::Assembly){if(!Inside){bExitTried=false;return;}if(bCompleted)return;if(bSafeExit&&Controller->Phase==ECrisisQuakePhase::PostEarthquake){bCompleted=true;Controller->ReportEvent(TEXT("SafeAreaReached"),this);for(TActorIterator<ACrisisDangerSystem>It(GetWorld());It;++It)It->BeginRollCall();}else if(!bExitTried){bExitTried=true;Controller->ReportEvent(bSafeExit?TEXT("AssemblyAwaitingClearConditions"):TEXT("UnsafeAssemblyAreaEntered"),this);}return;}
 if(Kind==ECrisisQuakeElementKind::Cover)return;
 if(Kind==ECrisisQuakeElementKind::WindowRisk||Kind==ECrisisQuakeElementKind::RouteRisk){const bool Risk=Kind==ECrisisQuakeElementKind::WindowRisk?MovingPhase:IsRiskActive();if(Inside&&Risk&&!Controller->IsCovered()){Exposure+=Dt;if(Exposure>=ExposureThreshold&&!bImpactLogged){bImpactLogged=true;Controller->ReportEvent(EventName(Kind==ECrisisQuakeElementKind::WindowRisk?TEXT("DangerousWindowApproached"):TEXT("UnsafeDamagedRouteEntered")),this);}}else Exposure=0;if(Kind==ECrisisQuakeElementKind::RouteRisk && !bTriggered && Controller->Phase==TriggerPhase && Controller->PhaseElapsed>=FallDelay)TriggerNow();return;}
 if(Kind==ECrisisQuakeElementKind::Sway){const float K=Controller->GetIntensity();Visual->SetRelativeRotation(FRotator(FMath::Sin(Controller->Elapsed*2.1f+GetUniqueID())*K*3*SwayAmplitude,0,FMath::Sin(Controller->Elapsed*1.7f+GetUniqueID())*K*2*SwayAmplitude));return;}
 if(!bTriggered&&Controller->Phase==TriggerPhase){if(Controller->PhaseElapsed>=FMath::Max(0.f,FallDelay-2)&&!bWarned){bWarned=true;if(bLogEvents)Controller->ReportEvent(TEXT("UnstableObjectWarning"),this);if(ImpactSound)UGameplayStatics::PlaySoundAtLocation(this,ImpactSound,GetActorLocation(),.22f);}if(Controller->PhaseElapsed>=FallDelay)TriggerNow();}
 if(!bTriggered)return;if(Kind==ECrisisQuakeElementKind::DoorJam||Kind==ECrisisQuakeElementKind::Damage){Visual->SetVisibility(true);return;}FallClock+=Dt;if(FallClock>3&&Dust->IsActive())Dust->Deactivate();
 if(Kind!=ECrisisQuakeElementKind::PhysicsDrop){float A=FMath::Clamp(FallClock/FMath::Max(.2f,FallDuration),0.f,1.f);float Ease=A*A*(3-2*A);Visual->SetRelativeLocation(FMath::Lerp(InitialOffset,FinalOffset,Ease));Visual->SetRelativeRotation(FMath::Lerp(FRotator::ZeroRotator,FinalRotation,Ease));
 if(A>=1){if(Aftermath->GetStaticMesh()){Visual->SetVisibility(false);Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);Aftermath->SetVisibility(true);Aftermath->SetCollisionProfileName(bBlocksAfterFall?TEXT("BlockAllDynamic"):TEXT("NoCollision"));}else Visual->SetCollisionProfileName(bBlocksAfterFall?TEXT("BlockAllDynamic"):TEXT("NoCollision"));}}
 if(Inside&&FallClock< FallDuration+1&&!bImpactLogged&&!Controller->IsCovered()){bImpactLogged=true;Controller->ReportEvent(EventName(TEXT("FallingObjectImpact")),this);}else if(!Inside&&FallClock>FallDuration&&!bAvoided){bAvoided=true;if(bLogEvents)Controller->ReportEvent(TEXT("FallingHazardAvoided"),this);}
}


