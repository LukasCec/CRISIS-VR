#include "CrisisProfile.h"
#include "CrisisLanguage.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "CrisisDanger.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisEarthquake.h"
#include "CrisisFireFX.h"
#include "CrisisGas.h"
#include "CrisisPerson.h"
#include "CrisisRouteOverlay.h"
#include "CrisisRuntimeToolsLibrary.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "UObject/UObjectIterator.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
	const TCHAR* ProfileSlot = TEXT("CrisisProfile");
	constexpr int32 ProfileSkills = 5;
	constexpr int32 StartLevel = 2;
	constexpr int32 FireId = 1, GasId = 2, QuakeId = 3;

	/** Members of Blueprint structs carry generated suffixes; the authored name is stable. */
	template <typename T>
	const T* FieldOf(const UStruct* Type, const TCHAR* Name)
	{
		for (TFieldIterator<FProperty> P(Type); P; ++P)
		{
			if (P->GetAuthoredName() == Name)
			{
				return CastField<T>(*P);
			}
		}
		return nullptr;
	}

	double FieldNumber(const UStruct* Type, const void* Data, const TCHAR* Name, double Default = 0.0)
	{
		const FProperty* P = FieldOf<FProperty>(Type, Name);
		if (const FEnumProperty* E = CastField<FEnumProperty>(P))
		{
			return double(E->GetUnderlyingProperty()->GetSignedIntPropertyValue(E->ContainerPtrToValuePtr<void>(Data)));
		}
		if (const FNumericProperty* N = CastField<FNumericProperty>(P))
		{
			const void* V = N->ContainerPtrToValuePtr<void>(Data);
			return N->IsFloatingPoint() ? N->GetFloatingPointPropertyValue(V) : double(N->GetSignedIntPropertyValue(V));
		}
		if (const FBoolProperty* B = CastField<FBoolProperty>(P))
		{
			return B->GetPropertyValue_InContainer(Data) ? 1.0 : 0.0;
		}
		return Default;
	}

	TArray<FName> FieldNames(const UStruct* Type, const void* Data, const TCHAR* Name)
	{
		TArray<FName> Out;
		const FArrayProperty* A = FieldOf<FArrayProperty>(Type, Name);
		const FNameProperty* Inner = A ? CastField<FNameProperty>(A->Inner) : nullptr;
		if (Inner)
		{
			FScriptArrayHelper H(A, A->ContainerPtrToValuePtr<void>(Data));
			for (int32 i = 0; i < H.Num(); ++i)
			{
				Out.Add(Inner->GetPropertyValue(H.GetRawPtr(i)));
			}
		}
		return Out;
	}

	float FallingScore(double Value, double Full, double None)
	{
		return float(FMath::Clamp((None - Value) / (None - Full), 0.0, 1.0));
	}

	const TCHAR* SkillName(int32 i)
	{
		static const TCHAR* N[] = {TEXT("REACTING SOONER"), TEXT("FINDING THE WAY"), TEXT("AVOIDING DANGER"), TEXT("THE RIGHT PROCEDURE"), TEXT("HELPING OTHERS")};
		return N[FMath::Clamp(i, 0, ProfileSkills - 1)];
	}

	const TCHAR* SkillReason(int32 i)
	{
		static const TCHAR* N[] = {TEXT("your first useful action came late"), TEXT("your way out was much longer than the best safe one"),
		                           TEXT("you were exposed to danger for too long"), TEXT("some steps of the procedure were missing (alarm, call, doors, cover)"),
		                           TEXT("other people needed more help or better information")};
		return N[FMath::Clamp(i, 0, ProfileSkills - 1)];
	}

	FString RowText(const TArray<float>& V)
	{
		return FString::Printf(TEXT("[%s]"), *FString::JoinBy(V, TEXT(","), [](float F) { return FString::Printf(TEXT("%.3f"), F); }));
	}
}

void UCrisisProfile::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Save = Cast<UCrisisProfileSave>(UGameplayStatics::LoadGameFromSlot(ProfileSlot, 0));
	if (!Save || Save->Skills.Num() != ProfileSkills || Save->Levels.Num() != 4)
	{
		ResetProfile();
	}
	if (Save->Group == 0)
	{
		Save->Group = FMath::RandRange(1, 2);
		UGameplayStatics::SaveGameToSlot(Save, ProfileSlot, 0);
	}
	ActorsHandle = FWorldDelegates::OnWorldInitializedActors.AddUObject(this, &UCrisisProfile::OnActorsReady);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UCrisisProfile::Tick), 0.25f);
}

void UCrisisProfile::Deinitialize()
{
	FWorldDelegates::OnWorldInitializedActors.Remove(ActorsHandle);
	FTSTicker::RemoveTicker(TickHandle);
	Super::Deinitialize();
}

void UCrisisProfile::ResetProfile()
{
	Save = Cast<UCrisisProfileSave>(UGameplayStatics::CreateSaveGameObject(UCrisisProfileSave::StaticClass()));
	Save->Skills.Init(0.5f, ProfileSkills);
	Save->Levels.Init(StartLevel, 4);
	Pending.Reset();
	// the session restored from disk belongs to somebody else
	const UGameInstance* GI = GetGameInstance();
	if (const FStructProperty* P = GI ? FindFProperty<FStructProperty>(GI->GetClass(), TEXT("LastSession")) : nullptr)
	{
		if (const FStrProperty* Id = FieldOf<FStrProperty>(P->Struct, TEXT("SessionId")))
		{
			Save->LastSessionId = Id->GetPropertyValue_InContainer(P->ContainerPtrToValuePtr<void>(GI));
		}
	}
	UGameplayStatics::SaveGameToSlot(Save, ProfileSlot, 0);
}

int32 UCrisisProfile::GetLevel(int32 Scenario) const
{
	return Save && Save->Levels.IsValidIndex(Scenario) ? FMath::Clamp(Save->Levels[Scenario], 1, 5) : StartLevel;
}

TArray<float> UCrisisProfile::GetSkills() const
{
	return Save ? Save->Skills : TArray<float>();
}

TArray<FCrisisProfileRun> UCrisisProfile::GetRuns() const
{
	return Save ? Save->Runs : TArray<FCrisisProfileRun>();
}

int32 UCrisisProfile::PresetForLevel(int32 Scenario, int32 Level)
{
	static const int32 FirePresets[] = {3, 0, 4, 1, 2};      // the order of the presets in the level is older than the levels
	const int32 L = FMath::Clamp(Level, 1, 5);
	return Scenario == FireId ? FirePresets[L - 1] : L;        // earthquake: 0 is the static session, 1..5 the levels
}

int32 UCrisisProfile::NextLevel(int32 Level, float Average, bool bCritical)
{
	return FMath::Clamp(Average > 0.8f && !bCritical ? Level + 1 : Average < 0.5f ? Level - 1 : Level, 1, 5);
}

