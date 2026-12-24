#include "CrisisInstructor.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Camera/CameraComponent.h"
#include "CrisisDanger.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisEarthquake.h"
#include "CrisisFireFX.h"
#include "CrisisGas.h"
#include "CrisisLanguage.h"
#include "CrisisPerson.h"
#include "CrisisProfile.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	const FLinearColor Paper(0.93f, 0.87f, 0.76f), Ink(0.05f, 0.03f, 0.1f), Mint(0.24f, 0.55f, 0.44f), Coral(0.9f, 0.3f, 0.18f);

	const FSlateBrush* Plate(float Radius = 8.f)
	{
		static const FSlateRoundedBoxBrush Big(FLinearColor::White, 8.f), Dot(FLinearColor::White, FVector2f(16.f, 16.f));
		return Radius > 10.f ? &Dot : &Big;
	}

	const FButtonStyle& ButtonLook()
	{
		static const FButtonStyle Look = FButtonStyle()
			.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.42f, 0.72f, 0.6f), 10.f))
			.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.55f, 0.84f, 0.72f), 10.f))
			.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.32f, 0.6f, 0.5f), 10.f))
			.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(0.7f, 0.67f, 0.6f), 10.f))
			.SetNormalPadding(FMargin(14, 9))
			.SetPressedPadding(FMargin(14, 10, 14, 8));
		return Look;
	}
}

/** The plan of one storey, seen from above. */
class SCrisisPlan : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SCrisisPlan) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, UCrisisInstructor* InOwner)
	{
		Owner = InOwner;
		SetCanTick(false);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(780, 560); }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
	{
		const UCrisisInstructor* I = Owner.Get();
		if (!I || !I->GetView().Rooms.Num())
		{
			return Layer;
		}
		const FCrisisInstructorView& V = I->GetView();
		const int32 Storey = I->ShownStorey();
		const FVector2f Size(G.GetLocalSize()), World = V.Area.GetSize();
		const float K = FMath::Min((Size.X - 20.f) / FMath::Max(1.f, World.X), (Size.Y - 20.f) / FMath::Max(1.f, World.Y));
		const FVector2f Off = (Size - World * K) * 0.5f;
		// like on the plan of the review: X to the right, Y up
		auto Map = [&](const FVector2f& P) { return FVector2f(Off.X + (P.X - V.Area.Min.X) * K, Size.Y - Off.Y - (P.Y - V.Area.Min.Y) * K); };
		auto Box = [&](const FVector2f& At, const FVector2f& S, const FLinearColor& C, float Radius, int32 Over)
		{
			FSlateDrawElement::MakeBox(Out, Layer + Over, G.ToPaintGeometry(S, FSlateLayoutTransform(At)), Plate(Radius), ESlateDrawEffect::None, C);
		};
		for (const FCrisisInstructorView::FRoom& R : V.Rooms)
		{
			if (R.Storey != Storey)
			{
				continue;
			}
			const FVector2f A = Map(FVector2f(R.Min.X, R.Max.Y)) + FVector2f(1.5f), B = Map(FVector2f(R.Max.X, R.Min.Y)) - FVector2f(1.5f);
			Box(A, B - A, R.bDark ? FLinearColor(0.36f, 0.36f, 0.5f) : FLinearColor(0.98f, 0.95f, 0.88f), 4.f, 1);
			if (R.Smoke > 0.03f)
			{
				Box(A, B - A, FLinearColor(0.06f, 0.05f, 0.09f, 0.1f + 0.75f * R.Smoke), 4.f, 2);
			}
			if (R.Gas > 0.05f)
			{
				Box(A, B - A, (R.Gas >= 1.f ? Coral : FLinearColor(0.9f, 0.65f, 0.05f)).CopyWithNewOpacity(FMath::Min(0.75f, 0.12f + 0.5f * R.Gas)), 4.f, 2);
			}
		}
		for (const FCrisisInstructorView::FMark& M : V.Marks)
		{
			if (M.Storey != Storey)
			{
				continue;
			}
			const FVector2f At = Map(M.At);
			if (M.Kind < 2)
			{
				FSlateDrawElement::MakeLines(Out, Layer + 3, G.ToPaintGeometry(), TArray<FVector2f>{At, Map(M.To)}, ESlateDrawEffect::None, M.Kind == 0 ? Coral : Mint, true, 4.f);
			}
			else
			{
				const float R = M.Kind == 2 ? 11.f : 8.f;
				Box(At - FVector2f(R), FVector2f(R * 2), M.Kind == 2 ? FLinearColor(1.f, 0.25f, 0.02f) : M.Kind == 3 ? FLinearColor(0.35f, 0.2f, 0.7f) : FLinearColor(0.5f, 0.5f, 0.55f), 40.f, 3);
			}
		}
		if (V.PlayerStorey == Storey && V.bRunning)
		{
			const FVector2f At = Map(V.Player);
			const float A = FMath::DegreesToRadians(V.Yaw);
			FSlateDrawElement::MakeLines(Out, Layer + 5, G.ToPaintGeometry(), TArray<FVector2f>{At, At + FVector2f(FMath::Cos(A), -FMath::Sin(A)) * 26.f}, ESlateDrawEffect::None, Ink, true, 4.f);
			Box(At - FVector2f(11), FVector2f(22), FLinearColor::White, 40.f, 5);
			Box(At - FVector2f(8), FVector2f(16), FLinearColor(0.02f, 0.45f, 0.75f), 40.f, 6);
		}
		return Layer + 6;
	}

