#pragma once

#include "Brushes/SlateImageBrush.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Textures/SlateIcon.h"

/**
 * The plugin's icons: every Resources/Icons/<name>.svg, drawn from tools/icons. One named as a class is that class's
 * wherever the editor shows one, and its subclasses' and Blueprints' unless they have their own.
 */
class FPurrStyle
{
public:
	static void Begin()
	{
		Its = MakeUnique<FSlateStyleSet>("PurrStyle");
		const FString Folder = IPluginManager::Get().FindPlugin(TEXT("Purr"))->GetBaseDir() / TEXT("Resources/Icons");
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Folder / TEXT("*.svg")), true, false);
		for (const FString& File : Files)
		{
			const FString Name = FPaths::GetBaseFilename(File);
			Its->Set(*(TEXT("ClassIcon.") + Name), new FSlateVectorImageBrush(Folder / File, FVector2D(16)));
			Its->Set(*(TEXT("ClassThumbnail.") + Name), new FSlateVectorImageBrush(Folder / File, FVector2D(64)));
		}
		FSlateStyleRegistry::RegisterSlateStyle(*Its);
	}

	static void End()
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*Its);
		Its.Reset();
	}

	/** The icon of a tab or a menu's entry. */
	static FSlateIcon Icon(const TCHAR* Name)
	{
		return FSlateIcon("PurrStyle", *(FString(TEXT("ClassIcon.")) + Name));
	}

private:
	static inline TUniquePtr<FSlateStyleSet> Its;
};