FIntVector4 UCrisisProfile::ScoreParts(bool bSuccess, const TArray<float>& R)
{
	return R.Num() == ProfileSkills ? FIntVector4(bSuccess ? 40 : 0, FMath::RoundToInt(25.f * (0.4f * R[1] + 0.6f * R[2])), FMath::RoundToInt(20.f * (0.7f * R[3] + 0.3f * R[0])), FMath::RoundToInt(15.f * R[4]))
		: FIntVector4(0, 0, 0, 0);
}

void UCrisisProfile::NewParticipant(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	UCrisisProfile* P = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UCrisisProfile>() : nullptr;
	if (!P || !P->Save || P->Save->Runs.IsEmpty())
	{
		return;      // an untouched profile already is a new participant
	}
	const int32 Old = P->Save->Participant, OldGroup = P->Save->Group;
	UGameplayStatics::SaveGameToSlot(P->Save, FString::Printf(TEXT("%s_P%03d"), ProfileSlot, Old), 0);
	P->ResetProfile();
	P->Save->Participant = Old + 1;
	P->Save->Group = Old % 2 == 1 && OldGroup ? 3 - OldGroup : FMath::RandRange(1, 2);      // the second of every pair gets the other group
	UGameplayStatics::SaveGameToSlot(P->Save, ProfileSlot, 0);
}

void UCrisisProfile::StartFinalTest(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UCrisisProfile* P = GI ? GI->GetSubsystem<UCrisisProfile>() : nullptr;
	if (!P)
	{
		return;
	}
	P->bFinalTest = true;
	auto Put = [GI](const TCHAR* Name, int64 Value)
	{
		FProperty* F = FindFProperty<FProperty>(GI->GetClass(), Name);
		if (const FEnumProperty* E = CastField<FEnumProperty>(F))
		{
			E->GetUnderlyingProperty()->SetIntPropertyValue(E->ContainerPtrToValuePtr<void>(GI), Value);
		}
		else if (const FNumericProperty* N = CastField<FNumericProperty>(F))
		{
			N->SetIntPropertyValue(N->ContainerPtrToValuePtr<void>(GI), Value);
		}
		else if (const FBoolProperty* B = CastField<FBoolProperty>(F))
		{
			B->SetPropertyValue_InContainer(GI, Value != 0);
		}
	};
	Put(TEXT("SelectedScenario"), GasId);
	Put(TEXT("SelectedMode"), 1);
	Put(TEXT("bScenarioSelectionValid"), 1);
	Put(TEXT("bModeSelectionValid"), 1);
	Put(TEXT("bRetryPresetValid"), 0);
	UGameplayStatics::OpenLevel(World, TEXT("/Game/Scenarios/Gas/Levels/L_GasScenario"));
}

bool UCrisisProfile::IsAdaptive() const
{
	const UGameInstance* GI = GetGameInstance();
	return GI && int32(FieldNumber(GI->GetClass(), GI, TEXT("SelectedMode"))) == 2;
}

/**
 * Situations are cards: placed ones carry the actor tag "Card:<id>:<skill>:<first level>", the others change a setting of the scenario.
 * The adaptive mode plays level + 2 of them, those for the weakest skill first. A card never closes a way, so every selection is a subset of what was checked.
 */
void UCrisisProfile::ChooseCards(UWorld* World, ACrisisDangerSystem* Danger)
{
	if (!IsAdaptive() || !Save)
	{
		return;
	}
	struct FCard
	{
		FName Id;
		int32 Skill = 0, Level = 1;
		TArray<AActor*> Actors;
		float Order = 0.f;
	};
	const UGameInstance* GI = GetGameInstance();
	const int32 Scenario = int32(FieldNumber(GI->GetClass(), GI, TEXT("SelectedScenario")));
	const int32 Level = GetLevel(Scenario);
	TArray<FCard> Deck;
	ACrisisEarthquakeController* Quake = nullptr;
	ACrisisGasController* Gas = nullptr;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (ACrisisEarthquakeController* Q = Cast<ACrisisEarthquakeController>(*It))
		{
			Quake = Q;
		}
		if (ACrisisGasController* G = Cast<ACrisisGasController>(*It))
		{
			Gas = G;
		}
		for (const FName& Tag : It->Tags)
		{
			TArray<FString> Part;
			if (!Tag.ToString().StartsWith(TEXT("Card:")) || Tag.ToString().ParseIntoArray(Part, TEXT(":")) != 4)
			{
				continue;
			}
			const ACrisisPerson* Person = Cast<ACrisisPerson>(*It);
			const ACrisisFireSource* Source = Cast<ACrisisFireSource>(*It);
			if ((Person && !Person->bTakesPart) || (Source && !Source->IsFireActive()))
			{
				continue;      // not reachable in this variant
			}
			const FName Id(*Part[1]);
			FCard* C = Deck.FindByPredicate([&](const FCard& K) { return K.Id == Id; });
			if (!C)
			{
				C = &Deck.AddDefaulted_GetRef();
				C->Id = Id;
				C->Skill = FMath::Clamp(FCString::Atoi(*Part[2]), 0, ProfileSkills - 1);
				C->Level = FCString::Atoi(*Part[3]);
			}
			C->Actors.Add(*It);
		}
	}
	// the cart belongs to the burning bin: without the fire there is no such card
	const FName Bin(TEXT("BurningBin"));
	const bool bBinBurns = Deck.ContainsByPredicate([&](const FCard& K) { return K.Id == Bin && K.Actors.ContainsByPredicate([](const AActor* A) { return A->IsA<ACrisisFireSource>(); }); });
	auto Setting = [&Deck](const TCHAR* Id, int32 Skill, int32 First)
	{
		FCard& C = Deck.AddDefaulted_GetRef();
		C.Id = Id;
		C.Skill = Skill;
		C.Level = First;
	};
	if (Quake)
	{
		Setting(TEXT("ShortWarning"), 0, 2);
		Setting(TEXT("EarlyDarkness"), 1, 2);
	}
	else if (Gas)
	{
		Setting(TEXT("FastLeak"), 0, 2);
		Setting(TEXT("NervousThermostat"), 2, 3);
	}
	else
	{
		Setting(TEXT("FastSmoke"), 0, 2);
		Setting(TEXT("DarkRooms"), 1, 2);
		Setting(TEXT("HotRoom"), 2, 3);
	}
	int32 Weakest = 0;
	for (int32 i = 1; i < ProfileSkills; ++i)
	{
		Weakest = Save->Skills[i] < Save->Skills[Weakest] ? i : Weakest;
	}
	for (FCard& C : Deck)
	{
		C.Order = (C.Skill == Weakest ? -10.f : Save->Skills[C.Skill]) + FMath::FRand() * 0.15f;
	}
	Deck.Sort([](const FCard& A, const FCard& B) { return A.Order < B.Order; });
	const int32 Limit = Level + 2;
	for (const FCard& C : Deck)
	{
		if (C.Level <= Level && Cards.Num() < Limit && (C.Id != Bin || bBinBurns))
		{
			Cards.Add(C.Id);
			continue;
		}
		for (AActor* A : C.Actors)
		{
			if (ACrisisPerson* Person = Cast<ACrisisPerson>(A))
			{
				Person->Withdraw();
			}
			else if (ACrisisFireSource* Source = Cast<ACrisisFireSource>(A))
			{
				Source->Withdraw();
			}
			else
			{
				A->SetActorHiddenInGame(true);
				A->SetActorEnableCollision(false);
			}
		}
	}
	if (Cards.Contains(TEXT("FastSmoke")))
	{
		Danger->SmokeRate *= 1.3f;
	}
	if (Gas && Cards.Contains(TEXT("FastLeak")))
	{
		Gas->RateScale *= 1.25f;
	}
	if (Gas && Cards.Contains(TEXT("NervousThermostat")))
	{
		Gas->ThermostatSeconds *= 0.6f;
	}
	if (Cards.Contains(TEXT("DarkRooms")))
	{
		Danger->LightsPerFailure += 2;
		Danger->QuietMin *= 0.6f;
		Danger->QuietMax *= 0.6f;
	}
	if (Cards.Contains(TEXT("HotRoom")))
	{
		Danger->FlashoverSeconds *= 0.6f;
	}
	if (Quake && Cards.Contains(TEXT("ShortWarning")) && Quake->Presets.IsValidIndex(Quake->ActivePresetIndex))
	{
		TArray<float>& D = Quake->Presets[Quake->ActivePresetIndex].Durations;
		if (D.IsValidIndex(1))
		{
			D[1] = 3.f;
		}
	}
	if (Quake && Cards.Contains(TEXT("EarlyDarkness")))
	{
		Quake->PowerFailDelay = 1.5f;
	}
}

