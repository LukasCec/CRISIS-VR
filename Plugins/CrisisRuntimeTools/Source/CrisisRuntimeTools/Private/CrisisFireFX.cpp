#include "CrisisFireFX.h"

#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UObject/UnrealType.h"
#include "UObject/StructOnScope.h"

namespace
{
	struct FFireSizeInfo
	{
		float Intensity;
		float Radius;
	};

	FFireSizeInfo GetInfo(ECrisisFireSize S)
	{
		switch (S)
		{
		case ECrisisFireSize::Small: return {5800.f, 520.f};
		case ECrisisFireSize::Medium: return {15500.f, 700.f};
		case ECrisisFireSize::Large: return {31000.f, 900.f};
		default: return {48000.f, 1100.f};
		}
	}

	bool ReadActive(AActor* A, bool bDefault)
	{
		if (!A)
		{
			return bDefault;
		}
		if (const FBoolProperty* P = CastField<FBoolProperty>(A->GetClass()->FindPropertyByName(TEXT("bIsActive"))))
		{
			return P->GetPropertyValue_InContainer(A);
		}
		return bDefault;
	}

	UNiagaraComponent* MakeNiagara(AActor* Owner, USceneComponent* Parent, UNiagaraSystem* Sys, const FVector& Loc, bool bAuto)
	{
		UNiagaraComponent* C = NewObject<UNiagaraComponent>(Owner, NAME_None, RF_Transient);
		C->SetAsset(Sys);
		C->SetAutoActivate(bAuto);
		C->SetupAttachment(Parent);
		C->SetRelativeLocation(Loc);
		C->RegisterComponent();
		return C;
	}
}

ACrisisFireSource::ACrisisFireSource()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("FireLight"));
	Light->SetupAttachment(Root);
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetCastShadows(false);
	Light->SetLightColor(FLinearColor(1.f, 0.42f, 0.12f));
	FillLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FillLight"));
	FillLight->SetupAttachment(Root);
	FillLight->SetMobility(EComponentMobility::Movable);
	FillLight->SetCastShadows(false);
	FillLight->SetLightColor(FLinearColor(1.f, 0.38f, 0.1f));
}

