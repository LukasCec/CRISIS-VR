#include "CrisisRuntimeToolsLibrary.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, CrisisRuntimeTools)

namespace
{
	constexpr int32 MaxExportChars = 32 * 1024 * 1024;

	FString SanitizeLeafName(const FString& In)
	{
		FString Leaf = FPaths::GetCleanFilename(In.Replace(TEXT("\\"), TEXT("/")));
		FString Out;
		for (const TCHAR C : Leaf)
		{
			if (FChar::IsAlnum(C) || C == TEXT('-') || C == TEXT('_') || C == TEXT('.'))
			{
				Out.AppendChar(C);
			}
			else
			{
				Out.AppendChar(TEXT('_'));
			}
		}
		while (Out.Contains(TEXT("..")))
		{
			Out = Out.Replace(TEXT(".."), TEXT("."));
		}
		if (Out.IsEmpty() || Out == TEXT("."))
		{
			Out = TEXT("crisis_export");
		}
		const FString Ext = FPaths::GetExtension(Out).ToLower();
		if (Ext != TEXT("json") && Ext != TEXT("csv") && Ext != TEXT("txt"))
		{
			Out += TEXT(".txt");
		}
		return Out;
	}
}

FString UCrisisRuntimeToolsLibrary::GetExportDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CrisisExports")));
}

bool UCrisisRuntimeToolsLibrary::SaveTextExport(const FString& FileName, const FString& Content, FString& OutFullPath)
{
	OutFullPath.Reset();
	if (Content.IsEmpty() || Content.Len() > MaxExportChars)
	{
		return false;
	}
	const FString Dir = GetExportDirectory();
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString Full = FPaths::Combine(Dir, SanitizeLeafName(FileName));
	if (!FFileHelper::SaveStringToFile(Content, *Full, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		return false;
	}
	OutFullPath = Full;
	return true;
}