bool UCrisisProfile::BestWay(UWorld* World, const ACrisisDangerSystem* Danger, TArray<FVector>& Points, float& Length, const FVector* Start, bool bBlind) const
{
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
	const UCameraComponent* Cam = Pawn ? Pawn->FindComponentByClass<UCameraComponent>() : nullptr;
	if (!Cam)
	{
		return false;
	}
	FVector From = Cam->GetComponentLocation();
	From.Z = Pawn->GetActorLocation().Z;
	if (Start)
	{
		From = *Start;
	}
	TArray<FVector> Exits, Fires;
	TArray<FName> Safe;
	const ACrisisGasController* Gas = nullptr;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (const ACrisisQuakeElement* E = Cast<ACrisisQuakeElement>(*It))
		{
			if (E->Kind == ECrisisQuakeElementKind::Assembly && E->bSafeExit)
			{
				Exits.Add(E->GetActorLocation());
			}
		}
		else if (const ACrisisFireSource* F = Cast<ACrisisFireSource>(*It))
		{
			if (F->IsFireActive() && !F->bSparks)
			{
				Fires.Add(F->GetActorLocation());
			}
		}
		else if (const ACrisisGasController* G = Cast<ACrisisGasController>(*It))
		{
			Gas = G;
			Safe = G->SafeExits;
		}
		else if (It->GetClass()->GetName() == TEXT("BP_FireScenarioConfigurator_C"))
		{
			const FArrayProperty* A = FindFProperty<FArrayProperty>(It->GetClass(), TEXT("Presets"));
			const FObjectPropertyBase* O = A ? CastField<FObjectPropertyBase>(A->Inner) : nullptr;
			if (O)
			{
				FScriptArrayHelper H(A, A->ContainerPtrToValuePtr<void>(*It));
				const int32 I = int32(FieldNumber(It->GetClass(), *It, TEXT("ActivePresetIndex")));
				if (const UObject* Preset = H.IsValidIndex(I) ? O->GetObjectPropertyValue(H.GetRawPtr(I)) : nullptr)
				{
					Safe = FieldNames(Preset->GetClass(), Preset, TEXT("SafeExits"));
				}
			}
		}
	}
	for (TActorIterator<AActor> It(World); It && Safe.Num(); ++It)
	{
		if (It->GetClass()->GetName() == TEXT("BP_SafeExit_C"))
		{
			for (TFieldIterator<FNameProperty> P(It->GetClass(), EFieldIterationFlags::None); P; ++P)
			{
				if (Safe.Contains(P->GetPropertyValue_InContainer(*It)))
				{
					Exits.Add(It->GetActorLocation());
				}
			}
		}
	}
	TSet<int32> Leaking;
	if (Gas && Gas->Presets.IsValidIndex(Gas->ActivePresetIndex) && !Gas->bMainClosed)
	{
		for (const FCrisisGasLeak& L : Gas->Presets[Gas->ActivePresetIndex].Leaks)
		{
			Leaking.Add(Danger->FindSpace(L.At));
		}
		Leaking.Remove(INDEX_NONE);
	}
	// a jammed or locked door is on the map, but nobody gets through it with bare hands
	TArray<TPair<FVector, FVector>> Shut;
	for (TObjectIterator<UCrisisDoorHandleComponent> It; It; ++It)
	{
		if (It->GetWorld() == World && It->IsDoorLocked() && It->GetOwner())
		{
			Shut.Emplace(It->GetOwner()->GetActorLocation(), It->GetFreeEdge());
		}
	}
	double BestCost = TNumericLimits<double>::Max(), BestLength = 0.0;
	auto Rate = [&](const TArray<FVector>& Way)
	{
		double Cost = 0.0, Plain = 0.0;
		for (int32 i = 1; i < Way.Num(); ++i)
		{
			const FVector A = Way[i - 1], B = Way[i];
			const double D = FVector::Dist(A, B);
			Plain += D;
			if (bBlind)
			{
				continue;
			}
			for (const TPair<FVector, FVector>& Leaf : Shut)
			{
				FVector P1, P2;
				const double Floor = Leaf.Key.Z;
				if (FMath::Min(A.Z, B.Z) < Floor + 150.0 && FMath::Max(A.Z, B.Z) > Floor - 150.0)
				{
					FMath::SegmentDistToSegmentSafe(FVector(A.X, A.Y, 0), FVector(B.X, B.Y, 0), FVector(Leaf.Key.X, Leaf.Key.Y, 0), FVector(Leaf.Value.X, Leaf.Value.Y, 0), P1, P2);
					Cost += FVector::Dist2D(P1, P2) < 5.0 ? 9000.0 : 0.0;
				}
			}
			for (const FVector& F : Fires)
			{
				if (FMath::Abs(F.Z - A.Z) < 200.0 && FMath::PointDistToSegment(F, A, B) < 170.0)
				{
					Cost += 1.e7;
				}
			}
			const int32 Steps = FMath::Clamp(int32(D / 200.0), 1, 30);
			for (int32 s = 0; s < Steps; ++s)
			{
				const FVector At = FMath::Lerp(A, B, (s + 0.5) / Steps) + FVector(0, 0, 130);
				double Bad = 3.0 * Danger->GetSmokeAt(At) + (Gas ? 5.0 * Gas->GetGasAt(At) : 0.0);
				if (Leaking.Num() && Leaking.Contains(Danger->FindSpace(At)))
				{
					Bad += 15.0;
				}
				Cost += Bad * D / Steps;
			}
		}
		Cost += Plain;
		if (Cost < BestCost)
		{
			BestCost = Cost;
			BestLength = Plain;
			Points = Way;
			Length = float(Plain);
		}
	};
	auto Leg = [World](const FVector& A, const FVector& B, TArray<FVector>& Out)
	{
		const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, A, B);
		if (!Path || Path->PathPoints.Num() < 2 || FVector::Dist2D(Path->PathPoints.Last(), B) > 350.0 || FMath::Abs(Path->PathPoints.Last().Z - B.Z) > 200.0)
		{
			return false;
		}
		Out = Path->PathPoints;
		return true;
	};
	TArray<FVector> Way;
	for (const FVector& To : Exits)
	{
		if (Leg(From, To, Way))
		{
			Rate(Way);
		}
	}
	// the shortest way is spoiled: also try the detours over the other corridors and stairs of this storey
	if (BestCost > BestLength * 1.3)
	{
		TArray<FVector> Over;
		const int32 Here = Danger->FindSpace(From + FVector(0, 0, 100));
		for (int32 i = 0; i < Danger->Spaces.Num(); ++i)
		{
			const FCrisisSpace& S = Danger->Spaces[i];
			const FString Name = S.Name.ToString();
			const bool bWay = Name.Contains(TEXT("CORRIDOR")) || Name.Contains(TEXT("CROSS")) || Name.Contains(TEXT("STAIR")) || Name.Contains(TEXT("LOBBY")) || Name.Contains(TEXT("GALLERY"));
			if (i != Here && bWay && FMath::Abs(S.Min.Z - From.Z) < 150.0)
			{
				Over.Add(FVector((S.Min.X + S.Max.X) * 0.5, (S.Min.Y + S.Max.Y) * 0.5, From.Z));
			}
		}
		// next to a jammed leaf there is often one that opens
		for (TObjectIterator<UCrisisDoorHandleComponent> It; It && Shut.Num(); ++It)
		{
			if (It->GetWorld() != World || It->IsDoorLocked() || !It->GetOwner() || FMath::Abs(It->GetOwner()->GetActorLocation().Z - From.Z) > 150.0)
			{
				continue;
			}
			const FVector Hinge = It->GetOwner()->GetActorLocation();
			for (const TPair<FVector, FVector>& Leaf : Shut)
			{
				if (FMath::Abs(Leaf.Key.Z - Hinge.Z) < 50.0 && FVector::Dist2D(Leaf.Key, Hinge) < 900.0)
				{
					Over.Add(FVector(((Hinge + It->GetFreeEdge()) * 0.5).X, ((Hinge + It->GetFreeEdge()) * 0.5).Y, From.Z));
					break;
				}
			}
		}
		for (const FVector& P : Danger->DetourPoints)
		{
			if (FMath::Abs(P.Z - From.Z) < 150.0)
			{
				Over.Add(P);
			}
		}
		for (const FVector& P : Over)
		{
			TArray<FVector> First, Second;
			if (!Leg(From, P, First))
			{
				continue;
			}
			for (const FVector& To : Exits)
			{
				if (Leg(First.Last(), To, Second))
				{
					Way = First;
					Way.Append(Second.GetData() + 1, Second.Num() - 1);
					Rate(Way);
				}
			}
		}
	}
	return BestCost < 1.e7;
}