void ACrisisFireSource::Build()
{
	for (UStaticMeshComponent* V : FlameVolumes) if(V) V->DestroyComponent();
	FlameVolumes.Reset();
	FlameMIDs.Reset();
	if (FireFX) { FireFX->DestroyComponent(); FireFX = nullptr; }
	if (SmokeFX) { SmokeFX->DestroyComponent(); SmokeFX = nullptr; }
	for (UDecalComponent* D : Decals) { if (D) { D->DestroyComponent(); } }
	Decals.Reset();
	DecalMIDs.Reset();

	if (FireSystem)
	{
		const bool bGameW = GetWorld() && GetWorld()->IsGameWorld();
		const bool bAuto = !(bGameW && LinkedActor);      // linked fires start dormant and are switched on by their hazard (no wasted warm-up, no ghost smoke)
		bFxLive = bAuto;
		FireFX = MakeNiagara(this, GetRootComponent(), FireSystem, FVector::ZeroVector, bAuto);
		FireFX->SetSystemFixedBounds(FBox(FVector(-220.f,-220.f,-40.f),FVector(220.f,220.f,420.f)));
		FireFX->SetRelativeScale3D(FVector(FMath::Max(0.1f, SizeScale)));
	}
	if (SmokeSystem)
	{
		SmokeFX = MakeNiagara(this, GetRootComponent(), SmokeSystem, FVector(0.f, 0.f, SmokeHeight * SizeScale), !(GetWorld() && GetWorld()->IsGameWorld() && LinkedActor));
	}
	if (FlameVolumeMesh && FlameVolumeMaterial && !bSparks && FireSystem)
	{
		for(int32 I=0;I<3;++I)
		{
			auto* V=NewObject<UStaticMeshComponent>(this,NAME_None,RF_Transient);
			V->SetStaticMesh(FlameVolumeMesh);
			UMaterialInstanceDynamic* FlameMID=UMaterialInstanceDynamic::Create(FlameVolumeMaterial,V);
			FlameMID->SetScalarParameterValue(TEXT("SuppressionStrength"),VisualFireStrength);
			V->SetMaterial(0,FlameMID);FlameMIDs.Add(FlameMID);
			V->SetMobility(EComponentMobility::Movable);V->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			V->SetCanEverAffectNavigation(false);V->SetCastShadow(false);
			V->SetupAttachment(GetRootComponent());
			V->SetRelativeLocation(FVector((I-1)*12.f*SizeScale,(I==1?7.f:-5.f)*SizeScale,4.f));
			V->SetRelativeScale3D(FVector(SizeScale*(I==1?.9f:.65f),SizeScale*(I==1?.9f:.65f),SizeScale*(I==1?1.15f:.8f)));
			V->RegisterComponent();FlameVolumes.Add(V);
		}
	}
	for (const FCrisisDamageDecal& D : Damage)
	{
		if (!D.Material)
		{
			continue;
		}
		UDecalComponent* C = NewObject<UDecalComponent>(this, NAME_None, RF_Transient);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(D.Material, C);
		M->SetScalarParameterValue(TEXT("Seed"), D.Seed);
		M->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		C->SetDecalMaterial(M);
		C->DecalSize = D.Size;
		C->SetupAttachment(GetRootComponent());
		C->SetRelativeLocationAndRotation(D.Location, D.Rotation);
		C->SetFadeScreenSize(0.002f);
		C->RegisterComponent();
		Decals.Add(C);
		DecalMIDs.Add(M);
	}

	const FFireSizeInfo Info = GetInfo(Size);
	BaseIntensity = Info.Intensity * SizeScale * LightScale;
	Light->SetRelativeLocation(FVector(0.f, 0.f, 70.f * SizeScale + 20.f));
	Light->SetIntensity(BaseIntensity * Intensity);
	Light->SetAttenuationRadius(FMath::Min(950.f, Info.Radius * FMath::Max(0.7f, SizeScale) * 1.6f));
	Light->SetLightColor(bSparks ? FLinearColor(0.75f, 0.8f, 1.f) : FLinearColor(1.f, 0.42f, 0.12f));
	FillLight->SetRelativeLocation(FVector(0.f, 0.f, 90.f * SizeScale + 30.f));
	FillLight->SetIntensity(BaseIntensity * Intensity * 1.0f);
	FillLight->SetAttenuationRadius(Info.Radius * FMath::Max(0.7f, SizeScale) * 0.9f);
	Light->SetCastShadows(bCastLightShadows && !bSparks && Size != ECrisisFireSize::Small);   // one shadowed light per fire; engine limits overlapping shadowed movable lights
	FillLight->SetCastShadows(false);

	const bool bGame = GetWorld() && GetWorld()->IsGameWorld();
	BurnSeconds = bGame ? InitialBurnSeconds : 1.0e6f;      // editor preview shows the fully developed damage
	bBuilt = true;
	{
		const bool bGameNow = GetWorld() && GetWorld()->IsGameWorld();
		bFxLive = !(bGameNow && LinkedActor);
		bFireActive = bFxLive;
		Light->SetVisibility(bFxLive);
		FillLight->SetVisibility(bFxLive);
		for(UStaticMeshComponent* V:FlameVolumes) if(V) V->SetVisibility(bFxLive);
		bFxSynced=false;
	}
	UpdateDecals();
	SetQuality(CurQuality);
}

void ACrisisFireSource::UpdateDecals()
{
	for (int32 i = 0; i < Decals.Num() && i < Damage.Num(); ++i)
	{
		// Damage[] may contain decals without material; indices refer to the built list, so rebuild the mapping on the fly
	}
	int32 Built = 0;
	for (const FCrisisDamageDecal& D : Damage)
	{
		if (!D.Material) { continue; }
		if (!Decals.IsValidIndex(Built) || !DecalMIDs.IsValidIndex(Built)) { break; }
		const float F = FMath::Clamp((BurnSeconds - D.StartSeconds) / FMath::Max(0.1f, D.FullSeconds - D.StartSeconds), 0.f, 1.f);
		const float Eased = F * F * (3.f - 2.f * F);
		DecalMIDs[Built]->SetScalarParameterValue(TEXT("Opacity"), D.MaxOpacity * Eased);
		Decals[Built]->SetVisibility(Eased > 0.003f && (bFireActive || bPersistDamage));
		++Built;
	}
}

