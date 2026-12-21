#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CrisisRuntimeToolsLibrary.generated.h"

/** Runtime helpers for CRISIS VR. Intentionally tiny: the only capability is saving an export text file into Saved/CrisisExports. */
UCLASS()
class CRISISRUNTIMETOOLS_API UCrisisRuntimeToolsLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Writes Content as UTF-8 text to <Project>/Saved/CrisisExports/<sanitized FileName>.
	 * Only the leaf file name is used (no directories, no "..") and the extension must be .json, .csv or .txt (otherwise .txt is appended).
	 * Returns false when the content is empty/too large or the file could not be written.
	 */
	UFUNCTION(BlueprintCallable, Category = "Crisis|Export")
	static bool SaveTextExport(const FString& FileName, const FString& Content, FString& OutFullPath);

	/** Absolute path of the export directory (Saved/CrisisExports). */
	UFUNCTION(BlueprintPure, Category = "Crisis|Export")
	static FString GetExportDirectory();
};