bool UCrisisProfile::FindWay(UWorld* World, const ACrisisDangerSystem* Danger, const FVector& From, bool bBlind, TArray<FVector>& Points) const
{
	float Length = 0.f;
	return Danger && BestWay(World, Danger, Points, Length, &From, bBlind);
}

/** Measured from the start of the run: at once, and again when the smoke has shown where it goes (after an earthquake when the rubble lies). */
void UCrisisProfile::FindBestRoute(UWorld* World, const ACrisisDangerSystem* Danger)
{
	if (!bRoutes || RouteTries >= 6 || World->GetTimeSeconds() < RouteClock)
	{
		return;
	}
	for (TActorIterator<ACrisisEarthquakeController> It(World); It; ++It)
	{
		if (It->Phase != ECrisisQuakePhase::PostEarthquake)
		{
			return;
		}
	}
	++RouteTries;
	RouteClock = World->GetTimeSeconds() + 25.f;
	TArray<FVector> Way;
	float Length = 0.f;
	if (BestWay(World, Danger, Way, Length, &StartAt))
	{
		BestRoute = Way;
		BestRouteCm = Length;
		RouteTries = FMath::Max(RouteTries, RouteTries == 1 ? 5 : 6);      // one more look later, then it stays
	}
}

/** Somebody who does not get any closer first sees a green light on the way, and only later a line of text. */
void UCrisisProfile::UpdateHints(UWorld* World, ACrisisDangerSystem* Danger, float Dt)
{
	if (UPointLightComponent* L = HintLight.Get())
	{
		HintLightLeft -= Dt;
		if (HintLightLeft <= 0.f)
		{
			L->DestroyComponent();
			HintLight = nullptr;
		}
		else
		{
			L->SetIntensity(110.f * (0.65f + 0.35f * FMath::Sin(HintLightLeft * 2.5f)) * FMath::Min(1.f, HintLightLeft));
		}
	}
	const AActor* Manager = nullptr;
	const ACrisisEarthquakeController* Quake = nullptr;
	PathClock += Dt;
	if (PathClock < 3.f || !IsAdaptive())
	{
		return;
	}
	const float Step = PathClock;
	PathClock = 0.f;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		Quake = Quake ? Quake : Cast<ACrisisEarthquakeController>(*It);
		Manager = It->GetClass()->GetName() == TEXT("BP_GameManager_C") ? *It : Manager;
	}
	int32 Count = 0;
	if (const FObjectPropertyBase* Ref = Manager ? FindFProperty<FObjectPropertyBase>(Manager->GetClass(), TEXT("EventLoggerRef")) : nullptr)
	{
		const UObject* Log = Ref->GetObjectPropertyValue_InContainer(Manager);
		if (const FArrayProperty* A = Log ? FindFProperty<FArrayProperty>(Log->GetClass(), TEXT("Events")) : nullptr)
		{
			Count = FScriptArrayHelper(A, A->ContainerPtrToValuePtr<void>(Log)).Num();
		}
	}
	const bool bBusy = !Manager || FieldNumber(Manager->GetClass(), Manager, TEXT("bScenarioRunning")) < 0.5 || Danger->bCollapsed || Danger->RollStep >= 0
		|| (Danger->CallStep >= 0 && Danger->CallStep < 3) || (Danger->CallStep >= 3 && Danger->IsSheltered()) || World->GetTimeSeconds() < 15.f
		|| (Quake && Quake->Phase != ECrisisQuakePhase::PostEarthquake);
	TArray<FVector> Way;
	float Left = 0.f;
	if (bBusy || Count != EventCount || !BestWay(World, Danger, Way, Left))
	{
		EventCount = Count;      // something is going on: the player is not lost
		Stuck = 0.f;
		HintStage = bBusy ? 0 : HintStage;
		return;
	}
	if (WayLeft < 0.f || Left < WayLeft - 300.f)
	{
		WayLeft = Left;
		Stuck = 0.f;
		HintStage = 0;
		return;
	}
	Stuck += Step;
	const FVector From = Way[0];
	FVector Ahead = Way.Last();
	double Walk = 0.0;
	for (int32 i = 1; i < Way.Num(); ++i)
	{
		const double D = FVector::Dist(Way[i - 1], Way[i]);
		if (Walk + D >= 450.0)
		{
			Ahead = FMath::Lerp(Way[i - 1], Way[i], (450.0 - Walk) / FMath::Max(1.0, D));
			break;
		}
		Walk += D;
	}
	if (HintStage == 0 && Stuck >= HintSeconds)
	{
		HintStage = 1;
		Stuck = 0.f;
		++Hints;
		if (HintLight.IsValid())
		{
			HintLight->DestroyComponent();
		}
		UPointLightComponent* L = NewObject<UPointLightComponent>(Danger);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetMobility(EComponentMobility::Movable);
		L->SetCastShadows(false);
		L->SetLightColor(FLinearColor(0.1f, 1.f, 0.35f));
		L->SetAttenuationRadius(420.f);
		L->SetIntensity(0.f);
		L->RegisterComponent();
		L->SetWorldLocation(Ahead + FVector(0, 0, 150));
		HintLight = L;
		HintLightLeft = 14.f;
	}
	else if (HintStage == 1 && Stuck >= SecondHintSeconds)
	{
		HintStage = 2;
		Stuck = 0.f;
		++Hints;
		const APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
		const UCameraComponent* Cam = Pawn ? Pawn->FindComponentByClass<UCameraComponent>() : nullptr;
		if (Cam)
		{
			const double Yaw = FRotator::NormalizeAxis((Ahead - From).Rotation().Yaw - Cam->GetComponentRotation().Yaw);
			const TCHAR* Where = FMath::Abs(Yaw) < 45.0 ? TEXT("AHEAD OF YOU") : FMath::Abs(Yaw) > 135.0 ? TEXT("BEHIND YOU") : Yaw > 0.0 ? TEXT("ON YOUR RIGHT") : TEXT("ON YOUR LEFT");
			Danger->ShowNotice(FString::Printf(TEXT("A SAFE WAY OUT IS %s"), Where), 5.f);
		}
	}
	else if (HintStage == 2 && Stuck >= HintSeconds)
	{
		HintStage = 0;      // start again with the light
		WayLeft = Left;
	}
}

