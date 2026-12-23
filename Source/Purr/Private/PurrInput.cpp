#include "PurrInput.h"

#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "Misc/FileHelper.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "SceneView.h"
#include "Simulated.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#if PLATFORM_WINDOWS
#include "Null/NullPlatformApplicationMisc.h"
#include "Windows/WindowsApplication.h"
#endif

// Slate gives no one but the focused widget a character, and Unreal's game viewport keeps it to itself (InputChar):
// Windows' own messages are heard instead, as Windows sends them, beside Slate
#if PLATFORM_WINDOWS
class FPurrInput::FTyping : public IWindowsMessageHandler
{
public:
	TArray<uint32> Chars;
	uint32 High = 0; // The first half of a character past U+FFFF, waiting for its second

	virtual ~FTyping() = default;
	virtual bool ProcessMessage(HWND Window, uint32 Message, WPARAM Unit, LPARAM Flags, int32& OutResult) override
	{
		if (Message != WM_CHAR) return false;
		uint32 Char = uint32(Unit);
		if (Char >= 0xD800 && Char < 0xDC00)
		{
			High = Char;
			return false;
		}
		if (Char >= 0xDC00 && Char < 0xE000)
		{
			Char = High ? 0x10000 + ((High - 0xD800) << 10) + (Char - 0xDC00) : 0;
		}
		High = 0;
		// Enter, Backspace and the like are keys; a paste past a few frames' worth is cut
		if (Char >= 32 && Char != 127 && Chars.Num() < 256) Chars.Add(Char);
		return false; // Slate hears it too
	}
};
#else
class FPurrInput::FTyping // Not built for other systems: no character is heard
{
public:
	TArray<uint32> Chars;
};
#endif

#if PLATFORM_WINDOWS
// Windows' application, where it is one: with no window (-RenderOffScreen) Unreal runs a null one, which hears nothing
static FWindowsApplication* WindowsApp()
{
	if (!FSlateApplication::IsInitialized() || FNullPlatformApplicationMisc::IsUsingNullApplication()) return nullptr;
	return static_cast<FWindowsApplication*>(FSlateApplication::Get().GetPlatformApplication().Get());
}
#endif

FPurrInput::FPurrInput(const FString& InFolder) : Folder(InFolder), Typing(MakeUnique<FTyping>())
{
#if PLATFORM_WINDOWS
	if (FWindowsApplication* App = WindowsApp()) App->AddMessageHandler(*Typing);
#endif
}

FPurrInput::~FPurrInput()
{
#if PLATFORM_WINDOWS
	if (FWindowsApplication* App = WindowsApp()) App->RemoveMessageHandler(*Typing);
#endif
}

// What was typed while the game's viewport had the keyboard, as many as a frame takes: the rest wait for the next
void FPurrInput::ReadTyped(const APlayerController* Player, purr_unreal_input& Out)
{
	const ULocalPlayer* Local = Player ? Player->GetLocalPlayer() : nullptr;
	const TSharedPtr<SViewport> Viewport = Local && Local->ViewportClient ? Local->ViewportClient->GetGameViewportWidget() : nullptr;
	const bool bFocused = Viewport && FSlateApplication::IsInitialized() &&
		FSlateApplication::Get().GetKeyboardFocusedWidget() == Viewport;
	if (!bFocused)
	{
		Typing->Chars.Reset();
		return;
	}
	const int32 Count = FMath::Min<int32>(Typing->Chars.Num(), UE_ARRAY_COUNT(Out.text));
	for (int32 i = 0; i < Count; i++)
	{
		Out.text[i] = Typing->Chars[i];
	}
	Out.text_count = uint32(Count);
	Typing->Chars.RemoveAt(0, Count, EAllowShrinking::No);
}

namespace
{
	struct FNamedKey
	{
		FKey Key;
		const ANSICHAR* Name; // purr/devices.h's
	};

