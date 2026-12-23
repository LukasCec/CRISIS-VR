#include "CrisisLanguage.h"

#include "Blueprint/UserWidget.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/TextRenderComponent.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Internationalization/LocKeyFuncs.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/UObjectIterator.h"

namespace
{
	struct FTemplate
	{
		TArray<FString> Parts;      // the fixed pieces around {0}, {1}...
		FString Out;
		int32 Fixed = 0;
	};

	using FTexts = TMap<FString, FString, FDefaultSetAllocator, FLocKeyMapFuncs<FString>>;      // plain FString keys would ignore case
	FTexts Exact;
	TArray<FTemplate> Templates;
	FTexts Cache;
	TSet<FString> Missing;
	FString Place;                     // "debrief" while the review is open: some words mean something else there
	bool bLoaded = false, bSlovakNow = true;
	int32 Version = 0;

	const TCHAR* Section = TEXT("CrisisLanguage");

	/** Same text whatever the spacing and the kind of dash or dot between two parts. */
	FString Key(const FString& In)
	{
		FString R;
		R.Reserve(In.Len());
		for (TCHAR C : In)
		{
			if (C == '\r')
			{
				continue;
			}
			if (C == 0x2022 || C == 0x00B7 || C == 0x2013 || C == 0x2014 || C == 0xFFFD || C == 0x0095 || C == 0x0097)
			{
				C = '-';
			}
			if (C == '\t' || C == 0x00A0)
			{
				C = ' ';
			}
			if (C == ' ' && (R.IsEmpty() || R[R.Len() - 1] == ' ' || R[R.Len() - 1] == '\n'))
			{
				continue;
			}
			if (C == '\n' && R.Len() && R[R.Len() - 1] == ' ')
			{
				R.RemoveAt(R.Len() - 1);
			}
			R.AppendChar(C);
		}
		while (R.ReplaceInline(TEXT(" - - "), TEXT(" - ")))      // a part between two dots was empty
		{
		}
		return R.TrimStartAndEnd();
	}

	float SlotPadding(const UWidget* W)
	{
		const UPanelSlot* S = W->Slot;
		if (const UHorizontalBoxSlot* H = Cast<UHorizontalBoxSlot>(S))
		{
			return H->GetPadding().Left + H->GetPadding().Right;
		}
		if (const UVerticalBoxSlot* V = Cast<UVerticalBoxSlot>(S))
		{
			return V->GetPadding().Left + V->GetPadding().Right;
		}
		const UOverlaySlot* O = Cast<UOverlaySlot>(S);
		return O ? O->GetPadding().Left + O->GetPadding().Right : 0.f;
	}

	/** How much of its size a text may keep so that it stays inside the button or card of a fixed width around it.
	 *  Works from the set sizes: a widget drawn into the world has no layout to ask. */
	float FitScale(const UTextBlock* T)
	{
		const float Want = T->GetDesiredSize().X;
		if (Want < 1.f)
		{
			return -1.f;      // not built yet
		}
		float Taken = 0.f;
		const UWidget* W = T;
		for (int32 i = 0; i < 24; ++i)
		{
			const UPanelWidget* P = W->GetParent();
			if (!P)
			{
				W = W->GetTypedOuter<UUserWidget>();      // on into the widget that uses this one
				if (!W || !W->GetParent())
				{
					return 1.f;
				}
				continue;
			}
			Taken += SlotPadding(W);
			if (const UHorizontalBox* Row = Cast<UHorizontalBox>(P))
			{
				for (int32 c = 0; c < Row->GetChildrenCount(); ++c)
				{
					const UWidget* Other = Row->GetChildAt(c);
					if (Other != W && Other->GetVisibility() != ESlateVisibility::Collapsed)
					{
						Taken += Other->GetDesiredSize().X + SlotPadding(Other);
					}
				}
			}
			else if (const UBorder* Frame = Cast<UBorder>(P))
			{
				Taken += Frame->GetPadding().Left + Frame->GetPadding().Right;
			}
			else if (const USizeBox* Box = Cast<USizeBox>(P); Box && Box->GetWidthOverride() > 0.f)
			{
				const float Room = Box->GetWidthOverride() - Taken;
				return Want <= Room ? 1.f : FMath::Clamp(Room / Want, 0.6f, 1.f);
			}
			W = P;
		}
		return 1.f;
	}