/** The debrief, the history and the saved session all show the same final score. */
void UCrisisProfile::WriteScore(int32 Score)
{
	UGameInstance* GI = GetGameInstance();
	auto Put = [Score](const UStruct* Type, void* Data)
	{
		if (const FNumericProperty* P = FieldOf<FNumericProperty>(Type, TEXT("FinalScore")))
		{
			P->SetIntPropertyValue(P->ContainerPtrToValuePtr<void>(Data), int64(Score));
		}
	};
	if (const FStructProperty* P = FindFProperty<FStructProperty>(GI->GetClass(), TEXT("LastSession")))
	{
		Put(P->Struct, P->ContainerPtrToValuePtr<void>(GI));
	}
	const FArrayProperty* A = FindFProperty<FArrayProperty>(GI->GetClass(), TEXT("SessionHistory"));
	const FStructProperty* E = A ? CastField<FStructProperty>(A->Inner) : nullptr;
	if (E)
	{
		FScriptArrayHelper H(A, A->ContainerPtrToValuePtr<void>(GI));
		if (H.Num())
		{
			Put(E->Struct, H.GetRawPtr(H.Num() - 1));
		}
	}
	if (const FNumericProperty* P = FindFProperty<FNumericProperty>(GI->GetClass(), TEXT("LastSessionScore")))
	{
		P->SetIntPropertyValue(P->ContainerPtrToValuePtr<void>(GI), int64(Score));
	}
	if (UFunction* F = GI->FindFunction(TEXT("PersistLastSession")))
	{
		FStructOnScope Args(F);
		GI->ProcessEvent(F, Args.GetStructMemory());
	}
}

FCrisisProfileRun UCrisisProfile::ApplyResult(const FString& SessionId, int32 Scenario, bool bAdaptive, bool bCritical, const TArray<float>& Result)
{
	FCrisisProfileRun R;
	if (!Save || Result.Num() != ProfileSkills || !Save->Levels.IsValidIndex(Scenario))
	{
		return R;
	}
	R.SessionId = SessionId;
	R.Scenario = Scenario;
	R.bAdaptive = bAdaptive;
	R.bCritical = bCritical;
	R.Result = Result;
	R.Before = Save->Skills;
	R.LevelBefore = R.LevelAfter = GetLevel(Scenario);
	float Sum = 0.f;
	for (int32 i = 0; i < ProfileSkills; ++i)
	{
		Save->Skills[i] += 0.4f * (FMath::Clamp(Result[i], 0.f, 1.f) - Save->Skills[i]);
		Sum += Save->Skills[i];
		if (Save->Skills[i] < Save->Skills[R.Focus])
		{
			R.Focus = i;
		}
	}
	R.After = Save->Skills;
	R.Cards = Cards;
	R.Hints = Hints;
	if (bAdaptive)
	{
		R.LevelAfter = NextLevel(R.LevelBefore, Sum / ProfileSkills, bCritical);
		Save->Levels[Scenario] = R.LevelAfter;
	}
	const TCHAR* Change = R.LevelAfter > R.LevelBefore ? TEXT("harder, because you handled this one safely")
		: R.LevelAfter < R.LevelBefore ? TEXT("easier, so that you can practise the basics") : TEXT("equally hard");
	R.Reason = FString::Printf(TEXT("Next time: level %d of 5, %s. "), R.LevelAfter, Change);
	// blame only what really went wrong in this run
	R.Reason += Result[R.Focus] < 0.7f ? FString::Printf(TEXT("Focus on %s: %s."), *FString(SkillName(R.Focus)).ToLower(), SkillReason(R.Focus))
		: FString::Printf(TEXT("You can improve most in %s."), *FString(SkillName(R.Focus)).ToLower());
	Save->LastSessionId = SessionId;
	Save->Runs.Add(R);
	if (Save->Runs.Num() > 100)
	{
		Save->Runs.RemoveAt(0);
	}
	UGameplayStatics::SaveGameToSlot(Save, ProfileSlot, 0);
	return R;
}