	const TArray<FNamedKey>& Keys()
	{
		static const TArray<FNamedKey> Table = {
			{ EKeys::A, "a" }, { EKeys::B, "b" }, { EKeys::C, "c" }, { EKeys::D, "d" }, { EKeys::E, "e" }, { EKeys::F, "f" },
			{ EKeys::G, "g" }, { EKeys::H, "h" }, { EKeys::I, "i" }, { EKeys::J, "j" }, { EKeys::K, "k" }, { EKeys::L, "l" },
			{ EKeys::M, "m" }, { EKeys::N, "n" }, { EKeys::O, "o" }, { EKeys::P, "p" }, { EKeys::Q, "q" }, { EKeys::R, "r" },
			{ EKeys::S, "s" }, { EKeys::T, "t" }, { EKeys::U, "u" }, { EKeys::V, "v" }, { EKeys::W, "w" }, { EKeys::X, "x" },
			{ EKeys::Y, "y" }, { EKeys::Z, "z" },
			{ EKeys::Zero, "digit0" }, { EKeys::One, "digit1" }, { EKeys::Two, "digit2" }, { EKeys::Three, "digit3" },
			{ EKeys::Four, "digit4" }, { EKeys::Five, "digit5" }, { EKeys::Six, "digit6" }, { EKeys::Seven, "digit7" },
			{ EKeys::Eight, "digit8" }, { EKeys::Nine, "digit9" },
			{ EKeys::SpaceBar, "space" }, { EKeys::Enter, "enter" }, { EKeys::Escape, "escape" }, { EKeys::Tab, "tab" },
			{ EKeys::BackSpace, "backspace" }, { EKeys::Insert, "insert" }, { EKeys::Delete, "delete" }, { EKeys::Home, "home" },
			{ EKeys::End, "end" }, { EKeys::PageUp, "pageUp" }, { EKeys::PageDown, "pageDown" },
			{ EKeys::Up, "upArrow" }, { EKeys::Down, "downArrow" }, { EKeys::Left, "leftArrow" }, { EKeys::Right, "rightArrow" },
			{ EKeys::LeftShift, "leftShift" }, { EKeys::RightShift, "rightShift" }, { EKeys::LeftControl, "leftCtrl" },
			{ EKeys::RightControl, "rightCtrl" }, { EKeys::LeftAlt, "leftAlt" }, { EKeys::RightAlt, "rightAlt" },
			{ EKeys::CapsLock, "capsLock" },
			{ EKeys::F1, "f1" }, { EKeys::F2, "f2" }, { EKeys::F3, "f3" }, { EKeys::F4, "f4" }, { EKeys::F5, "f5" }, { EKeys::F6, "f6" },
			{ EKeys::F7, "f7" }, { EKeys::F8, "f8" }, { EKeys::F9, "f9" }, { EKeys::F10, "f10" }, { EKeys::F11, "f11" },
			{ EKeys::F12, "f12" },
			{ EKeys::Hyphen, "minus" }, { EKeys::Equals, "equals" }, { EKeys::LeftBracket, "leftBracket" },
			{ EKeys::RightBracket, "rightBracket" }, { EKeys::Backslash, "backslash" }, { EKeys::Semicolon, "semicolon" },
			{ EKeys::Apostrophe, "quote" }, { EKeys::Comma, "comma" }, { EKeys::Period, "period" }, { EKeys::Slash, "slash" },
			{ EKeys::Tilde, "backquote" },
			{ EKeys::NumPadZero, "numpad0" }, { EKeys::NumPadOne, "numpad1" }, { EKeys::NumPadTwo, "numpad2" },
			{ EKeys::NumPadThree, "numpad3" }, { EKeys::NumPadFour, "numpad4" }, { EKeys::NumPadFive, "numpad5" },
			{ EKeys::NumPadSix, "numpad6" }, { EKeys::NumPadSeven, "numpad7" }, { EKeys::NumPadEight, "numpad8" },
			{ EKeys::NumPadNine, "numpad9" }, { EKeys::Add, "numpadPlus" }, { EKeys::Subtract, "numpadMinus" },
			{ EKeys::Multiply, "numpadMultiply" }, { EKeys::Divide, "numpadDivide" }, { EKeys::Decimal, "numpadPeriod" },
		};
		return Table;
	}
}