	void Load()
	{
		bLoaded = true;
		++Version;
		Exact.Reset();
		Templates.Reset();
		Cache.Reset();
		Missing.Reset();
		TArray<FString> Lines;
		FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("Core/Language/sk.txt")));
		for (const FString& L : Lines)
		{
			FString En, Sk;
			if (L.StartsWith(TEXT("#")) || !L.Split(TEXT(" => "), &En, &Sk))
			{
				continue;
			}
			En = Key(En.Replace(TEXT("\\n"), TEXT("\n")));
			Sk = Sk.Replace(TEXT("\\n"), TEXT("\n"));
			if (!En.Contains(TEXT("{0}")))
			{
				Exact.Add(En, Sk);
				continue;
			}
			FTemplate T;
			T.Out = Sk;
			for (int32 i = 0;; ++i)
			{
				FString Before, After;
				if (!En.Split(FString::Printf(TEXT("{%d}"), i), &Before, &After))
				{
					T.Parts.Add(En);
					break;
				}
				T.Parts.Add(Before);
				En = After;
			}
			for (const FString& P : T.Parts)
			{
				T.Fixed += P.Len();
			}
			Templates.Add(T);
		}
		Templates.StableSort([](const FTemplate& A, const FTemplate& B) { return A.Fixed > B.Fixed; });      // the most exact one first
		if (GConfig)
		{
			GConfig->GetBool(Section, TEXT("bSlovak"), bSlovakNow, GGameUserSettingsIni);
		}
		UE_LOG(LogTemp, Display, TEXT("[Language] %d texts, %d templates, Slovak=%d"), Exact.Num(), Templates.Num(), bSlovakNow);
	}

	bool HasWords(const FString& S)
	{
		int32 Run = 0;
		for (const TCHAR C : S)
		{
			Run = FChar::IsAlpha(C) ? Run + 1 : 0;
			if (Run >= 2)
			{
				return true;
			}
		}
		return false;
	}

	bool Match(const FTemplate& T, const FString& K, TArray<FString>& Got)
	{
		Got.Reset();
		if (!T.Parts[0].IsEmpty() && !K.StartsWith(T.Parts[0], ESearchCase::CaseSensitive))      // an empty piece never counts as a match
		{
			return false;
		}
		int32 At = T.Parts[0].Len();
		for (int32 i = 1; i < T.Parts.Num(); ++i)
		{
			const FString& P = T.Parts[i];
			int32 End;
			if (i == T.Parts.Num() - 1)
			{
				End = K.Len() - P.Len();
				if (!P.IsEmpty() && !K.EndsWith(P, ESearchCase::CaseSensitive))
				{
					return false;
				}
			}
			else
			{
				End = K.Find(P, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1);
			}
			if (End <= At)
			{
				return false;
			}
			const FString G = K.Mid(At, End - At);
			// a room with its storey ("FLAT 1.1 LIVING - F2") is two texts, unless the template itself joins them
			const bool bJoins = T.Parts.ContainsByPredicate([](const FString& Piece) { return Piece.Contains(TEXT(" - ")); });
			if (G.Contains(TEXT("\n")) || G.Contains(TEXT(". ")) || (!bJoins && G.Contains(TEXT(" - "))))
			{
				return false;
			}
			Got.Add(G);
			At = End + P.Len();
		}
		return true;
	}

	bool Find(const FString& K, FString& Out, int32 Depth = 0)
	{
		if (!Place.IsEmpty())
		{
			if (const FString* F = Exact.Find(Place + TEXT("|") + K))
			{
				Out = *F;
				return true;
			}
		}
		if (const FString* F = Exact.Find(K))
		{
			Out = *F;
			return true;
		}
		if (Depth > 3 || !HasWords(K))
		{
			Out = K;
			return false;
		}
		TArray<FString> Got;
		for (const FTemplate& T : Templates)
		{
			if (Match(T, K, Got))
			{
				Out = T.Out;
				for (int32 i = 0; i < Got.Num(); ++i)
				{
					FString Part;
					Find(Got[i], Part, Depth + 1);
					Out.ReplaceInline(*FString::Printf(TEXT("{%d}"), i), *Part);
				}
				return true;
			}
		}
		// a known text with a time or a number behind it
		int32 Gap;
		if (K.FindLastChar(' ', Gap) && !HasWords(K.Mid(Gap + 1)))
		{
			if (const FString* F = Exact.Find(K.Left(Gap)))
			{
				Out = *F + TEXT("  ") + K.Mid(Gap + 1);
				return true;
			}
		}
		// several lines or sentences put together
		for (const TCHAR* Cut : {TEXT("\n"), TEXT(". "), TEXT(" - ")})
		{
			TArray<FString> Bits;
			K.ParseIntoArray(Bits, Cut, false);
			if (Bits.Num() < 2)
			{
				continue;
			}
			bool bAny = false, bAll = true;
			const bool bSentence = Cut[0] == '.';
			TArray<FString> Done;
			for (int32 i = 0; i < Bits.Num(); ++i)
			{
				FString Part;
				const FString Bit = bSentence && i + 1 < Bits.Num() ? Bits[i] + TEXT(".") : Bits[i];
				const bool bOk = Find(Bit, Part, Depth + 1);
				bAny |= bOk;
				bAll &= bOk || !HasWords(Bit);
				Done.Add(Part);
			}
			if (bAny)
			{
				Out = FString::Join(Done, bSentence ? TEXT(" ") : Cut[0] == '\n' ? TEXT("\n") : TEXT("  \x2022  "));
				if (!bAll)
				{
					Missing.Add(K);
				}
				return true;
			}
		}
		Out = K;
		return false;
	}

	UFont* SignFont()
	{
		static TWeakObjectPtr<UFont> Font;
		if (!Font.IsValid())
		{
			Font = LoadObject<UFont>(nullptr, TEXT("/Game/Core/Language/F_Signs.F_Signs"));
		}
		return Font.Get();
	}
}