/** Actors exist, nothing has begun play and the player has no start yet: the moment to choose the preset. */
void UCrisisProfile::OnActorsReady(const FActorsInitializedParams& Params)
{
	UWorld* World = Params.World;
	if (!World || World->GetGameInstance() != GetGameInstance())
	{
		return;
	}
	if (World->GetName().Contains(TEXT("MainMenu")))
	{
		bFinalTest = false;
	}
	const bool bReview = World->GetName().Contains(TEXT("Debrief"));
	if (!bReview)
	{
		BestRoute.Reset();      // the review still needs it
		BestRouteCm = WalkedCm = RouteClock = 0.f;
		RouteTries = 0;
	}
	Overlay = nullptr;
	RunWorld = World;
	Routes.Reset();
	Peak = 0.f;
	bRoutes = bAnnounced = bPeople = bCards = false;
	Cards.Reset();
	Stuck = PathClock = HintLightLeft = 0.f;
	WayLeft = -1.f;
	Hints = HintStage = EventCount = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->GetClass()->GetName() == TEXT("BP_FireScenarioConfigurator_C"))
		{
			if (const FIntProperty* P = FindFProperty<FIntProperty>(It->GetClass(), TEXT("AdaptivePresetIndex")))
			{
				P->SetPropertyValue_InContainer(*It, PresetForLevel(FireId, GetLevel(FireId)));
			}
		}
	}
}

void UCrisisProfile::MeasureRoutes(UWorld* World)
{
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
	if (!Pawn)
	{
		return;
	}
	bRoutes = true;
	StartAt = Pawn->GetActorLocation();
	auto Walk = [&](const FVector& To)
	{
		const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, Pawn->GetActorLocation(), To);
		const bool bOk = Path && Path->PathPoints.Num() > 1 && FVector::Dist2D(Path->PathPoints.Last(), To) < 350.0;
		return bOk ? float(Path->GetPathLength()) : -1.f;
	};
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (const ACrisisQuakeElement* E = Cast<ACrisisQuakeElement>(*It))
		{
			if (E->Kind == ECrisisQuakeElementKind::Assembly && E->bSafeExit)
			{
				const float L = Walk(E->GetActorLocation());
				if (L > 0.f)
				{
					Routes.Add(E->HazardId, L);
				}
			}
		}
		else if (It->GetClass()->GetName() == TEXT("BP_SafeExit_C"))
		{
			const float L = Walk(It->GetActorLocation());
			for (TFieldIterator<FNameProperty> P(It->GetClass(), EFieldIterationFlags::None); L > 0.f && P; ++P)
			{
				Routes.Add(P->GetPropertyValue_InContainer(*It), L);
			}
		}
		else if (const ACrisisPerson* Person = Cast<ACrisisPerson>(*It))
		{
			bPeople |= Person->bTakesPart;
		}
	}
}

bool UCrisisProfile::Tick(float Dt)
{
	if (UWorld* World = RunWorld.Get())
	{
		ACrisisDangerSystem* Danger = nullptr;
		for (TActorIterator<ACrisisDangerSystem> It(World); It; ++It)
		{
			Danger = *It;
			break;
		}
		if (Danger)
		{
			Peak = FMath::Max(Peak, Danger->Exposure);
			if (!bCards && World->GetTimeSeconds() > 1.8f)
			{
				bCards = true;
				ChooseCards(World, Danger);
			}
			UpdateHints(World, Danger, Dt);
			if (!bRoutes && World->GetTimeSeconds() > 2.f)
			{
				MeasureRoutes(World);
			}
			FindBestRoute(World, Danger);
			if (!bAnnounced && World->GetTimeSeconds() > 2.5f)
			{
				bAnnounced = true;
				const UGameInstance* GI = GetGameInstance();
				const int32 Scenario = int32(FieldNumber(GI->GetClass(), GI, TEXT("SelectedScenario")));
				if (bFinalTest)
				{
					Danger->ShowNotice(TEXT("FINAL TEST"), 5.f);
				}
				else if (IsAdaptive() && Save && Save->Levels.IsValidIndex(Scenario))
				{
					const FString Focus = Save->Runs.Num() ? FString::Printf(TEXT("\nFOCUS: %s"), SkillName(Save->Runs.Last().Focus)) : FString();
					Danger->ShowNotice(FString::Printf(TEXT("LEVEL %d OF 5%s"), GetLevel(Scenario), *Focus), 5.f);
				}
			}
		}
	}
	ReadSession();
	ShowInDebrief();
	return true;
}

