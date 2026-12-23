#pragma once

#include "CoreMinimal.h"
#include "Misc/OutputDevice.h"

class IMessageLogListing;
class UEdGraphNode;
struct FPurrPlace;

/**
 * Window > Message Log > PurrNet Cheetah: the plugin's errors and warnings that the Output Log has, each with a link to the C++
 * at its line or the Blueprint at its node (notes/unreal/play.md).
 */
class FPurrMessages : public FOutputDevice
{
public:
	void Begin();
	void End();
	static TSharedPtr<IMessageLogListing> Page(); // None in a commandlet

	/** Takes away what's there of an earlier build. */
	static void Clear();
	/** Shows it, where it has an error: nothing plays. */
	static void Open();
	/** Says that there's something in it, with a link: a match plays on. */
	static void Notify(const FText& What);
	/** Adds what could be better at a place, with a link to it. Not in the Output Log, and nothing opens. */
	static void Hint(const FPurrPlace& Place, const FString& Says);

	/** What's logged while it is one is of this node. */
	static const UEdGraphNode* Of;

protected:
	virtual void Serialize(const TCHAR* Text, ELogVerbosity::Type Verbosity, const FName& Category) override;
};
