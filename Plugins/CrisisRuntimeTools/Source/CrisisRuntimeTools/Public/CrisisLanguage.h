#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CrisisLanguage.generated.h"

class UFont;
class UTextBlock;
class UTextRenderComponent;

/**
 * Shows the game in Slovak or English. All texts of the project are written in English; the dictionary
 * Content/Core/Language/sk.txt turns them into Slovak when they reach the screen (widgets, signs, notices, speech).
 * Data, exports and event names stay in English.
 */
UCLASS()
class CRISISRUNTIMETOOLS_API UCrisisLanguage : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The text in the chosen language; unknown texts are returned as they are. */
	UFUNCTION(BlueprintPure, Category = "Language") static FString Translate(const FString& English);
	UFUNCTION(BlueprintPure, Category = "Language") static bool IsSlovak();
	UFUNCTION(BlueprintCallable, Category = "Language") static void SetSlovak(bool bSlovak);
	UFUNCTION(BlueprintCallable, Category = "Language") static void ToggleLanguage();
	/** Texts that were shown without a translation since the start (for checking the dictionary). */
	UFUNCTION(BlueprintPure, Category = "Language") static TArray<FString> GetMissing();
	/** Reads the dictionary again. */
	UFUNCTION(BlueprintCallable, Category = "Language") static int32 Reload();

	/** Writes a text into the world: translated and in a font that has Slovak letters. */
	static void Write(UTextRenderComponent* Where, const FString& English);
	/** The English text behind a widget, whatever language it shows. */
	FString Source(const UTextBlock* Text) const;

private:
	struct FShown
	{
		FString English;
		FText Now;
		int32 Version = -1;
		float FontSize = 0.f;      // the original size when the text had to be shrunk
		float Width = 0.f;         // of the English sign
		int32 Wait = 0;            // frames until the check whether it fits
	};

	void OnTick(UWorld* World, ELevelTick Type, float Dt);

	TMap<TWeakObjectPtr<UObject>, FShown> Shown;
	FDelegateHandle Handle;
	float Clean = 0.f;
};
