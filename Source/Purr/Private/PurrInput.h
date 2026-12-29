#pragma once

#include "CoreMinimal.h"
#include "purr_unreal.h"
#include "UObject/StrongObjectPtr.h"

class APlayerController;
class ASimulatedActor;
class UInputAction;

/** What a player's devices said this frame, for the match, read from the state Unreal keeps of them (UPlayerInput). */
class FPurrInput
{
public:
	explicit FPurrInput(const FString& InFolder);
	~FPurrInput();
	void Read(const APlayerController* Player, purr_unreal_input& Out);

	/** This machine's camera, and what simulated code asks of its screen, given to the match. Before each frame of it. */
	void ReadScreen(const purr_unreal_api& Api, purr_unreal_match* Match, const APlayerController* Player, const FVector2D& Screen);
	/** The player's Enhanced Input actions that simulated code reads, given to the match. Before each frame of it. */
	void ReadActions(const purr_unreal_api& Api, purr_unreal_match* Match, const APlayerController* Player, UWorld* World);
	/** After a frame, with the tick it came to. */
	void Sent(uint32 Tick);
	/** A frame of Unreal's that the match has no frame for, its last one still running: what was pressed and moved in it is the next one's. */
	void Miss(const APlayerController* Player, UWorld* World, bool bDevices);
	/** The match has everything held here, as its next frame begins on the simulation's own thread. */
	void Begun();

private:
	FString Folder; // The build's
	struct FAction // One of the fields of the Purr's UnrealActions
	{
		TWeakObjectPtr<UClass> Class;             // Whose property holds it...
		const FObjectProperty* Property = nullptr;
		TWeakObjectPtr<ASimulatedActor> Actor;    // ...and the player's own Actor of it
		TStrongObjectPtr<const UInputAction> Asset; // Or an asset itself
		FString Name;
		uint32 Value = PURR_UNREAL_NONE, Moved = PURR_UNREAL_NONE, Held = PURR_UNREAL_NONE; // Where each goes
		bool bHeld = false;  // At any time since the last tick, so none is lost
		bool bLater = false; // ...since the frame on its way began (Miss)
		FVector3f Missed = FVector3f::ZeroVector; // How far it moved meanwhile
		bool bWarned = false;
	};
	void Renew(const purr_unreal_api& Api, purr_unreal_match* Match); // Another build has its fields elsewhere
	void Learn(const purr_unreal_api& Api, purr_unreal_match* Match);
	const UInputAction* AssetOf(FAction& Action, UWorld* World);

	bool bCamera = false; // Whether the match's inputs carry this machine's camera
	uint32 ScreenType = PURR_UNREAL_NONE, Mouse = PURR_UNREAL_NONE, Pointing = PURR_UNREAL_NONE, Size = PURR_UNREAL_NONE, Control = PURR_UNREAL_NONE; // UnrealScreen's fields
	struct FFinger
	{
		uint32 Held = PURR_UNREAL_NONE, At = PURR_UNREAL_NONE; // Where each goes in it
		bool bHeld = false; // At any time since the last tick, so no tap is lost
		bool bLater = false; // As FAction's
	};
	FFinger Fingers[PURR_UNREAL_TOUCHES];

	TArray<FAction> Actions;
	TOptional<purr_unreal_input> Missed;
	void ReadDevices(const APlayerController* Player, purr_unreal_input& Out);
	uint64 Build = 0;
	uint32 Type = PURR_UNREAL_NONE, LastTick = 0;
	int32 Search = 0; // Frames until the player's Actors are looked for again
	bool bSaid = false;
	bool bTouching[PURR_UNREAL_TOUCHES] = {}; // As of the last frame, by finger
	FVector2f TouchedAt[PURR_UNREAL_TOUCHES];

	/** The characters typed since the last frame, as the keyboard's layout makes them: heard from the system's messages. */
	class FTyping;
	TUniquePtr<FTyping> Typing;
	void ReadTyped(const APlayerController* Player, purr_unreal_input& Out);
};