void ACrisisFireSource::SetQuality(ECrisisVFXQuality Quality)
{
	CurQuality = Quality;
	if (FireFX)
	{
		FireFX->SetEmitterEnable(TEXT("Embers"), Quality != ECrisisVFXQuality::Low);
		FireFX->SetEmitterEnable(TEXT("FlameCore"), true);
	}
	if (Light)
	{
		Light->SetAttenuationRadius(FMath::Min(950.f, GetInfo(Size).Radius * FMath::Max(0.7f, SizeScale) * 1.6f) * (Quality == ECrisisVFXQuality::Low ? 0.75f : 1.f));
	}
}

void ACrisisFireSource::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Build();
}

void ACrisisFireSource::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (!bBuilt)
	{
		Build();
	}
}

void ACrisisFireSource::BeginPlay()
{
	Super::BeginPlay();
	if (!bBuilt)
	{
		Build();
	}
	BurnSeconds = InitialBurnSeconds;
	UpdateDecals();
	PollLink();
}

void ACrisisFireSource::SetFireActive(bool bActive)
{
	bActive = bActive && (!bExtinguished || VisualFireStrength > 0.003f);
	if (bFxSynced && bActive == bFxLive && bBuilt && (!bActive || !FireFX || FireFX->IsActive()))
	{
		return;
	}
	const bool bFirst = !bFxSynced;
	bFxSynced = true;
	bFxLive = bActive;
	bFireActive = bActive;
	if (FireFX) { bActive ? FireFX->Activate(true) : (bFirst ? FireFX->DeactivateImmediate() : FireFX->Deactivate()); }
	if (SmokeFX) { bActive ? SmokeFX->Activate(true) : (bFirst ? SmokeFX->DeactivateImmediate() : SmokeFX->Deactivate()); }
	if (Light) { Light->SetVisibility(bActive); }
	if (FillLight) { FillLight->SetVisibility(bActive); }
	for(UStaticMeshComponent* V:FlameVolumes) if(V) { V->SetHiddenInGame(!bActive);V->SetVisibility(bActive); }
	if(FireFX) { FireFX->SetHiddenInGame(!bActive);FireFX->SetVisibility(bActive);FireFX->SetRenderingEnabled(bActive); }
	UpdateDecals();
}

void ACrisisFireSource::ApplyExtinguisherDose(float Amount)
{
	if (!bFireActive || bExtinguished || Amount <= 0.f) return;
	SuppressionProgress = FMath::Clamp(SuppressionProgress + Amount, 0.f, 1.f);
	// Logical completion is immediate and reported once by the tool; visual completion has a smooth tail.
	if (SuppressionProgress >= 1.f) bExtinguished = true;
}

void ACrisisFireSource::FinishSuppression()
{
	if (bSuppressionFinalized) return;
	bSuppressionFinalized = true;
	VisualFireStrength = 0.f;
	SetFireActive(false);
	// Keep preset/blocker behavior: only clear a fire hazard after every linked fire has visually died out.
	if (LinkedActor && LinkedActor->GetClass()->GetName() == TEXT("BP_FireHazard_C"))
	{
		bool bAllOut = true;
		for (TActorIterator<ACrisisFireSource> It(GetWorld()); It; ++It)
			if (It->LinkedActor == LinkedActor && !It->bSparks && (!It->bExtinguished || It->VisualFireStrength > 0.003f)) bAllOut = false;
		if (bAllOut)
		{
			if (UFunction* Fn = LinkedActor->FindFunction(TEXT("SetHazardActive")))
			{
				FStructOnScope Args(Fn);
				for (TFieldIterator<FBoolProperty> P(Fn); P; ++P)
					if (P->HasAnyPropertyFlags(CPF_Parm) && !P->HasAnyPropertyFlags(CPF_ReturnParm)) P->SetPropertyValue_InContainer(Args.GetStructMemory(), false);
				LinkedActor->ProcessEvent(Fn, Args.GetStructMemory());
			}
		}
	}
}

void ACrisisFireSource::PollLink()
{
	if (LinkedActor && GetWorld() && GetWorld()->IsGameWorld())
	{
		SetFireActive(ReadActive(LinkedActor, true));
	}
}