void FPurrInput::Read(const purr_unreal_api& Api, const APlayerController* Player, purr_unreal_input& Out)
{
	FMemory::Memzero(Out);
	const UPlayerInput* Input = Player ? Player->PlayerInput.Get() : nullptr;
	if (!Input)
	{
		FMemory::Memzero(bTouching);
		Typing->Chars.Reset();
		return;
	}
	ReadTyped(Player, Out);
	// Pressed and let go within the frame counts as held for it, so no tap is lost
	auto Held = [Input](const FKey& Key) { return Input->IsPressed(Key) || Input->WasJustPressed(Key); };

	static TArray<int32> Bits;
	if (Bits.IsEmpty())
	{
		for (const FNamedKey& Key : Keys())
		{
			Bits.Add(Api.key(Key.Name));
			ensureMsgf(Bits.Last() >= 0, TEXT("purr has no key named %hs"), Key.Name);
		}
	}
	for (int32 i = 0; i < Bits.Num(); i++)
	{
		if (Bits[i] >= 0 && Held(Keys()[i].Key))
		{
			Out.keys[Bits[i] / 8] |= uint8(1u << Bits[i] % 8);
		}
	}

	const FKey Buttons[] = { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton, EKeys::ThumbMouseButton,
		EKeys::ThumbMouseButton2 };
	for (int32 i = 0; i < UE_ARRAY_COUNT(Buttons); i++)
	{
		Out.mouse_buttons |= Held(Buttons[i]) ? 1u << i : 0u;
	}
	Player->GetMousePosition(Out.mouse_x, Out.mouse_y);
	Out.wheel_y = Input->GetRawKeyValue(EKeys::MouseWheelAxis);
	Out.moved_x = Input->GetRawKeyValue(EKeys::MouseX);
	Out.moved_y = -Input->GetRawKeyValue(EKeys::MouseY); // Unreal's is up
	const ULocalPlayer* Local = Player->GetLocalPlayer();
	const FViewport* Viewport = Local && Local->ViewportClient ? Local->ViewportClient->Viewport : nullptr;
	Out.mouse_locked = Viewport && Viewport->HasMouseCapture() && !Player->ShouldShowMouseCursor();

	const FKey Pad[] = { EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left,
		EKeys::Gamepad_FaceButton_Top, EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder, EKeys::Gamepad_LeftThumbstick,
		EKeys::Gamepad_RightThumbstick, EKeys::Gamepad_Special_Right, EKeys::Gamepad_Special_Left, EKeys::Gamepad_DPad_Up,
		EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right };
	for (int32 i = 0; i < UE_ARRAY_COUNT(Pad); i++)
	{
		Out.gamepad_buttons |= Held(Pad[i]) ? 1u << i : 0u;
	}
	Out.left_x = Input->GetRawKeyValue(EKeys::Gamepad_LeftX);
	Out.left_y = Input->GetRawKeyValue(EKeys::Gamepad_LeftY);
	Out.right_x = Input->GetRawKeyValue(EKeys::Gamepad_RightX);
	Out.right_y = Input->GetRawKeyValue(EKeys::Gamepad_RightY);
	Out.left_trigger = Input->GetRawKeyValue(EKeys::Gamepad_LeftTriggerAxis);
	Out.right_trigger = Input->GetRawKeyValue(EKeys::Gamepad_RightTriggerAxis);
	Out.gamepad = Out.gamepad_buttons || Out.left_x || Out.left_y || Out.right_x || Out.right_y || Out.left_trigger ||
		Out.right_trigger || (FSlateApplication::IsInitialized() && FSlateApplication::Get().IsGamepadAttached());

	Out.touchscreen = FPlatformMisc::SupportsTouchInput();
	const TArrayView<const UE::FTouchState> Touches = Input->GetTouchStates();
	for (int32 i = 0; i < FMath::Min<int32>(PURR_UNREAL_TOUCHES, Touches.Num()); i++)
	{
		const FVector2f At = Touches[i].ViewportRelativeLocation;
		const bool bDown = Touches[i].Pressure > 0.0f, bJust = Input->WasJustPressed(EKeys::TouchKeys[i]);
		purr_unreal_touch& Touch = Out.touches[i];
		Touch.began = !bTouching[i] && (bDown || bJust);
		Touch.ended = !bDown && (bTouching[i] || bJust);
		Touch.moved = bTouching[i] && bDown && At != TouchedAt[i];
		Touch.x = At.X;
		Touch.y = At.Y;
		Out.touchscreen |= Touch.began;
		bTouching[i] = bDown;
		TouchedAt[i] = At;
	}
}