FString UCrisisLanguage::Translate(const FString& English)
{
	if (!bLoaded)
	{
		Load();
	}
	if (!bSlovakNow || !HasWords(English))
	{
		return English;
	}
	const FString CacheKey = Place + English;
	if (const FString* F = Cache.Find(CacheKey); F)
	{
		return *F;
	}
	FString Out;
	if (!Find(Key(English), Out))
	{
		Out = English;
		if (Missing.Num() < 500)
		{
			Missing.Add(English);
		}
	}
	if (Cache.Num() > 3000)
	{
		Cache.Reset();
	}
	Cache.Add(CacheKey, Out);
	return Out;
}

bool UCrisisLanguage::IsSlovak()
{
	if (!bLoaded)
	{
		Load();
	}
	return bSlovakNow;
}

void UCrisisLanguage::SetSlovak(bool bSlovak)
{
	if (IsSlovak() == bSlovak)
	{
		return;
	}
	bSlovakNow = bSlovak;
	++Version;
	if (GConfig)
	{
		GConfig->SetBool(Section, TEXT("bSlovak"), bSlovak, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

void UCrisisLanguage::ToggleLanguage()
{
	SetSlovak(!IsSlovak());
}

TArray<FString> UCrisisLanguage::GetMissing()
{
	return Missing.Array();
}

int32 UCrisisLanguage::Reload()
{
	Load();
	return Exact.Num() + Templates.Num();
}

void UCrisisLanguage::Write(UTextRenderComponent* Where, const FString& English)
{
	if (!Where)
	{
		return;
	}
	if (UFont* F = SignFont(); F && Where->Font != F)
	{
		Where->SetFont(F);
	}
	Where->SetText(FText::FromString(Translate(English).Replace(TEXT("\n\n"), TEXT("\n \n"))));      // an empty line would be as high as the whole font page
}

FString UCrisisLanguage::Source(const UTextBlock* Text) const
{
	const FShown* S = Text ? Shown.Find(TWeakObjectPtr<UObject>(const_cast<UTextBlock*>(Text))) : nullptr;
	return S && Text->GetText().IdenticalTo(S->Now) ? S->English : Text ? Text->GetText().ToString() : FString();
}

void UCrisisLanguage::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Load();
	Handle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UCrisisLanguage::OnTick);
}

void UCrisisLanguage::Deinitialize()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(Handle);
	Super::Deinitialize();
}