/** The game manager stores a finished session in the game instance; every new one is scored once. */
void UCrisisProfile::ReadSession()
{
	const UGameInstance* GI = GetGameInstance();
	const FStructProperty* P = GI ? FindFProperty<FStructProperty>(GI->GetClass(), TEXT("LastSession")) : nullptr;
	const FStrProperty* IdP = P ? FieldOf<FStrProperty>(P->Struct, TEXT("SessionId")) : nullptr;
	if (!Save || !IdP)
	{
		return;
	}
	const UScriptStruct* T = P->Struct;
	const void* S = P->ContainerPtrToValuePtr<void>(GI);
	const FString Id = IdP->GetPropertyValue_InContainer(S);
	if (Id.IsEmpty() || Id == Save->LastSessionId || FieldNumber(T, S, TEXT("bValid")) < 0.5)
	{
		return;
	}
	if (Routes.IsEmpty() && Peak <= 0.f && !bRoutes)
	{
		// restored from disk at start: it was not played with this profile module running
		Save->LastSessionId = Id;
		UGameplayStatics::SaveGameToSlot(Save, ProfileSlot, 0);
		return;
	}
	const int32 Scenario = int32(FieldNumber(T, S, TEXT("Scenario")));
	const bool bSuccess = int32(FieldNumber(T, S, TEXT("CompletionStatus"))) == 1;

	TMap<FName, float> First;
	if (const FArrayProperty* A = FieldOf<FArrayProperty>(T, TEXT("Events")))
	{
		const FStructProperty* E = CastField<FStructProperty>(A->Inner);
		const FNameProperty* EventId = E ? FieldOf<FNameProperty>(E->Struct, TEXT("EventId")) : nullptr;
		FScriptArrayHelper H(A, A->ContainerPtrToValuePtr<void>(S));
		for (int32 i = 0; EventId && i < H.Num(); ++i)
		{
			const FName N = EventId->GetPropertyValue_InContainer(H.GetRawPtr(i));
			if (!First.Contains(N))
			{
				First.Add(N, float(FieldNumber(E->Struct, H.GetRawPtr(i), TEXT("ElapsedScenarioTime"))));
			}
		}
	}
	auto Any = [&First](std::initializer_list<const TCHAR*> Ids)
	{
		for (const TCHAR* N : Ids)
		{
			if (First.Contains(N))
			{
				return true;
			}
		}
		return false;
	};

	TArray<float> R;
	R.Init(0.f, ProfileSkills);
	if (Scenario == QuakeId)
	{
		const float* Shock = First.Find(TEXT("StrongShakingStarted"));
		const float* Tremor = First.Find(TEXT("InitialTremorStarted"));
		const float* Cover = First.Find(TEXT("ProtectiveCoverTaken"));
		const float* From = Tremor ? Tremor : Shock;
		R[0] = From && Cover ? FallingScore(*Cover - *From, 6.0, 25.0) : 0.f;
	}
	else if (Scenario == GasId)
	{
		// the first thing that makes the situation safer, whatever it is
		float Soonest = 1.e6f;
		for (const TCHAR* N : {TEXT("StoveTapClosed"), TEXT("VentilationOpened"), TEXT("IgnitionPrevented"), TEXT("NeighbourWarned"), TEXT("PersonReassured"), TEXT("ChildFound"), TEXT("GasDetectorUsed"), TEXT("ValveKeyTaken"), TEXT("GasValveClosedSafely"), TEXT("GasLeakReported")})
		{
			const float* At = First.Find(N);
			Soonest = At ? FMath::Min(Soonest, *At) : Soonest;
		}
		R[0] = FallingScore(Soonest, 25.0, 100.0);
	}
	else if (FieldNumber(T, S, TEXT("bReactionAvailable")) > 0.5)
	{
		R[0] = FallingScore(FieldNumber(T, S, TEXT("ReactionTime")), 15.0, 75.0);
	}

	float Best = 0.f;
	for (const FName& Exit : FieldNames(T, S, TEXT("SafeExitIds")))
	{
		const float* L = Routes.Find(Exit);
		Best = L && (Best <= 0.f || *L < Best) ? *L : Best;
	}
	Best = FMath::Max(Best, BestRouteCm);      // a detour around the danger is not a longer way than necessary
	const double Walked = FieldNumber(T, S, TEXT("TotalDistance"));
	WalkedCm = float(Walked);
	// helping people and errands make the way longer, so half of the ideal is still a full result
	R[1] = !bSuccess ? 0.2f : Best <= 0.f || Walked <= 0.0 ? 0.5f : float(FMath::Clamp((Best / Walked - 0.15) / 0.35, 0.0, 1.0));

	const int32 Critical = int32(FieldNumber(T, S, TEXT("CriticalCount"))), Unsafe = int32(FieldNumber(T, S, TEXT("UnsafeCount")));
	const int32 Wrong = FMath::Max(0, int32(FieldNumber(T, S, TEXT("IncorrectCount"))) - Unsafe);
	R[2] = FMath::Clamp(1.f - Peak - 0.12f * Unsafe - 0.08f * Wrong - 0.2f * Critical, 0.f, 1.f);
	// a wrong exit and every hint mean that the way was not clear to the player
	R[1] = FMath::Max(0.f, R[1] - (Any({TEXT("UnsafeExitAttempted")}) ? 0.2f : 0.f) - FMath::Min(0.3f, 0.1f * Hints));

	if (Scenario == QuakeId)
	{
		R[3] = 0.25f * (Any({TEXT("ProtectedDuringMainShock")}) + Any({TEXT("GasSupplyShutOff"), TEXT("PowerIsolated"), TEXT("EvacuationAlarmRaised")})
			+ Any({TEXT("EarthquakeEmergencyReported"), TEXT("EmergencyPhoneUsed")}) + !Any({TEXT("ElevatorUsedDuringEarthquake")}));
	}
	else if (Scenario == GasId)
	{
		const bool bSpark = Any({TEXT("ElectricalSwitchUsedNearGas"), TEXT("DoorbellNearGas"), TEXT("IgnitionSourceActivated"), TEXT("CalledFromGas"), TEXT("GasExplosion")});
		const bool bBurns = int32(FieldNumber(T, S, TEXT("PresetIndex"))) == 5;      // there the valve has to be left alone
		R[3] = 0.25f * ((bBurns ? !Any({TEXT("GasValveApproachedInFire")}) : Any({TEXT("GasValveClosedSafely")})) + Any({TEXT("GasLeakReported")})
			+ Any({TEXT("StoveTapClosed"), TEXT("VentilationOpened"), TEXT("GasDetectorUsed"), TEXT("IgnitionPrevented"), TEXT("NeighbourWarned")}) + !bSpark);
	}
	else
	{
		R[3] = 0.25f * (Any({TEXT("FireAlarmPressed")}) + Any({TEXT("EmergencyPhoneUsed")})
			+ Any({TEXT("DoorHeatChecked"), TEXT("DoorClosed"), TEXT("ShelterStarted"), TEXT("DoorGapSealed")}) + !Any({TEXT("ElevatorUsedDuringFire")}));
	}

	const float Informed = Any({TEXT("RollCallAccurate"), TEXT("ShelterRescued")}) ? 0.5f : Any({TEXT("RollCallUnknown")}) ? 0.25f : 0.f;
	const bool bHelped = Any({TEXT("PersonLedOut"), TEXT("PersonReassured"), TEXT("PersonSupported"), TEXT("PersonFreed"), TEXT("PersonInRefuge"), TEXT("PersonStoppedAtLift"),
	                          TEXT("PersonStoppedAtEscalator"), TEXT("ChildFound"), TEXT("InjuredPersonAssisted"), TEXT("NeighbourWarned"), TEXT("IgnitionPrevented"), TEXT("PersonHeldBack")});
	const float Harm = Any({TEXT("PersonTookLift"), TEXT("PersonHurtOnEscalator"), TEXT("PersonWentBack"), TEXT("IgnitionNotPrevented")}) ? 0.2f : 0.f;
	R[4] = FMath::Clamp(Informed + (bHelped || !bPeople ? 0.5f : 0.f) - Harm, 0.f, 1.f);

	const FCrisisProfileRun Run = ApplyResult(Id, Scenario, int32(FieldNumber(T, S, TEXT("TrainingMode"))) == 2, !bSuccess || Critical > 0, R);
	const FIntVector4 Part = ScoreParts(bSuccess, R);
	const int32 Score = Part.X + Part.Y + Part.Z + Part.W;
	if (Save->Runs.Num())
	{
		Save->Runs.Last().Score = Score;
		UGameplayStatics::SaveGameToSlot(Save, ProfileSlot, 0);
	}
	WriteScore(Score);
	PendingParts = Part;
	bPendingGas = Scenario == GasId;
	PendingScore = FString::Printf(TEXT("result %d way %d steps %d help %d"), Part.X, Part.Y, Part.Z, Part.W);
	Pending = Run.bAdaptive ? Run.Reason : FString();
	const FString Line = FString::Printf(TEXT("{\"participant\":%d,\"group\":\"%s\",\"run\":%d,\"finalTest\":%s,\"presetIndex\":%d,\"score\":%d,\"scoreParts\":[%d,%d,%d,%d],\"hints\":%d,\"cards\":\"%s\",\"session\":\"%s\",\"scenario\":%d,\"adaptive\":%s,\"critical\":%s,\"bestRouteCm\":%.0f,\"walkedCm\":%.0f,\"peakExposure\":%.3f,\"result\":%s,\"before\":%s,\"after\":%s,\"levelBefore\":%d,\"levelAfter\":%d,\"focus\":%d,\"reason\":\"%s\"}\n"),
		Save->Participant, Save->Group == 1 ? TEXT("A") : TEXT("B"), Save->Runs.Num(), bFinalTest ? TEXT("true") : TEXT("false"), int32(FieldNumber(T, S, TEXT("PresetIndex"))), Score, Part.X, Part.Y, Part.Z, Part.W, Hints, *FString::JoinBy(Cards, TEXT(","), [](const FName& N) { return N.ToString(); }), *Id.ReplaceCharWithEscapedChar(), Scenario, Run.bAdaptive ? TEXT("true") : TEXT("false"), Run.bCritical ? TEXT("true") : TEXT("false"), Best, Walked, Peak,
		*RowText(R), *RowText(Run.Before), *RowText(Run.After), Run.LevelBefore, Run.LevelAfter, Run.Focus, *Run.Reason.ReplaceCharWithEscapedChar());
	FFileHelper::SaveStringToFile(Line, *(UCrisisRuntimeToolsLibrary::GetExportDirectory() / TEXT("profile_history.jsonl")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
	bFinalTest = false;      // trying again from the review is an ordinary run
}

/** One sentence under the recommendation of the debrief overview, the parts of the score and the recommended way on the map. */
void UCrisisProfile::ShowInDebrief()
{
	for (TObjectIterator<UUserWidget> It; It; ++It)
	{
		if (It->GetClass()->GetName() == TEXT("WBP_MainMenu_C") && It->GetGameInstance() == GetGameInstance())
		{
			// the button shows whose profile is active
			if (UUserWidget* Button = Cast<UUserWidget>(It->GetWidgetFromName(TEXT("Btn_NewParticipant"))))
			{
				const FString Want = FString::Printf(TEXT("NEW PARTICIPANT  (NOW %d, GROUP %s)"), GetParticipant(), GetGroup() == 1 ? TEXT("A") : TEXT("B"));
				const UCrisisLanguage* Lang = GetGameInstance()->GetSubsystem<UCrisisLanguage>();
				Button->WidgetTree->ForEachWidget([&Want, Lang](UWidget* W)
				{
					UTextBlock* T = Cast<UTextBlock>(W);
					if (T && Lang->Source(T).StartsWith(TEXT("NEW PARTICIPANT")) && Lang->Source(T) != Want)
					{
						T->SetText(FText::FromString(Want));
					}
				});
			}
			continue;
		}
		if (It->GetClass()->GetName() != TEXT("WBP_Debrief_C") || It->GetGameInstance() != GetGameInstance())
		{
			continue;
		}
		if (UUserWidget* Painter = Cast<UUserWidget>(It->GetWidgetFromName(TEXT("RoutePaint"))))
		{
			Painter->SetClipping(EWidgetClipping::ClipToBounds);      // yards reach beyond the drawn part of the plan
			UOverlay* Layers = Cast<UOverlay>(Painter->GetParent());
			if (Layers && BestRoute.Num() > 1 && (!Overlay || Overlay->GetParent() != Layers))
			{
				Overlay = CreateWidget<UCrisisRouteOverlay>(*It, UCrisisRouteOverlay::StaticClass());
				if (Overlay)
				{
					Overlay->SetVisibility(ESlateVisibility::HitTestInvisible);
					if (UOverlaySlot* Place = Layers->AddChildToOverlay(Overlay))
					{
						Place->SetHorizontalAlignment(HAlign_Fill);
						Place->SetVerticalAlignment(VAlign_Fill);
					}
				}
			}
			if (Overlay)
			{
				Overlay->Follow(Painter, BestRoute, BestRouteCm, WalkedCm);
			}
		}
		const UCrisisLanguage* Lang = GetGameInstance()->GetSubsystem<UCrisisLanguage>();
		if (UUserWidget* Card = PendingScore.IsEmpty() ? nullptr : Cast<UUserWidget>(It->GetWidgetFromName(TEXT("CardScore"))))
		{
			Card->WidgetTree->ForEachWidget([this, Lang](UWidget* W)
			{
				UTextBlock* T = Cast<UTextBlock>(W);
				if (T && Lang->Source(T).StartsWith(TEXT("start ")))
				{
					T->SetText(FText::FromString(PendingScore));
				}
			});
		}
		if (bPendingGas)
		{
			// this house has a cellar, so its storeys are called differently
			static const TCHAR* Storeys[] = {TEXT("F0  BASEMENT"), TEXT("F1  GROUND FLOOR"), TEXT("F2  FIRST FLOOR")};
			if (const FArrayProperty* A = FindFProperty<FArrayProperty>(It->GetClass(), TEXT("FloorLabels")); A && CastField<FStrProperty>(A->Inner))
			{
				FScriptArrayHelper H(A, A->ContainerPtrToValuePtr<void>(*It));
				UTextBlock* Label = Cast<UTextBlock>(It->GetWidgetFromName(TEXT("RtFloorLabel")));
				for (int32 i = 0; i < FMath::Min(H.Num(), 3); ++i)
				{
					FString& Name = *reinterpret_cast<FString*>(H.GetRawPtr(i));
					if (Name != Storeys[i])
					{
						if (Label && Lang->Source(Label) == Name)
						{
							Label->SetText(FText::FromString(Storeys[i]));
						}
						Name = Storeys[i];
					}
				}
			}
		}
		if (!PendingScore.IsEmpty())
		{
			auto Put = [&It, Lang](const TCHAR* Name, const FString& Value)
			{
				UTextBlock* T = Cast<UTextBlock>(It->GetWidgetFromName(Name));
				if (T && Lang->Source(T) != Value)
				{
					T->SetText(FText::FromString(Value));
				}
			};
			const TCHAR* Names[] = {TEXT("DecInitial"), TEXT("DecEarned"), TEXT("DecLost"), TEXT("DecFinal")};
			const TCHAR* Keys[] = {TEXT("RESULT"), TEXT("WAY"), TEXT("STEPS"), TEXT("HELPING")};
			const int32 Most[] = {40, 25, 20, 15};
			for (int32 i = 0; i < 4; ++i)
			{
				Put(Names[i], FString::Printf(TEXT("%d / %d"), PendingParts[i], Most[i]));
				Put(*FString::Printf(TEXT("%s_Key"), Names[i]), Keys[i]);
			}
			Put(TEXT("DecReqNote"), TEXT("The score is the sum of these parts. The points below explain it."));
			Put(TEXT("Pf_ChartLabel"), TEXT("DECISION POINTS OVER TIME  (after each scored decision)"));
		}
		UTextBlock* Text = Pending.IsEmpty() ? nullptr : Cast<UTextBlock>(It->GetWidgetFromName(TEXT("OvRecText")));
		const FString Now = Text ? Lang->Source(Text) : FString();
		if (Now.Len() > 3 && !Now.Contains(Pending))
		{
			Text->SetText(FText::FromString(Now + TEXT("\n") + Pending));
		}
	}
}