void FPurrInput::Renew(const purr_unreal_api& Api, const purr_unreal_match* Match)
{
	const uint64 Now = Api.build(Match);
	if (Now == Build)
	{
		return;
	}
	Build = Now;
	purr_unreal_field Field;
	CameraType = Api.type(Match, "PurrCameraNow");
	if (CameraType != PURR_UNREAL_NONE && (!Api.field(Match, CameraType, "camera", &Field) || Field.size != sizeof(FSentCamera) || Field.offset))
	{
		CameraType = PURR_UNREAL_NONE;
	}
	ScreenType = Api.type(Match, "UnrealScreen");
	const TPair<const char*, uint32*> Fields[] = { { "mouse", &Mouse }, { "pointing", &Pointing }, { "size", &Size }, { "control", &Control } };
	for (const auto& [Name, Place] : Fields)
	{
		*Place = ScreenType != PURR_UNREAL_NONE && Api.field(Match, ScreenType, Name, &Field) ? Field.offset : PURR_UNREAL_NONE;
	}
	for (int32 i = 0; i < PURR_UNREAL_TOUCHES; i++)
	{
		const auto At = [&](const ANSICHAR* Name) { return ScreenType != PURR_UNREAL_NONE && Api.field(Match, ScreenType, TCHAR_TO_ANSI(*FString::Printf(TEXT("%hs%d"), Name, i)), &Field) ? Field.offset : PURR_UNREAL_NONE; };
		Fingers[i].Held = At("touch");
		Fingers[i].At = At("touchAt");
	}
	Learn(Api, Match);
}

// An angle in degrees as a turn's 16777216ths, and the way from another one to it, the shorter
static int32 TurnOf(double Degrees)
{
	return int32(FMath::RoundToInt64(Degrees * (16777216.0 / 360.0)) & 0xFFFFFF);
}

static int32 WayTo(int32 From, int32 To)
{
	return int32((uint32(To) - uint32(From) + 8388608u) & 0xFFFFFF) - 8388608;
}

static int32 Whole(double Value)
{
	return int32(FMath::RoundToInt64(FMath::Clamp(Value, -2.0e9, 2.0e9)));
}

