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
	void Read(const purr_unreal_api& Api, const APlayerController* Player, purr_unreal_input& Out);

	/** This machine's camera, and what simulated code asks of its screen, given to the match. Before each frame of it. */
	void ReadScreen(const purr_unreal_api& Api, purr_unreal_match* Match, const APlayerController* Player, const FVector2D& Screen);
	/** The player's Enhanced Input actions that simulated code reads, given to the match. Before each frame of it. */
	void ReadActions(const purr_unreal_api& Api, purr_unreal_match* Match, const APlayerController* Player, UWorld* World);
	/** After a frame, with the tick it came to. */
	void Sent(uint32 Tick);

private:
	FString Folder; // The build's
	struct FAction // One of the fields of the Purr's UnrealActions
	{
		TWeakObjectPtr<UClass> Class;             // Whose property holds it...
		const FObjectProperty* Property = nullptr;
		TWeakObjectPtr<ASimulatedActor> Actor;    // ...and the player's own Actor of it
		TStrongObjectPtr<const UInputAction> Asset; // Or an asset itself
		FString Name;
		uint32 Value = PURR_UNREAL_NONE, Held = PURR_UNREAL_NONE; // Where each goes
		bool bHeld = false;  // At any time since the last tick, so none is lost
		bool bWarned = false;
	};
	void Renew(const purr_unreal_api& Api, const purr_unreal_match* Match); // Another build has its fields elsewhere
	void Learn(const purr_unreal_api& Api, const purr_unreal_match* Match);
	const UInputAction* AssetOf(FAction& Action, UWorld* World);

	struct FSentCamera // The Purr's PurrCameraSent, which every input carries (notes/player-camera.md)
	{
		int32 Position[3] = {}; // In tenths of a millimeter
		int32 Angles[3] = {};   // Down, right and left, in 1/16777216 of a turn, unwrapped so a turn past 360 degrees is a small change
		int32 FieldOfView = 0;  // Up and down, in hundredths of a degree
		int32 Aspect = 0;       // In 1/10000
		int32 Near = 0, Far = 0, Size = 0; // In millimeters; half its height, where it has no perspective
		uint8 bOrthographic = 0, Pad[3] = {};
	};
	FSentCamera Camera; // The last there was
	uint32 CameraType = PURR_UNREAL_NONE;
	uint32 ScreenType = PURR_UNREAL_NONE, Mouse = PURR_UNREAL_NONE, Pointing = PURR_UNREAL_NONE, Size = PURR_UNREAL_NONE, Control = PURR_UNREAL_NONE; // UnrealScreen's fields
	struct FFinger
	{
		uint32 Held = PURR_UNREAL_NONE, At = PURR_UNREAL_NONE; // Where each goes in it
		bool bHeld = false; // At any time since the last tick, so no tap is lost
	};
	FFinger Fingers[PURR_UNREAL_TOUCHES];

	TArray<FAction> Actions;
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