void ACrisisFireSource::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	const float TargetStrength = FMath::Clamp(1.f-SuppressionProgress,0.f,1.f);
	const float Response = 1.f-FMath::Exp(-FMath::Max(0.f,DeltaSeconds)/FMath::Max(.1f,SuppressionResponseSeconds));
	VisualFireStrength = FMath::Lerp(VisualFireStrength,TargetStrength,Response);
	if (bExtinguished && VisualFireStrength <= .003f && !bSuppressionFinalized) FinishSuppression();
	for (UMaterialInstanceDynamic* MID : FlameMIDs)
		if(MID) MID->SetScalarParameterValue(TEXT("SuppressionStrength"),VisualFireStrength);
	if(FireFX) FireFX->SetRelativeScale3D(FVector(SizeScale*FMath::Max(.015f,FMath::Pow(VisualFireStrength,.65f))));
	PollClock += DeltaSeconds;
	if (PollClock > 0.4f)
	{
		PollClock = 0.f;
		PollLink();
		if (bFireActive && GetWorld() && GetWorld()->IsGameWorld())
		{
			BurnSeconds += 0.4f * DamageSpeed;
			UpdateDecals();
		}
	}
	if (!bFireActive || !Light)
	{
		return;
	}
	const float T = Clock + Seed * 3.17f;
	// layered flicker: fast flutter + slow breathing + occasional gusts; clearly visible but never a strobe
	float F = 0.62f + 0.24f * FMath::Sin(T * 9.7f) + 0.16f * FMath::Sin(T * 17.3f + 1.3f) + 0.10f * FMath::Sin(T * 27.1f + 0.7f) + 0.20f * FMath::Sin(T * 3.1f + 0.4f);
	const float Gust = FMath::Max(0.f, FMath::Sin(T * 1.37f + Seed) * FMath::Sin(T * 0.53f + 2.0f));
	F += 0.55f * Gust;
	F = FMath::Clamp(F, 0.2f, 1.9f);
	for(int32 I=0;I<FlameVolumes.Num();++I) if(UStaticMeshComponent* V=FlameVolumes[I])
	{
		const float Grow=FMath::Pow(VisualFireStrength,.65f)*SizeScale;
		const float Pulse=1.f+.12f*FMath::Sin(T*7.f+I*2.f)+.06f*FMath::Sin(T*13.f+I);
		const float Width=(I==1?.9f:.65f)*Grow;
		V->SetRelativeScale3D(FVector(Width,Width,(I==1?1.15f:.8f)*Grow*Pulse));
	}
	if (bSparks)
	{
		F = (FMath::Frac(T * 1.7f) < 0.12f) ? 1.4f : 0.5f + 0.1f * FMath::Sin(T * 9.f);
	}
	else
	{
		// colour temperature follows brightness: dimmer = redder, brighter = yellower
		const float K = FMath::Clamp((F - 0.4f) / 1.0f, 0.f, 1.f);
		Light->SetLightColor(FMath::Lerp(FLinearColor(1.f, 0.22f, 0.05f), FLinearColor(1.f, 0.62f, 0.25f), K));
		// the light wanders a little so shadows and highlights move
		Light->SetRelativeLocation(FVector(14.f * FMath::Sin(T * 2.3f), 14.f * FMath::Sin(T * 1.9f + 1.0f), 70.f * SizeScale + 20.f + 10.f * FMath::Sin(T * 3.7f)));
	}
	Light->SetIntensity(BaseIntensity * Intensity * F * FMath::Pow(VisualFireStrength,1.15f));
	if (FillLight)
	{
		const float G = 0.55f * F + 0.45f * (0.8f + 0.25f * FMath::Sin(T * 2.3f + 0.9f) + 0.15f * FMath::Sin(T * 5.9f));
		FillLight->SetIntensity(BaseIntensity * Intensity * 1.0f * G * FMath::Pow(VisualFireStrength,1.15f));
		FillLight->SetLightColor(Light->GetLightColor());
	}
}

// ------------------------------------------------------------------ director
ACrisisFXDirector::ACrisisFXDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.4f;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ACrisisFXDirector::SetQuality(ECrisisVFXQuality NewQuality)
{
	Quality = NewQuality;
	ApplyQuality();
}

