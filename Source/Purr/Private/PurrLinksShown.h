#pragma once

#include "CoreMinimal.h"
#include "PurrMatch.h"
#include "purr_unreal.h"

class UNavLinkCustomComponent;

/**
 * The smart links that the match has on entities (PurrEditor's PurrLinks.h), on this machine's Nav Link Proxies and components: what
 * simulated code switched of one is what that says here too, IsSmartLinkEnabled and HasMovingAgents with it. Nothing here hears of an agent.
 */
class FPurrLinksShown
{
public:
	/** What a build of the match has of them. */
	void Learn(const purr_unreal_api& Api, purr_unreal_match* Match);
	/** This frame's. ActorOf: the Actor that shows an entity, and AreaOf the class of an area by the match's number. */
	void Show(const purr_unreal_api& Api, purr_unreal_match* Match, TFunctionRef<AActor*(const FPurrEntity&)> ActorOf, TFunctionRef<UClass*(int32)> AreaOf);

private:
	struct FShown
	{
		TWeakObjectPtr<UNavLinkCustomComponent> Component; // None until its Actor's Blueprint has made it
		TSet<TWeakObjectPtr<UObject>> Goes;                // The Purr Path Followings on it, as it was told
		bool bThere = false;
	};
	TMap<FPurrEntity, FShown> Links;
	uint32 Type = PURR_UNREAL_NONE, Walker = PURR_UNREAL_NONE;
	purr_unreal_field Which = {}, Enabled = {}, EnabledArea = {}, DisabledArea = {}, Left = {}, Right = {}, Direction = {}, Agents = {};
	uint32 StatusAt = 0, AnyAt = 0, LinkAt = 0; // Of a walker's
};