void UCrisisLanguage::OnTick(UWorld* World, ELevelTick Type, float Dt)
{
	if (!World || World->GetGameInstance() != GetGameInstance())
	{
		return;
	}
	Place = World->GetName().Contains(TEXT("Debrief")) ? TEXT("debrief") : TEXT("");
	Clean += Dt;
	if (Clean > 5.f)
	{
		Clean = 0.f;
		for (auto It = Shown.CreateIterator(); It; ++It)
		{
			if (!It->Key.IsValid())
			{
				It.RemoveCurrent();
			}
		}
	}
	for (TObjectIterator<UTextBlock> It(RF_ClassDefaultObject | RF_ArchetypeObject); It; ++It)
	{
		if (It->GetWorld() != World)
		{
			continue;
		}
		const FText Text = It->GetText();
		FShown& S = Shown.FindOrAdd(*It);
		if (S.Version == Version && Text.IdenticalTo(S.Now))
		{
			if (S.Wait > 0 && It->IsVisible())
			{
				// Slovak words are longer: after the layout has settled, shrink what sticks out
				const float K = FitScale(*It);
				if (K > 0.f && --S.Wait == 0 && K < 1.f)
				{
					FSlateFontInfo F = It->GetFont();
					S.FontSize = F.Size;
					F.Size *= K;
					It->SetFont(F);
				}
			}
			continue;
		}
		if (S.FontSize > 0.f)
		{
			FSlateFontInfo F = It->GetFont();
			F.Size = S.FontSize;
			It->SetFont(F);
			S.FontSize = 0.f;
		}
		S.Wait = 0;
		if (S.Version < 0 || !Text.IdenticalTo(S.Now))
		{
			S.English = Text.ToString();
			S.Now = Text;
		}
		S.Version = Version;
		const FString Want = Translate(S.English);
		if (Want != Text.ToString())
		{
			S.Now = FText::FromString(Want);
			It->SetText(S.Now);
			S.Wait = It->GetAutoWrapText() ? 0 : 4;
		}
	}
	for (TObjectIterator<UTextRenderComponent> It(RF_ClassDefaultObject | RF_ArchetypeObject); It; ++It)
	{
		if (It->GetWorld() != World)
		{
			continue;
		}
		FShown& S = Shown.FindOrAdd(*It);
		if (S.Version == Version && It->Text.IdenticalTo(S.Now))
		{
			continue;
		}
		if (S.Version < 0 || !It->Text.IdenticalTo(S.Now))
		{
			S.English = It->Text.ToString();
			S.Now = It->Text;
			S.Width = It->GetTextLocalSize().Y;
		}
		S.Version = Version;
		if (S.FontSize > 0.f)
		{
			It->SetWorldSize(S.FontSize);
			S.FontSize = 0.f;
		}
		if (UFont* F = SignFont(); F && It->Font != F)
		{
			It->SetFont(F);
		}
		const FString Want = Translate(S.English);
		if (Want != It->Text.ToString())
		{
			S.Now = FText::FromString(Want);
			It->SetText(S.Now);
			// a sign keeps the width that its board was made for
			const float Wide = It->GetTextLocalSize().Y;
			if (S.Width > 1.f && Wide > S.Width)
			{
				S.FontSize = It->WorldSize;
				It->SetWorldSize(S.FontSize * S.Width / Wide);
			}
		}
	}
}
