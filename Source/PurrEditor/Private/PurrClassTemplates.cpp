#include "PurrClassTemplates.h"

#include "Interfaces/IPluginManager.h"
#include "Simulated.h"

FString UPurrClassTemplate::GetDirectory() const
{
	const TSharedPtr<IPlugin> Purr = IPluginManager::Get().FindPlugin(TEXT("Purr"));
	return Purr ? Purr->GetBaseDir() / TEXT("Templates") : Super::GetDirectory();
}

UPurrActorTemplate::UPurrActorTemplate()
{
	SetGeneratedBaseClass(ASimulatedActor::StaticClass());
}

UPurrComponentTemplate::UPurrComponentTemplate()
{
	SetGeneratedBaseClass(USimulatedComponent::StaticClass());
}