void FPurrInput::ReadScreen(const purr_unreal_api& Api, purr_unreal_match* Match, const APlayerController* Player, const FVector2D& Screen)
{
	Renew(Api, Match);
	const ULocalPlayer* Local = Player ? Player->GetLocalPlayer() : nullptr;
	FIntRect Seen(0, 0, int32(Screen.X), int32(Screen.Y)); // What the camera fills, without the bars beside it
	if (Player && CameraType != PURR_UNREAL_NONE)
	{
		const bool bOwn = Player->PlayerCameraManager && Player->PlayerCameraManager->GetCameraCacheTime() > 0;
		FMinimalViewInfo View = bOwn ? Player->PlayerCameraManager->GetCameraCacheView() : FMinimalViewInfo();
		if (!bOwn)
		{
			Player->GetPlayerViewPoint(View.Location, View.Rotation);
		}
		// Up and down as the screen shows it, whichever way Unreal fits the camera's own to it
		double Aspect = Screen.Y > 0 ? Screen.X / Screen.Y : 1;
		const bool bFlat = View.ProjectionMode == ECameraProjectionMode::Orthographic;
		double Up = bFlat ? View.OrthoWidth * 0.5 / Aspect : FMath::Tan(FMath::DegreesToRadians(View.FOV) * 0.5) / Aspect;
		FSceneViewProjectionData Projection;
		if (Local && Local->ViewportClient && Local->GetProjectionData(Local->ViewportClient->Viewport, Projection) && Projection.ProjectionMatrix.M[0][0] > 0 && Projection.ProjectionMatrix.M[1][1] > 0)
		{
			Up = 1 / Projection.ProjectionMatrix.M[1][1];
			Aspect = Projection.ProjectionMatrix.M[1][1] / Projection.ProjectionMatrix.M[0][0];
			Seen = Projection.GetConstrainedViewRect();
		}
		const double Degrees[] = { -View.Rotation.Pitch, View.Rotation.Yaw, -View.Rotation.Roll };
		for (int32 i = 0; i < 3; i++)
		{
			Camera.Position[i] = Whole(View.Location[i] * 100);
			Camera.Angles[i] = int32(uint32(Camera.Angles[i]) + uint32(WayTo(Camera.Angles[i], TurnOf(Degrees[i]))));
		}
		Camera.FieldOfView = bFlat ? Camera.FieldOfView : Whole(FMath::RadiansToDegrees(2 * FMath::Atan(Up)) * 100);
		Camera.Aspect = Whole(Aspect * 10000);
		Camera.Near = Whole((bFlat ? View.OrthoNearClipPlane : View.GetFinalPerspectiveNearClipPlane()) * 10);
		Camera.Far = Whole((bFlat ? View.OrthoFarClipPlane : 2.0e8) * 10); // One with perspective has none: as far as can be said
		Camera.Size = bFlat ? Whole(Up * 10) : Camera.Size;
		Camera.bOrthographic = bFlat;
		Api.local(Match, CameraType, 0, &Camera, sizeof Camera);
	}
	if (ScreenType == PURR_UNREAL_NONE)
	{
		return;
	}
	const auto Write = [&](uint32 Place, const auto& Value)
	{
		if (Place != PURR_UNREAL_NONE)
		{
			Api.local(Match, ScreenType, Place, &Value, sizeof Value);
		}
	};
	float X = 0, Y = 0;
	const uint8 bPointing = Player && Player->GetMousePosition(X, Y);
	Write(Pointing, bPointing);
	if (bPointing)
	{
		Write(Mouse, FIntPoint(FMath::TruncToInt32(X) - Seen.Min.X, FMath::TruncToInt32(Y) - Seen.Min.Y));
	}
	Write(Size, FIntPoint(Seen.Width(), Seen.Height()));
	const UPlayerInput* Input = Player ? Player->PlayerInput.Get() : nullptr;
	for (int32 i = 0; i < PURR_UNREAL_TOUCHES; i++)
	{
		FFinger& Finger = Fingers[i];
		if (Finger.Held == PURR_UNREAL_NONE)
		{
			continue;
		}
		const bool bDown = Input && Input->GetTouchStates()[i].Pressure > 0, bJust = Input && Input->WasJustPressed(EKeys::TouchKeys[i]);
		Finger.bHeld |= bDown || bJust;
		Write(Finger.Held, uint8(Finger.bHeld));
		if (bDown || bJust)
		{
			const FVector2f At = Input->GetTouchStates()[i].ViewportRelativeLocation;
			Write(Finger.At, FIntPoint(FMath::TruncToInt32(At.X) - Seen.Min.X, FMath::TruncToInt32(At.Y) - Seen.Min.Y));
		}
	}
	if (Player)
	{
		// From the camera's, which most often has the same: nothing is sent then
		const FRotator Turn = Player->GetControlRotation();
		int32 Off[] = { WayTo(Camera.Angles[0], TurnOf(-Turn.Pitch)), WayTo(Camera.Angles[1], TurnOf(Turn.Yaw)), WayTo(Camera.Angles[2], TurnOf(-Turn.Roll)) };
		for (int32& One : Off)
		{
			One = FMath::Abs(One) <= 1 ? 0 : One; // The camera's went through a rotation, which rounds it
		}
		Write(Control, Off);
	}
}

// `action	AHero	MoveAction	AHero_MoveAction` for a property, `asset	/Game/Input/IA_Move.IA_Move	Asset_IA_Move_1234` for one by its path
void FPurrInput::Learn(const purr_unreal_api& Api, const purr_unreal_match* Match)
{
	Actions.Reset();
	Type = Api.type(Match, "UnrealActions");
	TArray<FString> Lines;
	FFileHelper::LoadFileToStringArray(Lines, *(Folder / TEXT("game.fields")));
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		Line.ParseIntoArray(Words, TEXT("\t"));
		const bool bAsset = Words.Num() == 3 && Words[0] == TEXT("asset");
		if (Type == PURR_UNREAL_NONE || (!bAsset && !(Words.Num() == 4 && Words[0] == TEXT("action"))))
		{
			continue;
		}
		FAction Action;
		Action.Name = bAsset ? Words[1] : Words[1] + TEXT("::") + Words[2];
		purr_unreal_field Field;
		if (Api.field(Match, Type, TCHAR_TO_UTF8(*Words.Last()), &Field))
		{
			Action.Value = Field.offset;
		}
		if (Api.field(Match, Type, TCHAR_TO_UTF8(*(Words.Last() + TEXT("_held"))), &Field))
		{
			Action.Held = Field.offset;
		}
		if (bAsset)
		{
			Action.Asset.Reset(LoadObject<UInputAction>(nullptr, *Words[1]));
		}
		for (TObjectIterator<UClass> It; It && !bAsset; ++It)
		{
			if (!It->IsChildOf(ASimulatedActor::StaticClass()) || It->HasAnyClassFlags(CLASS_NewerVersionExists) || Purr::CodeName(**It) != Words[1])
			{
				continue;
			}
			for (TFieldIterator<FObjectProperty> Property(*It, EFieldIteratorFlags::ExcludeSuper); Property; ++Property)
			{
				if (Purr::CodeName(**Property) == Words[2] && Property->PropertyClass->IsChildOf(UInputAction::StaticClass()))
				{
					Action.Class = *It;
					Action.Property = *Property;
				}
			}
		}
		if (!Action.Asset && !Action.Property)
		{
			UE_LOG(LogPurr, Error, TEXT("Simulated code reads the Input Action %s, which isn't there. %s"), *Action.Name,
				bAsset ? TEXT("Choose another on the node that names it.") : TEXT("Build the project in your IDE, and press Play again."));
			continue;
		}
		Actions.Add(MoveTemp(Action));
	}
}

