#include "PurrModule.h"

#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY(LogPurr);
TFunction<void(const FString& Text, const FString& File, int32 Line)> FPurrModule::SayAt;
IMPLEMENT_MODULE(FPurrModule, Purr)

const purr_unreal_api* FPurrModule::Native(FString& OutWhy)
{
	static const purr_unreal_api* Api = nullptr;
	if (Api)
	{
		return Api;
	}
#if PLATFORM_WINDOWS
	const TCHAR* Place = TEXT("Native/Win64/purr_unreal.dll");
#elif PLATFORM_MAC
	const TCHAR* Place = TEXT("Native/Mac/libpurr_unreal.dylib");
#else
	const TCHAR* Place = TEXT("Native/Linux/libpurr_unreal.so");
#endif
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Purr"));
	const FString Path = Plugin ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / Place) : FString(Place);
	void* Library = FPlatformProcess::GetDllHandle(*Path);
	using FEntry = const purr_unreal_api* (*)();
	const FEntry Entry = Library ? reinterpret_cast<FEntry>(FPlatformProcess::GetDllExport(Library, TEXT("purr_unreal"))) : nullptr;
	const purr_unreal_api* Found = Entry ? Entry() : nullptr;
	if (!Found || Found->version != PURR_UNREAL_VERSION)
	{
		OutWhy = FString::Printf(TEXT("%s is missing or from another version of the plugin. Install the Cheetah plugin again."), *Path);
		return nullptr;
	}
	Api = Found;
	return Api;
}