private:
	TWeakObjectPtr<UCrisisInstructor> Owner;
};

void UCrisisInstructor::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UCrisisInstructor::Tick), 0.05f);
}

void UCrisisInstructor::Deinitialize()
{
	FTSTicker::RemoveTicker(Handle);
	if (Window.IsValid() && FSlateApplication::IsInitialized())
	{
		Window->SetOnWindowClosed(FOnWindowClosed());
		FSlateApplication::Get().RequestDestroyWindow(Window.ToSharedRef());
	}
	Window.Reset();
	Super::Deinitialize();
}

void UCrisisInstructor::ToggleInstructor(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (UCrisisInstructor* I = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UCrisisInstructor>() : nullptr)
	{
		I->Toggle();
	}
}

ACrisisDangerSystem* UCrisisInstructor::FindDanger() const
{
	UWorld* World = GetGameInstance()->GetWorld();
	if (World)
	{
		TActorIterator<ACrisisDangerSystem> It(World);
		return It ? *It : nullptr;
	}
	return nullptr;
}

bool UCrisisInstructor::MayAct() const
{
	const UCrisisProfile* P = GetGameInstance()->GetSubsystem<UCrisisProfile>();
	return View.bRunning && P && !P->IsExperiment() && !P->IsFinalTest() && !P->IsDaily();
}

bool UCrisisInstructor::Act(int32 Action)
{
	ACrisisDangerSystem* Danger = FindDanger();
	UCrisisProfile* P = GetGameInstance()->GetSubsystem<UCrisisProfile>();
	bool bDone = false;
	if (Danger && Action == 4)
	{
		Danger->LeaveToMenu();      // stopping is always allowed
		return true;
	}
	if (Danger && P && MayAct())
	{
		switch (Action)
		{
		case 0: bDone = Danger->StartEvent(); break;
		case 1: bDone = P->HintNow(); break;
		case 2: Danger->ShowNotice(TEXT("STAY LOW, THE AIR IS BETTER THERE"), 5.f); bDone = true; break;
		default: Danger->ShowNotice(TEXT("CLOSE THE DOORS BEHIND YOU"), 5.f); bDone = true; break;
		}
		if (bDone)
		{
			P->CountInstructor();
		}
	}
	Answer = UCrisisLanguage::Translate(bDone ? TEXT("Done.") : TEXT("Not possible right now."));
	AnswerLeft = 4.f;
	return bDone;
}