const UInputAction* FPurrInput::AssetOf(FAction& Action, UWorld* World)
{
	if (Action.Asset)
	{
		return Action.Asset.Get();
	}
	UClass* Class = Action.Class.Get();
	if (!Class)
	{
		return nullptr;
	}
	if (ASimulatedActor* Had = Action.Actor.Get(); !Had || !Had->IsOwner())
	{
		Action.Actor.Reset();
		for (TActorIterator<ASimulatedActor> It(World, Class); It && Search == 0; ++It)
		{
			if (It->IsOwner())
			{
				Action.Actor = *It;
				break;
			}
		}
	}
	const ASimulatedActor* Of = Action.Actor.Get();
	const UInputAction* Found = Cast<UInputAction>(Action.Property->GetObjectPropertyValue_InContainer(Of ? Of : Class->GetDefaultObject()));
	if (!Found && Of && !Action.bWarned)
	{
		Action.bWarned = true;
		UE_LOG(LogPurr, Warning, TEXT("%s is empty on %s, so simulated code reads it as never pressed. Choose its Input Action in the Details of %s."), *Action.Name, *Of->GetActorNameOrLabel(),
			*GetNameSafe(Of->GetClass()));
	}
	return Found;
}

void FPurrInput::ReadActions(const purr_unreal_api& Api, purr_unreal_match* Match, const APlayerController* Player, UWorld* World)
{
	Renew(Api, Match);
	if (Actions.IsEmpty() || !World)
	{
		return;
	}
	const UEnhancedPlayerInput* Input = Player ? Cast<UEnhancedPlayerInput>(Player->PlayerInput.Get()) : nullptr;
	if (Player && Player->PlayerInput && !Input && !bSaid)
	{
		bSaid = true;
		UE_LOG(LogPurr, Error, TEXT("Simulated code reads Input Actions, which need Enhanced Input: set Project Settings > Engine > Input > Default Player Input Class to EnhancedPlayerInput."));
	}
	for (FAction& Action : Actions)
	{
		const UInputAction* Asset = AssetOf(Action, World);
		const FInputActionInstance* Is = Input && Asset ? Input->FindActionInstanceData(Asset) : nullptr;
		const FVector3f Value = Is ? FVector3f(Is->GetValue().Get<FVector>()) : FVector3f::ZeroVector;
		Action.bHeld |= Is && Is->GetTriggerEvent() == ETriggerEvent::Triggered;
		const uint8 Held = Action.bHeld;
		if (Action.Value != PURR_UNREAL_NONE)
		{
			Api.local(Match, Type, Action.Value, &Value, sizeof Value);
		}
		if (Action.Held != PURR_UNREAL_NONE)
		{
			Api.local(Match, Type, Action.Held, &Held, sizeof Held);
		}
	}
	Search = Search ? Search - 1 : 15;
}

void FPurrInput::Sent(uint32 Tick)
{
	if (Tick != LastTick)
	{
		LastTick = Tick;
		for (FAction& Action : Actions)
		{
			Action.bHeld = false;
		}
		for (FFinger& Finger : Fingers)
		{
			Finger.bHeld = false;
		}
	}
}