void ACrisisFXDirector::ApplyQuality()
{
	UWorld* W = GetWorld();
	if (!W || !W->IsGameWorld())
	{
		return;
	}
	for (TActorIterator<ACrisisFireSource> It(W); It; ++It)
	{
		It->SetQuality(Quality);
	}
	// optional ambience (tag "FX_Optional") is switched off on Low, tag "FX_Haze" additionally on Medium
	for (TActorIterator<AActor> It(W); It; ++It)
	{
		AActor* A = *It;
		const bool bOpt = A->ActorHasTag(TEXT("FX_Optional"));
		const bool bHaze = A->ActorHasTag(TEXT("FX_Haze"));
		if (!bOpt && !bHaze)
		{
			continue;
		}
		const bool bOn = Quality == ECrisisVFXQuality::High || (Quality == ECrisisVFXQuality::Medium && !bHaze && bOpt) || (Quality == ECrisisVFXQuality::Medium && bHaze && !bOpt);
		TArray<UNiagaraComponent*> Comps;
		A->GetComponents<UNiagaraComponent>(Comps);
		for (UNiagaraComponent* C : Comps)
		{
			if (!bOn)
			{
				C->DeactivateImmediate();
			}
			else if (!A->ActorHasTag(TEXT("FX_Base")))      // corridor haze is started by the smoke simulation
			{
				C->Activate();
			}
		}
		A->SetActorHiddenInGame(!bOn);
	}
}

void ACrisisFXDirector::Apply()
{
	UWorld* W = GetWorld();
	if (!W || !W->IsGameWorld())
	{
		return;
	}
	for (const FCrisisFXLink& L : Links)
	{
		if (!L.Source)
		{
			continue;
		}
		const bool bShow = ReadActive(L.Source, true) != L.bInvert;
		for (AActor* T : L.Targets)
		{
			if (!T)
			{
				continue;
			}
			if (ACrisisFireSource* F = Cast<ACrisisFireSource>(T))
			{
				F->SetFireActive(bShow);
				continue;
			}
			bool* Prev = LastState.Find(T);
			if (Prev && *Prev == bShow)
			{
				continue;
			}
			LastState.Add(T, bShow);
			TArray<UNiagaraComponent*> Comps;
			T->GetComponents<UNiagaraComponent>(Comps);
			if (Comps.Num() > 0)
			{
				for (UNiagaraComponent* C : Comps)
				{
					bShow ? C->Activate(true) : C->DeactivateImmediate();
				}
			}
			T->SetActorHiddenInGame(!bShow && Comps.Num() == 0);
		}
	}
}

void ACrisisFXDirector::BeginPlay()
{
	Super::BeginPlay();
	SetActorTickInterval(PollSeconds);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const FString ClassName = It->GetClass()->GetName();
		if (ClassName == TEXT("BP_ElectricalPanel_C"))
		{
			ElectricalPanels.Add(*It);
		}
		else if (ClassName == TEXT("BP_FireHazard_C"))
		{
			FireZones.Add(*It);
		}
	}
	ApplyQuality();
	Apply();
	UpdateElectricalPanels();
}

void ACrisisFXDirector::UpdateElectricalPanels()
{
	constexpr float Margin = 150.f;
	for (const TWeakObjectPtr<AActor>& Panel : ElectricalPanels)
	{
		if (!Panel.IsValid())
		{
			continue;
		}
		bool bInFire = false;
		for (const TWeakObjectPtr<AActor>& Zone : FireZones)
		{
			if (!Zone.IsValid() || !ReadActive(Zone.Get(), false))
			{
				continue;
			}
			const FStructProperty* ExtentProp = FindFProperty<FStructProperty>(Zone->GetClass(), TEXT("ZoneExtent"));
			if (!ExtentProp || ExtentProp->Struct != TBaseStructure<FVector>::Get())
			{
				continue;
			}
			const FVector Extent = *ExtentProp->ContainerPtrToValuePtr<FVector>(Zone.Get());
			const FVector Local = Zone->GetActorTransform().InverseTransformPosition(Panel->GetActorLocation()).GetAbs();
			if (Local.X <= Extent.X + Margin && Local.Y <= Extent.Y + Margin && Local.Z <= Extent.Z + Margin)
			{
				bInFire = true;
				break;
			}
		}
		if (const FNameProperty* EventProp = FindFProperty<FNameProperty>(Panel->GetClass(), TEXT("InteractionEventId")))
		{
			EventProp->SetPropertyValue_InContainer(Panel.Get(), bInFire ? FName(TEXT("ElectricalPanelTampered")) : FName(TEXT("ElectricalPanelIsolated")));
		}
	}
}

void ACrisisFXDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Apply();
	UpdateElectricalPanels();
}