void UCrisisInstructor::Toggle()
{
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}
	if (Window.IsValid())
	{
		FSlateApplication::Get().RequestDestroyWindow(Window.ToSharedRef());
		return;
	}
	Refresh();
	const TWeakObjectPtr<UCrisisInstructor> Self(this);
	auto Say = [](const TCHAR* Text) { return FText::FromString(UCrisisLanguage::Translate(Text)); };
	auto Button = [Self, Say](const TCHAR* Text, int32 Action) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonStyle(&ButtonLook())
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.IsEnabled_Lambda([Self, Action] { return Self.IsValid() && (Action == 4 ? Self->GetView().bRunning : Self->MayAct()); })
			.OnClicked_Lambda([Self, Action]
			{
				if (Self.IsValid())
				{
					Self->Act(Action);
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(Say(Text)).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
			];
	};
	auto Storey = [Self](const FText& Text, int32 Step) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonStyle(&ButtonLook())
			.IsFocusable(false)
			.OnClicked_Lambda([Self, Step]
			{
				if (Self.IsValid())
				{
					Self->Follow(Step == 0 ? -1 : FMath::Clamp(Self->ShownStorey() + Step, 0, Self->GetView().Storeys - 1));
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(Text).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
			];
	};
	TSharedRef<SVerticalBox> Side = SNew(SVerticalBox);
	Side->AddSlot().AutoHeight().Padding(0, 0, 0, 10)
	[
		SNew(STextBlock).Text(Say(TEXT("INSTRUCTOR"))).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
	];
	Side->AddSlot().FillHeight(1.f)
	[
		SNew(STextBlock).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).LineHeightPercentage(1.3f).AutoWrapText(true)
		.Text_Lambda([Self] { return Self.IsValid() ? FText::FromString(FString::Join(Self->GetView().Lines, TEXT("\n"))) : FText(); })
	];
	const TPair<const TCHAR*, int32> Actions[] = {{TEXT("START AN EVENT"), 0}, {TEXT("SHOW THE WAY"), 1}, {TEXT("SAY: STAY LOW"), 2}, {TEXT("SAY: CLOSE THE DOORS"), 3}, {TEXT("END THE SESSION"), 4}};
	for (const TPair<const TCHAR*, int32>& A : Actions)
	{
		Side->AddSlot().AutoHeight().Padding(0, 4)[Button(A.Key, A.Value)];
	}
	Window = SNew(SWindow)
		.Title(FText::FromString(TEXT("CRISIS VR")))
		.ClientSize(FVector2D(1100, 680))
		.SupportsMaximize(false)
		.FocusWhenFirstShown(false)
		.ActivationPolicy(EWindowActivationPolicy::Never)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Paper).Padding(16)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().FillHeight(1.f)[SNew(SCrisisPlan, this)]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[Storey(FText::FromString(TEXT("-")), -1)]
						+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0)[Storey(FText::FromString(TEXT("+")), 1)]
						+ SHorizontalBox::Slot().AutoWidth()[Storey(Say(TEXT("FOLLOW THE PLAYER")), 0)]
						+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0).VAlign(VAlign_Center)
						[
							SNew(STextBlock).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
							.Text_Lambda([Self] { return Self.IsValid() ? FText::FromString(UCrisisLanguage::Translate(FString::Printf(TEXT("STOREY %d OF %d"), Self->ShownStorey() + 1, Self->GetView().Storeys))) : FText(); })
						]
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(20, 0, 0, 0)
				[
					SNew(SBox).WidthOverride(270)[Side]
				]
			]
		];
	Window->SetOnWindowClosed(FOnWindowClosed::CreateLambda([Self](const TSharedRef<SWindow>&)
	{
		if (Self.IsValid())
		{
			Self->Window.Reset();
		}
	}));
	FSlateApplication::Get().AddWindow(Window.ToSharedRef());
	FSlateApplication::Get().SetAllUserFocusToGameViewport();
}

