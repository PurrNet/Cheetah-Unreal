#pragma once

#include "Brushes/SlateImageBrush.h"
#include "Interfaces/IPluginManager.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"

/** PurrNet's logo. */
class FPurrNetStyle
{
public:
	static void Begin()
	{
		Its = MakeUnique<FSlateStyleSet>("PurrNetStyle");
		const FString File = IPluginManager::Get().FindPlugin(TEXT("PurrNet"))->GetBaseDir() / TEXT("Resources/Icon128.png");
		Its->Set("PurrNet.Logo", new FSlateImageBrush(File, FVector2D(28)));
		Its->Set("PurrNet.Logo.Small", new FSlateImageBrush(File, FVector2D(16)));
		FSlateStyleRegistry::RegisterSlateStyle(*Its);
	}

	static void End()
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*Its);
		Its.Reset();
	}

	static const FSlateBrush* Logo() { return Its ? Its->GetBrush("PurrNet.Logo") : nullptr; }

private:
	static inline TUniquePtr<FSlateStyleSet> Its;
};
