#include "CrisisExtinguisherComponent.h"
#include "CrisisFireFX.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/TextRenderComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UObject/UnrealType.h"
#include "UObject/StructOnScope.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/DecalComponent.h"

namespace {
 const FVector TankGrip(0,0,56);
 const FVector Dock(9,-8,20);
 const FVector HoseStart(6,-4,53);
 bool BoolValue(UObject* O,const TCHAR* Name,bool Fallback) {
  if (O) if (FBoolProperty* P=FindFProperty<FBoolProperty>(O->GetClass(),Name)) return P->GetPropertyValue_InContainer(O);
  return Fallback;
 }
 void BoolSet(UObject* O,const TCHAR* Name,bool Value) {
  if (O) if (FBoolProperty* P=FindFProperty<FBoolProperty>(O->GetClass(),Name)) P->SetPropertyValue_InContainer(O,Value);
 }
}

UCrisisExtinguisherComponent::UCrisisExtinguisherComponent() {
 PrimaryComponentTick.bCanEverTick=true;
 PrimaryComponentTick.TickGroup=TG_PostUpdateWork;
}
void UCrisisExtinguisherComponent::BeginPlay() {
 Super::BeginPlay(); RemainingSeconds=CapacitySeconds; Build(); ResolvePawn();
}
void UCrisisExtinguisherComponent::Build() {
 AActor* O=GetOwner(); if(!O) return;
 TArray<UStaticMeshComponent*> Meshes; O->GetComponents(Meshes);
 for(auto* M:Meshes) if(M->GetName()==TEXT("InteractableMesh")) Body=M;
 if(!Body) { SetComponentTickEnabled(false); return; }
 // Keep the placed Blueprint and all its components. Promote its collision mesh at runtime only.
 USceneComponent* OldRoot=O->GetRootComponent();
 Body->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
 O->SetRootComponent(Body);
 if(OldRoot && OldRoot!=Body) OldRoot->AttachToComponent(Body,FAttachmentTransformRules::KeepWorldTransform);
 Body->SetMobility(EComponentMobility::Movable);
 Body->SetCollisionProfileName(TEXT("PhysicsActor"));
 Body->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
 Body->SetMassOverrideInKg(NAME_None,6.5f);
 Body->SetLinearDamping(2.f); Body->SetAngularDamping(4.f);
 Body->SetCanEverAffectNavigation(false);
 BodySocket=NewObject<USceneComponent>(O,TEXT("ExtTankGrip"));
 BodySocket->RegisterComponent(); BodySocket->AttachToComponent(Body,FAttachmentTransformRules::KeepRelativeTransform); BodySocket->SetRelativeLocation(TankGrip);
 Nozzle=NewObject<UStaticMeshComponent>(O,TEXT("ExtNozzle"));
 Nozzle->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Scenarios/Fire/Equipment/SM_ExtinguisherNozzle.SM_ExtinguisherNozzle")));
 Nozzle->SetMobility(EComponentMobility::Movable); Nozzle->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 Nozzle->SetCanEverAffectNavigation(false); Nozzle->SetCustomDepthStencilValue(1);
 Nozzle->RegisterComponent(); Nozzle->AttachToComponent(Body,FAttachmentTransformRules::KeepRelativeTransform); Nozzle->SetRelativeLocation(Dock);
 NozzleSocket=NewObject<USceneComponent>(O,TEXT("ExtNozzleGrip")); NozzleSocket->RegisterComponent();
 NozzleSocket->AttachToComponent(Nozzle,FAttachmentTransformRules::KeepRelativeTransform);
 Hose=NewObject<UInstancedStaticMeshComponent>(O,TEXT("ExtFlexibleHose"));
 Hose->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
 Hose->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Props/Materials/MI_Rubber.MI_Rubber")));
 Hose->SetMobility(EComponentMobility::Movable); Hose->SetCollisionEnabled(ECollisionEnabled::NoCollision); Hose->SetCastShadow(false);
 Hose->SetCanEverAffectNavigation(false); Hose->RegisterComponent(); Hose->AttachToComponent(Body,FAttachmentTransformRules::KeepWorldTransform);
 for(int32 I=0;I<16;++I) Hose->AddInstance(FTransform::Identity);
 Spray=NewObject<UNiagaraComponent>(O,TEXT("ExtPowderSpray")); Spray->SetAutoActivate(false);
 Spray->SetAsset(SpraySystem); Spray->RegisterComponent(); Spray->AttachToComponent(Nozzle,FAttachmentTransformRules::KeepRelativeTransform);
 Spray->SetRelativeLocation(FVector(17,0,0));
 // The original interface remains available for hover, but trigger-press scoring must not move the held mesh.
 BoolSet(O,TEXT("bInteractionEnabled"),false);
 UpdateHose();
}
bool UCrisisExtinguisherComponent::ResolvePawn() {
 APawn* P=UGameplayStatics::GetPlayerPawn(this,0); if(!P) return false;
 if(Pawn.Get()==P && Grips[0].IsValid() && Grips[1].IsValid()) return true;
 Pawn=P;
 for(TActorIterator<AActor> It(GetWorld());It;++It) if(It->GetClass()->GetName()==TEXT("BP_GameManager_C")) { Manager=*It; break; }
 TArray<USceneComponent*> Cs; P->GetComponents(Cs);
 for(auto* C:Cs) {
  if(C->GetName()==TEXT("MotionControllerLeftGrip")) Grips[0]=C;
  if(C->GetName()==TEXT("MotionControllerRightGrip")) Grips[1]=C;
  if(C->GetName()==TEXT("HandLeft")) Hands[0]=C;
  if(C->GetName()==TEXT("HandRight")) Hands[1]=C;
 }
 for(int32 H=0;H<2;++H) if(Hands[H].IsValid()) HandRest[H]=Hands[H]->GetRelativeTransform();
 // One shared context on the pawn, reused by every extinguisher. Grip never steals input from doors.
 GripContext=LoadObject<UInputMappingContext>(nullptr,TEXT("/Game/Scenarios/Fire/Equipment/IMC_ExtinguisherGrip.IMC_ExtinguisherGrip"));
 ToolContext=LoadObject<UInputMappingContext>(nullptr,TEXT("/Game/Scenarios/Fire/Equipment/IMC_ExtinguisherTool.IMC_ExtinguisherTool"));
 if(!GripContext) {
  GripContext=NewObject<UInputMappingContext>(P,TEXT("CrisisEquipmentGripContext"));
  ToolContext=NewObject<UInputMappingContext>(P,TEXT("CrisisEquipmentTriggerContext"));
  for(int32 I=0;I<4;++I) {
   UInputAction* A=NewObject<UInputAction>(P,*FString::Printf(TEXT("CrisisEquipmentAction%d"),I));
   A->ValueType=EInputActionValueType::Axis1D; A->bConsumeInput=I>=2;
   const TCHAR* Side=(I%2)==0?TEXT("Left"):TEXT("Right");
   UInputMappingContext* C=I<2?GripContext.Get():ToolContext.Get();
   C->MapKey(A,FKey(*FString::Printf(TEXT("OculusTouch_%s_%s_Axis"),Side,I<2?TEXT("Grip"):TEXT("Trigger"))));
  }
 }
 Actions.Reset();
 for(int32 I=0;I<4;++I) {
  const FString Path=FString::Printf(TEXT("/Game/Scenarios/Fire/Equipment/IA_Extinguisher%d.IA_Extinguisher%d"),I,I);
  UInputAction* A=LoadObject<UInputAction>(nullptr,*Path);
  Actions.Add(A?A:FindObject<UInputAction>(P,*FString::Printf(TEXT("CrisisEquipmentAction%d"),I)));
 }
 if(APlayerController* PC=Cast<APlayerController>(P->GetController())) if(ULocalPlayer* LP=PC->GetLocalPlayer())
  if(auto* Sub=LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>()) if(!Sub->HasMappingContext(GripContext)) Sub->AddMappingContext(GripContext,40);
 return Grips[0].IsValid() && Grips[1].IsValid();
}
float UCrisisExtinguisherComponent::ReadInput(int32 H,bool Trigger) const {
 if(bTest) return TestInputs[H+(Trigger?2:0)];
 if(!Pawn.IsValid()) return 0;
 APlayerController* PC=Cast<APlayerController>(Pawn->GetController()); if(!PC) return 0;
 float V=PC->GetInputAnalogKeyState(FKey(*FString::Printf(TEXT("OculusTouch_%s_%s_Axis"),H?TEXT("Right"):TEXT("Left"),Trigger?TEXT("Trigger"):TEXT("Grip"))));
 if(auto* EI=Cast<UEnhancedPlayerInput>(PC->PlayerInput)) if(Actions.IsValidIndex(H+(Trigger?2:0)) && Actions[H+(Trigger?2:0)])
  V=FMath::Max(V,EI->GetActionValue(Actions[H+(Trigger?2:0)]).GetMagnitude());
 return V;
}
bool UCrisisExtinguisherComponent::IsRunning() const {
 if(!Manager.IsValid()) return Pawn.IsValid();      // the tutorial has no manager
 return BoolValue(Manager.Get(),TEXT("bScenarioRunning"),false) && !BoolValue(Manager.Get(),TEXT("bScenarioFinished"),false);
}
FVector UCrisisExtinguisherComponent::GetBodyGrabLocation() const { return BodySocket?BodySocket->GetComponentLocation():GetOwner()->GetActorLocation(); }
FVector UCrisisExtinguisherComponent::GetNozzleLocation() const { return Nozzle?Nozzle->GetComponentLocation():GetOwner()->GetActorLocation(); }
FVector UCrisisExtinguisherComponent::GetNozzleForward() const { return Nozzle?Nozzle->GetForwardVector():GetOwner()->GetActorForwardVector(); }
bool UCrisisExtinguisherComponent::IsHandFree(int32 H) const {
 if(!Hands[H].IsValid() || Hands[H]->GetAttachParent()!=Grips[H].Get()) return false;
 for(TActorIterator<AActor> It(GetWorld());It;++It) if(*It!=GetOwner()) if(auto* E=It->FindComponentByClass<UCrisisExtinguisherComponent>())
  if(E->BodyHand==H || E->NozzleHand==H) return false;
 return true;
}
void UCrisisExtinguisherComponent::SnapHand(int32 H,USceneComponent* Target) {
 if(!Hands[H].IsValid()) return;
 HandRest[H]=Hands[H]->GetRelativeTransform();
 Hands[H]->AttachToComponent(Target,FAttachmentTransformRules::SnapToTargetNotIncludingScale);
 Hands[H]->SetRelativeTransform(HandRest[H]);
}
void UCrisisExtinguisherComponent::RestoreHand(int32 H) {
 if(H>=0 && H<2 && Hands[H].IsValid() && Grips[H].IsValid()) {
  Hands[H]->AttachToComponent(Grips[H].Get(),FAttachmentTransformRules::KeepWorldTransform);
  Hands[H]->SetRelativeTransform(HandRest[H]);
 }
}
bool UCrisisExtinguisherComponent::TryGrab(int32 H,bool IsNozzle) {
 if(H<0 || H>1 || !Body || !IsRunning() || !ResolvePawn() || !IsHandFree(H)) return false;
 const FVector Target=IsNozzle?GetNozzleLocation():GetBodyGrabLocation();
 if(FVector::Dist(Grips[H]->GetComponentLocation(),Target)>GrabRadius) return false;
 FHitResult Hit; FCollisionQueryParams Q(SCENE_QUERY_STAT(ExtGrab),false,GetOwner()); Q.AddIgnoredActor(Pawn.Get());
 if(GetWorld()->LineTraceSingleByChannel(Hit,Grips[H]->GetComponentLocation(),Target,ECC_Visibility,Q)) return false;
 if(IsNozzle) {
  if(BodyHand<0 || NozzleHand>=0 || BodyHand==H) return false;
  NozzleHand=H; Nozzle->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform); SnapHand(H,NozzleSocket);
 } else {
  if(BodyHand>=0 || NozzleHand==H) return false;
  BodyHand=H; Body->SetSimulatePhysics(false); SnapHand(H,BodySocket);
  if(!bChecked) { Report(TEXT("FireExtinguisherChecked")); bChecked=true; }
 }
 UpdateToolInput(); return true;
}
void UCrisisExtinguisherComponent::ReleaseHand(int32 H) {
 if(H<0 || H>1) return;
 if(NozzleHand==H) {
  SetSpray(false); RestoreHand(H); NozzleHand=-1;
  Nozzle->AttachToComponent(Body,FAttachmentTransformRules::KeepWorldTransform);
  Nozzle->SetRelativeLocationAndRotation(Dock,FRotator::ZeroRotator);
 }
 if(BodyHand==H) {
  if(NozzleHand>=0) ReleaseHand(NozzleHand);
  RestoreHand(H); BodyHand=-1; Body->SetSimulatePhysics(true);
 }
 UpdateToolInput();
}
void UCrisisExtinguisherComponent::UpdateToolInput() {
 if(!Pawn.IsValid() || !ToolContext) return;
 // Carrying the tank alone must leave the other hand's normal interaction context intact.
 bool Held=NozzleHand>=0;
 for(TActorIterator<AActor> It(GetWorld());It;++It) if(auto* E=It->FindComponentByClass<UCrisisExtinguisherComponent>()) Held|=E->NozzleHand>=0;
 if(auto* PC=Cast<APlayerController>(Pawn->GetController())) if(auto* LP=PC->GetLocalPlayer()) if(auto* S=LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>()) {
  if(Held && !S->HasMappingContext(ToolContext)) S->AddMappingContext(ToolContext,200);
  if(!Held && S->HasMappingContext(ToolContext)) S->RemoveMappingContext(ToolContext);
 }
}
void UCrisisExtinguisherComponent::SetSpray(bool Enabled) {
 Enabled=Enabled && BodyHand>=0 && NozzleHand>=0 && RemainingSeconds>0 && IsRunning();
 if(bSpraying==Enabled) return; bSpraying=Enabled;
 if(!Enabled && Pawn.IsValid()) if(auto* PC=Cast<APlayerController>(Pawn->GetController())) {
  PC->SetHapticsByValue(0,0,EControllerHand::Left); PC->SetHapticsByValue(0,0,EControllerHand::Right);
 }
 if(Spray) { if(Enabled) Spray->Activate(true); else Spray->Deactivate(); }
 Report(Enabled?TEXT("ExtinguisherSprayStarted"):TEXT("ExtinguisherSprayStopped"));
}
void UCrisisExtinguisherComponent::Report(FName Id) {
 if(!Manager.IsValid()) return;
 UFunction* F=Manager->FindFunction(TEXT("ReportInteractionEvent")); if(!F) return;
 FStructOnScope Params(F);
 if(auto* P=FindFProperty<FNameProperty>(F,TEXT("EventId"))) P->SetPropertyValue_InContainer(Params.GetStructMemory(),Id);
 if(auto* P=FindFProperty<FObjectPropertyBase>(F,TEXT("SourceActor"))) P->SetObjectPropertyValue_InContainer(Params.GetStructMemory(),GetOwner());
 if(auto* P=FindFProperty<FObjectPropertyBase>(F,TEXT("Interactor"))) P->SetObjectPropertyValue_InContainer(Params.GetStructMemory(),Pawn.Get());
 Manager->ProcessEvent(F,Params.GetStructMemory());
}
void UCrisisExtinguisherComponent::UpdateHose() {
 if(!Body || !Nozzle || !Hose) return;
 const FVector A=Body->GetComponentTransform().TransformPosition(HoseStart);
 const FVector B=Nozzle->GetComponentLocation()-Nozzle->GetForwardVector()*3;
 float Sag=FMath::Clamp((HoseLength-FVector::Dist(A,B))*.6f,0.f,40.f);
 FVector Prev=A;
 FCollisionQueryParams Q(SCENE_QUERY_STAT(ExtHose),false,GetOwner()); if(Pawn.IsValid()) Q.AddIgnoredActor(Pawn.Get());
 for(int32 I=0;I<16;++I) {
  float T=(I+1)/16.f;
  FVector Next=FMath::Lerp(A,B,T)-FVector(0,0,4*Sag*T*(1-T));
  FHitResult H;
  if(GetWorld()->SweepSingleByChannel(H,Prev,Next,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(1.2f),Q)) Next=H.Location+H.Normal*1.3f;
  FVector D=Next-Prev;
  Hose->UpdateInstanceTransform(I,FTransform(FRotationMatrix::MakeFromZ(D.GetSafeNormal()).ToQuat(),(Next+Prev)*.5f,FVector(.022f,.022f,FMath::Max(.001f,D.Size()/100.f))),true,I==15,true);
  Prev=Next;
 }
 Nozzle->SetRenderCustomDepth(Body->bRenderCustomDepth);
}
void UCrisisExtinguisherComponent::ApplySpray(float Dt) {
 UpdateResidue(Dt);
 const FVector Start=Spray->GetComponentLocation(),Dir=Nozzle->GetForwardVector();
 FCollisionQueryParams Q(SCENE_QUERY_STAT(ExtSpray),false,GetOwner()); Q.AddIgnoredActor(Pawn.Get());
 FHitResult Block;
 float Reach=SprayRange;
 if(GetWorld()->LineTraceSingleByChannel(Block,Start,Start+Dir*SprayRange,ECC_Visibility,Q)) Reach=FMath::Max(0.f,Block.Distance);
 Spray->SetVariableFloat(TEXT("User.Range"),Reach);
 for(TActorIterator<ACrisisFireSource> It(GetWorld());It;++It) {
  ACrisisFireSource* F=*It;
  if(!F->IsFireActive() || F->bSparks || F->bExtinguished) continue;
  const FVector Base=F->GetActorLocation()+FVector(0,0,35);
  const FVector V=Base-Start; const float Along=FVector::DotProduct(V,Dir);
  if(Along<0 || Along>FMath::Min(SprayRange,Reach+35) || (V-Dir*Along).Size()>22.f+Along*.13f) continue;
  FHitResult Sight;
  if(GetWorld()->LineTraceSingleByChannel(Sight,Start,Base,ECC_Visibility,Q) && Sight.GetActor()!=F) continue;
  float& Dose=Doses.FindOrAdd(F); Dose+=Dt;
  F->ApplyExtinguisherDose(Dt/FMath::Max(1.f,SuppressionSeconds));
  if(F->bExtinguished) Report(TEXT("FireSuppressed"));
 }
}
int32 UCrisisExtinguisherComponent::GetResiduePatchCount() const {
 int32 Count=0;for(const FResiduePatch& P:ResiduePatches) if(P.Visual.IsValid()) ++Count;return Count;
}
void UCrisisExtinguisherComponent::UpdateResidue(float Dt) {
 if(!bLeaveResidue || !ResidueMaterial || !Spray || !Nozzle || !Pawn.IsValid()) return;
 ResidueClock+=Dt;
 if(ResidueClock<FMath::Max(.08f,ResidueInterval)) return;
 ResidueClock=0.f;
 const FVector Start=Spray->GetComponentLocation();
 const FVector F=Nozzle->GetForwardVector(),R=Nozzle->GetRightVector(),U=Nozzle->GetUpVector();
 const FVector Directions[]={F,(F+R*.07f).GetSafeNormal(),(F-R*.07f).GetSafeNormal(),(F+U*.06f).GetSafeNormal(),(F-U*.06f).GetSafeNormal()};
 FCollisionQueryParams Q(SCENE_QUERY_STAT(ExtPowderResidue),false,GetOwner());Q.AddIgnoredActor(Pawn.Get());
 for(const FVector& Dir:Directions) {
  FHitResult Hit;
  if(GetWorld()->LineTraceSingleByChannel(Hit,Start,Start+Dir*SprayRange,ECC_Visibility,Q)) DepositResidue(Hit);
 }
}
void UCrisisExtinguisherComponent::DepositResidue(const FHitResult& Hit) {
 UPrimitiveComponent* Surface=Hit.GetComponent();
 if(!Surface || Hit.bStartPenetrating) return;
 const FVector N=Hit.ImpactNormal.GetSafeNormal();
 ResiduePatches.RemoveAll([](const FResiduePatch& P){return !P.Visual.IsValid() || !P.Surface.IsValid();});
 for(FResiduePatch& P:ResiduePatches) {
  if(P.Surface.Get()!=Surface || !P.Material.IsValid()) continue;
  const FVector Point=Surface->GetComponentTransform().TransformPosition(P.LocalPoint);
  const FVector Normal=Surface->GetComponentTransform().TransformVectorNoScale(P.LocalNormal).GetSafeNormal();
  if(FVector::DistSquared(Point,Hit.ImpactPoint)<FMath::Square(P.Radius*.85f) && FVector::DotProduct(N,Normal)>.9f) {
   P.Coverage=FMath::Min(1.f,P.Coverage+.14f);
   P.Material->SetScalarParameterValue(TEXT("Coverage"),P.Coverage);
   return;
  }
 }
 // Shared weak registry bounds decal cost across all extinguishers and PIE worlds.
 // Existing deposits do not fade or get deleted when the spray stops or the tool is dropped.
 static TArray<TWeakObjectPtr<UStaticMeshComponent>> GlobalPatches;
 GlobalPatches.RemoveAll([](const TWeakObjectPtr<UStaticMeshComponent>& P){return !P.IsValid();});
 int32 WorldCount=0;for(const auto& P:GlobalPatches) if(P->GetWorld()==GetWorld()) ++WorldCount;
 if(ResiduePatches.Num()>=FMath::Clamp(MaxResiduePatches,1,128) || WorldCount>=192) return;
 FResiduePatch P;
 P.Surface=Surface;
 P.LocalPoint=Surface->GetComponentTransform().InverseTransformPosition(Hit.ImpactPoint);
 P.LocalNormal=Surface->GetComponentTransform().InverseTransformVectorNoScale(N);
 P.Radius=FMath::Clamp(10.f+Hit.Distance*.045f,11.f,26.f);
 auto* MID=UMaterialInstanceDynamic::Create(ResidueMaterial,Surface->GetOwner());
 MID->SetScalarParameterValue(TEXT("Coverage"),P.Coverage);
 MID->SetScalarParameterValue(TEXT("Seed"),FMath::FRandRange(0.f,100.f));
 // A thin, lit granular layer avoids Substrate/Forward decal blend differences in VR.
 auto* Layer=NewObject<UStaticMeshComponent>(Surface->GetOwner(),NAME_None,RF_Transient);
 Layer->SetMobility(EComponentMobility::Movable);
 Layer->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Plane.Plane")));
 Layer->SetMaterial(0,MID);Layer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 Layer->SetCanEverAffectNavigation(false);Layer->SetCastShadow(false);Layer->SetReceivesDecals(false);
 Layer->ComponentTags.Add(TEXT("ExtinguisherResidue"));
 Layer->RegisterComponent();
 Layer->AttachToComponent(Surface,FAttachmentTransformRules::KeepWorldTransform);
 Layer->SetAbsolute(false,false,true);
 Layer->SetWorldLocationAndRotation(Hit.ImpactPoint+N*.12f,FRotationMatrix::MakeFromZ(N).ToQuat());
 Layer->SetWorldScale3D(FVector(P.Radius*.02f,P.Radius*.02f,1.f));
 P.Visual=Layer;P.Material=MID;ResiduePatches.Add(P);GlobalPatches.Add(Layer);
}
void UCrisisExtinguisherComponent::SetTestInput(bool Enabled,float L,float R,float LT,float RT) {
 bTest=Enabled; TestInputs[0]=L; TestInputs[1]=R; TestInputs[2]=LT; TestInputs[3]=RT;
}
void UCrisisExtinguisherComponent::TickComponent(float Dt,ELevelTick Type,FActorComponentTickFunction* Fn) {
 Super::TickComponent(Dt,Type,Fn);
 if(!Body || !ResolvePawn()) return;
 if(!IsRunning()) { SetSpray(false); if(BodyHand>=0) ReleaseHand(BodyHand); return; }
 for(int32 H=0;H<2;++H) {
  bool Down=ReadInput(H,false)>.55f;
  if(!Down && WasGrip[H]) ReleaseHand(H);
  if(Down && !WasGrip[H]) {
   if(BodyHand>=0 && H!=BodyHand) TryGrab(H,true);
   else TryGrab(H,false);
  }
  WasGrip[H]=Down;
 }
 if(BodyHand>=0) {
  USceneComponent* G=Grips[BodyHand].Get();
  const FQuat R=G->GetComponentQuat();
  FHitResult H;
  Body->SetWorldLocationAndRotation(G->GetComponentLocation()-R.RotateVector(TankGrip),R,true,&H,ETeleportType::None);
  if(FVector::Dist(GetBodyGrabLocation(),G->GetComponentLocation())>55) ReleaseHand(BodyHand);
 }
 if(NozzleHand>=0) {
  auto* G=Grips[NozzleHand].Get();
  const FVector Origin=Body->GetComponentTransform().TransformPosition(HoseStart);
  FVector Want=G->GetComponentLocation();
  if(FVector::Dist(Origin,Want)>HoseLength+30) ReleaseHand(NozzleHand);
  else {
   Want=Origin+(Want-Origin).GetClampedToMaxSize(HoseLength);
   FCollisionQueryParams Q(SCENE_QUERY_STAT(ExtNozzle),false,GetOwner()); Q.AddIgnoredActor(Pawn.Get()); FHitResult H;
   if(GetWorld()->SweepSingleByChannel(H,Nozzle->GetComponentLocation(),Want,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(3.f),Q)) Want=H.Location+H.Normal*3.f;
   Nozzle->SetWorldLocationAndRotation(Want,G->GetComponentQuat());
  }
 }
 SetSpray(NozzleHand>=0 && ReadInput(NozzleHand,true)>.2f);
 if(bSpraying) {
  RemainingSeconds=FMath::Max(0.f,RemainingSeconds-Dt); ApplySpray(Dt);
  HapticClock+=Dt;
  if(HapticClock>.12f) { HapticClock=0; if(auto* PC=Cast<APlayerController>(Pawn->GetController())) PC->SetHapticsByValue(.45f,.12f,NozzleHand==0?EControllerHand::Left:EControllerHand::Right); }
 }
 UpdateHose();
}
void UCrisisExtinguisherComponent::EndPlay(const EEndPlayReason::Type Reason) {
 SetSpray(false);
 if(BodyHand>=0) ReleaseHand(BodyHand);
 Super::EndPlay(Reason);
}