void UCrisisInstructor::Refresh()
{
	View = FCrisisInstructorView();
	ACrisisDangerSystem* Danger = FindDanger();
	UWorld* World = GetGameInstance()->GetWorld();
	auto Line = [this](const FString& Text) { View.Lines.Add(UCrisisLanguage::Translate(Text)); };
	if (!Danger || !World)
	{
		Line(TEXT("Waiting for a scenario."));
		return;
	}
	View.bRunning = Danger->IsRunning();
	const ACrisisGasController* Gas = nullptr;
	const ACrisisEarthquakeController* Quake = nullptr;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		Gas = Gas ? Gas : Cast<ACrisisGasController>(*It);
		Quake = Quake ? Quake : Cast<ACrisisEarthquakeController>(*It);
		if (const ACrisisFireSource* F = Cast<ACrisisFireSource>(*It))
		{
			if (F->IsFireActive() && !F->bSparks)
			{
				View.Marks.Add({FVector2f(FVector2D(F->GetActorLocation())), FVector2f::ZeroVector, Danger->StoreyOf(float(F->GetActorLocation().Z) + 30.f), 2});
			}
		}
		else if (const ACrisisPerson* P = Cast<ACrisisPerson>(*It))
		{
			if (P->bTakesPart && P->State != ECrisisPersonState::Passerby && !P->IsHidden())
			{
				View.Marks.Add({FVector2f(FVector2D(P->GetActorLocation())), FVector2f::ZeroVector, Danger->StoreyOf(float(P->GetActorLocation().Z)), Danger->IsPersonOut(P) ? 4 : 3});
			}
		}
	}
	for (int32 i = 0; i < Danger->Spaces.Num(); ++i)
	{
		const FCrisisSpace& S = Danger->Spaces[i];
		FCrisisInstructorView::FRoom& R = View.Rooms.AddDefaulted_GetRef();
		R.Min = FVector2f(FVector2D(S.Min));
		R.Max = FVector2f(FVector2D(S.Max));
		R.Storey = Danger->StoreyOf(float(S.Min.Z) + 60.f);
		R.Smoke = S.Smoke;
		R.Gas = Gas && Gas->Gas.IsValidIndex(i) ? Gas->Gas[i] / FMath::Max(0.1f, Gas->ExplosiveLimit) : 0.f;
		R.bDark = Danger->IsDark((S.Min + S.Max) * 0.5);
		View.Area += R.Min;
		View.Area += R.Max;
		View.Storeys = FMath::Max(View.Storeys, R.Storey + 1);
	}
	for (const FCrisisSpaceLink& L : Danger->Links)
	{
		if (const UCrisisDoorHandleComponent* H = L.Door ? L.Door->FindComponentByClass<UCrisisDoorHandleComponent>() : nullptr)
		{
			const FVector A = L.Door->GetActorLocation();
			View.Marks.Add({FVector2f(FVector2D(A)), FVector2f(FVector2D(H->GetFreeEdge())), Danger->StoreyOf(float(A.Z) + 60.f), Danger->DoorOpenness(L.Door) > 0.2f ? 0 : 1});
		}
	}
	const FVector Head = Danger->HeadPoint();
	View.Player = FVector2f(FVector2D(Head));
	View.PlayerStorey = FMath::Max(0, Danger->StoreyOf(float(Head.Z)));
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
	if (const UCameraComponent* Cam = Pawn ? Pawn->FindComponentByClass<UCameraComponent>() : nullptr)
	{
		View.Yaw = float(Cam->GetComponentRotation().Yaw);
	}
	const UCrisisProfile* Profile = GetGameInstance()->GetSubsystem<UCrisisProfile>();
	const int32 Here = Danger->FindSpace(Head), Time = Danger->Air.Num() ? int32(Danger->Air.Last().Time) : 0;
	Line(!View.bRunning ? FString(TEXT("The scenario has ended.")) : FString::Printf(TEXT("Time: %d:%02d"), Time / 60, Time % 60));
	if (Danger->Spaces.IsValidIndex(Here))
	{
		Line(FString::Printf(TEXT("Room: %s"), *Danger->Spaces[Here].Name.ToString().Replace(TEXT("_"), TEXT(" "))));
	}
	Line(FString::Printf(TEXT("Load on the body: %d %%"), FMath::RoundToInt(Danger->Exposure * 100.f)));
	if (Gas)
	{
		Line(FString::Printf(TEXT("Gas at the head: %d %% of the limit"), FMath::RoundToInt(Gas->HeadGas / FMath::Max(0.1f, Gas->ExplosiveLimit) * 100.f)));
		Line(Gas->bExploded ? TEXT("The gas has exploded.") : Gas->IsLeaking() ? TEXT("The gas is escaping.") : TEXT("The leak is stopped."));
	}
	else
	{
		Line(FString::Printf(TEXT("Smoke at the head: %d %%"), FMath::RoundToInt(Danger->HeadSmoke * 100.f)));
	}
	if (Quake)
	{
		static const TCHAR* Phases[] = {TEXT("Calm before the tremor."), TEXT("First tremor."), TEXT("Strong shaking."), TEXT("After the shaking."), TEXT("Aftershock.")};
		Line(Phases[Quake->Phase == ECrisisQuakePhase::Calm ? 0 : Quake->Phase == ECrisisQuakePhase::InitialTremor ? 1 : Quake->Phase == ECrisisQuakePhase::StrongShaking ? 2 : Quake->Phase == ECrisisQuakePhase::Aftershock ? 4 : 3]);
	}
	else
	{
		Line(Danger->bAlarmOn ? TEXT("Alarm: raised") : TEXT("Alarm: silent"));
	}
	Line(Danger->CallStep >= 3 ? TEXT("Emergency call: made") : Danger->CallStep >= 0 ? TEXT("Emergency call: talking") : TEXT("Emergency call: not yet"));
	Line(FString::Printf(TEXT("People outside: %d, inside: %d"), Danger->CountPeople(true), Danger->CountPeople(false)));
	if (Profile)
	{
		Line(FString::Printf(TEXT("Hints: %d"), Profile->Hints));
		if (Profile->IsExperiment() || Profile->IsFinalTest() || Profile->IsDaily())
		{
			Line(TEXT("Watching only: everybody gets the same conditions."));
		}
	}
	if (AnswerLeft > 0.f)
	{
		View.Lines.Add(FString());
		View.Lines.Add(Answer);
	}
}

bool UCrisisInstructor::Tick(float Dt)
{
	const UWorld* World = GetGameInstance()->GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const bool bDown = PC && PC->IsInputKeyDown(EKeys::F9);
	if (bDown && !bKey)
	{
		Toggle();
	}
	bKey = bDown;
	if (!Window.IsValid())
	{
		return true;
	}
	// a click here must not take the controllers away from the player
	if (FSlateApplication::Get().GetActiveTopLevelWindow() == Window)
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
	AnswerLeft -= Dt;
	Clock += Dt;
	if (Clock > 0.2f)
	{
		Clock = 0.f;
		Refresh();
		Window->Invalidate(EInvalidateWidgetReason::Paint);
	}
	return true;
}

bool UCrisisInstructor::SaveShot(const FString& File) const
{
	TArray<FColor> Pixels;
	FIntVector Size;
	if (!Window.IsValid() || !FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(), Pixels, Size))
	{
		return false;
	}
	for (FColor& C : Pixels)
	{
		C.A = 255;
	}
	return FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), Size.X, Size.Y));
}
