#include "PurrInput.h"

#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "Misc/EngineVersionComparison.h"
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

// A finger on the screen: where it is in the viewport, and how hard it presses
static TPair<FVector2f, float> TouchOf(const UPlayerInput& Input, int32 Finger)
{
#if UE_VERSION_OLDER_THAN(5, 8, 0)
	const FVector& Touch = Input.Touches[Finger];
	return { FVector2f(float(Touch.X), float(Touch.Y)), float(Touch.Z) };
#else
	const UE::FTouchState& Touch = Input.GetTouchStates()[Finger];
	return { Touch.ViewportRelativeLocation, Touch.Pressure };
#endif
}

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
	struct FKeyBit
	{
		int32 Bit; // purr/devices.h's place
		FKey Key;
	};

	const TArray<FKeyBit>& Keys()
	{
		static const TArray<FKeyBit> Table = {
			// <embed_api unrealKeys>
			{ 0, EKeys::A }, { 1, EKeys::B }, { 2, EKeys::C }, { 3, EKeys::D }, { 4, EKeys::E }, { 5, EKeys::F },
			{ 6, EKeys::G }, { 7, EKeys::H }, { 8, EKeys::I }, { 9, EKeys::J }, { 10, EKeys::K }, { 11, EKeys::L },
			{ 12, EKeys::M }, { 13, EKeys::N }, { 14, EKeys::O }, { 15, EKeys::P }, { 16, EKeys::Q }, { 17, EKeys::R },
			{ 18, EKeys::S }, { 19, EKeys::T }, { 20, EKeys::U }, { 21, EKeys::V }, { 22, EKeys::W }, { 23, EKeys::X },
			{ 24, EKeys::Y }, { 25, EKeys::Z }, { 26, EKeys::Zero }, { 27, EKeys::One }, { 28, EKeys::Two },
			{ 29, EKeys::Three }, { 30, EKeys::Four }, { 31, EKeys::Five }, { 32, EKeys::Six }, { 33, EKeys::Seven },
			{ 34, EKeys::Eight }, { 35, EKeys::Nine }, { 36, EKeys::SpaceBar }, { 37, EKeys::Enter }, { 38, EKeys::Escape },
			{ 39, EKeys::Tab }, { 40, EKeys::BackSpace }, { 41, EKeys::Insert }, { 42, EKeys::Delete }, { 43, EKeys::Home },
			{ 44, EKeys::End }, { 45, EKeys::PageUp }, { 46, EKeys::PageDown }, { 47, EKeys::Up }, { 48, EKeys::Down },
			{ 49, EKeys::Left }, { 50, EKeys::Right }, { 51, EKeys::LeftShift }, { 52, EKeys::RightShift },
			{ 53, EKeys::LeftControl }, { 54, EKeys::RightControl }, { 55, EKeys::LeftAlt }, { 56, EKeys::RightAlt },
			{ 57, EKeys::CapsLock }, { 58, EKeys::F1 }, { 59, EKeys::F2 }, { 60, EKeys::F3 }, { 61, EKeys::F4 },
			{ 62, EKeys::F5 }, { 63, EKeys::F6 }, { 64, EKeys::F7 }, { 65, EKeys::F8 }, { 66, EKeys::F9 },
			{ 67, EKeys::F10 }, { 68, EKeys::F11 }, { 69, EKeys::F12 }, { 70, EKeys::Hyphen }, { 71, EKeys::Equals },
			{ 72, EKeys::LeftBracket }, { 73, EKeys::RightBracket }, { 74, EKeys::Backslash }, { 75, EKeys::Semicolon },
			{ 76, EKeys::Apostrophe }, { 77, EKeys::Comma }, { 78, EKeys::Period }, { 79, EKeys::Slash },
			{ 80, EKeys::Tilde }, { 81, EKeys::NumPadZero }, { 82, EKeys::NumPadOne }, { 83, EKeys::NumPadTwo },
			{ 84, EKeys::NumPadThree }, { 85, EKeys::NumPadFour }, { 86, EKeys::NumPadFive }, { 87, EKeys::NumPadSix },
			{ 88, EKeys::NumPadSeven }, { 89, EKeys::NumPadEight }, { 90, EKeys::NumPadNine }, { 92, EKeys::Add },
			{ 93, EKeys::Subtract }, { 94, EKeys::Multiply }, { 95, EKeys::Divide }, { 96, EKeys::Decimal },
			// No numpadEnter: Unreal hears it as Enter, which is keyboard.enter
			// </embed_api>
		};
		return Table;
	}
}

void FPurrInput::Read(const APlayerController* Player, purr_unreal_input& Out)
{
	ReadDevices(Player, Out);
	if (!Missed)
	{
		return;
	}
	const purr_unreal_input Was = *Missed;
	Missed.Reset();
	for (int32 i = 0; i < UE_ARRAY_COUNT(Out.keys); i++)
	{
		Out.keys[i] |= Was.keys_pressed[i]; // Let go since: held for this frame all the same
		Out.keys_pressed[i] |= Was.keys_pressed[i];
	}
	Out.mouse_buttons |= Was.mouse_pressed;
	Out.mouse_pressed |= Was.mouse_pressed;
	Out.gamepad_buttons |= Was.gamepad_pressed;
	Out.gamepad_pressed |= Was.gamepad_pressed;
	Out.wheel_x += Was.wheel_x;
	Out.wheel_y += Was.wheel_y;
	Out.moved_x += Was.moved_x;
	Out.moved_y += Was.moved_y;
	for (int32 i = 0; i < PURR_UNREAL_TOUCHES; i++)
	{
		Out.touches[i].ended |= Was.touches[i].ended && !Out.touches[i].began;
		Out.touches[i].began |= Was.touches[i].began;
		Out.touches[i].moved |= Was.touches[i].moved;
	}
	uint32 Text[UE_ARRAY_COUNT(Out.text)];
	const uint32 Typed = FMath::Min(Out.text_count, uint32(UE_ARRAY_COUNT(Text)));
	FMemory::Memcpy(Text, Out.text);
	FMemory::Memcpy(Out.text, Was.text);
	Out.text_count = Was.text_count;
	for (uint32 i = 0; i < Typed && Out.text_count < UE_ARRAY_COUNT(Out.text); i++)
	{
		Out.text[Out.text_count++] = Text[i];
	}
}

void FPurrInput::ReadDevices(const APlayerController* Player, purr_unreal_input& Out)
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
	// Held at any time in the frame, and whether it went down in it: a tap has both, and a key let go and pressed again
	const auto Take = [Input]<typename Bits>(const FKey& Key, Bits& Held, Bits& Pressed, uint32 Bit)
	{
		const bool bPressed = Input->WasJustPressed(Key);
		if (bPressed || Input->IsPressed(Key)) Held = Bits(Held | (1u << Bit));
		if (bPressed) Pressed = Bits(Pressed | (1u << Bit));
	};
	for (const FKeyBit& One : Keys())
	{
		Take(One.Key, Out.keys[One.Bit / 8], Out.keys_pressed[One.Bit / 8], One.Bit % 8);
	}

	static const FKey Buttons[] = {
		// <embed_api unrealMouse>
		EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton, EKeys::ThumbMouseButton,
		EKeys::ThumbMouseButton2,
		// </embed_api>
	};
	for (int32 i = 0; i < UE_ARRAY_COUNT(Buttons); i++)
	{
		Take(Buttons[i], Out.mouse_buttons, Out.mouse_pressed, i);
	}
	Player->GetMousePosition(Out.mouse_x, Out.mouse_y);
	Out.wheel_y = Input->GetRawKeyValue(EKeys::MouseWheelAxis);
	Out.moved_x = Input->GetRawKeyValue(EKeys::MouseX);
	Out.moved_y = -Input->GetRawKeyValue(EKeys::MouseY); // Unreal's is up
	const ULocalPlayer* Local = Player->GetLocalPlayer();
	const FViewport* Viewport = Local && Local->ViewportClient ? Local->ViewportClient->Viewport : nullptr;
	Out.mouse_locked = Viewport && Viewport->HasMouseCapture() && !Player->ShouldShowMouseCursor();

	static const FKey Pad[] = {
		// <embed_api unrealPad>
		EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left,
		EKeys::Gamepad_FaceButton_Top, EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder,
		EKeys::Gamepad_LeftThumbstick, EKeys::Gamepad_RightThumbstick, EKeys::Gamepad_Special_Right,
		EKeys::Gamepad_Special_Left, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left,
		EKeys::Gamepad_DPad_Right,
		// </embed_api>
	};
	for (int32 i = 0; i < UE_ARRAY_COUNT(Pad); i++)
	{
		Take(Pad[i], Out.gamepad_buttons, Out.gamepad_pressed, i);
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
	for (int32 i = 0; i < FMath::Min<int32>(PURR_UNREAL_TOUCHES, EKeys::NUM_TOUCH_KEYS); i++)
	{
		const auto [At, Pressure] = TouchOf(*Input, i);
		const bool bDown = Pressure > 0.0f, bJust = Input->WasJustPressed(EKeys::TouchKeys[i]);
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

void FPurrInput::Renew(const purr_unreal_api& Api, purr_unreal_match* Match)
{
	const uint64 Now = Api.build(Match);
	if (Now == Build)
	{
		return;
	}
	Build = Now;
	purr_unreal_field Field;
	bCamera = Api.type(Match, "PurrCameraNow") != PURR_UNREAL_NONE;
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

void FPurrInput::ReadScreen(const purr_unreal_api& Api, purr_unreal_match* Match, const APlayerController* Player, const FVector2D& Screen)
{
	Renew(Api, Match);
	const ULocalPlayer* Local = Player ? Player->GetLocalPlayer() : nullptr;
	FIntRect Seen(0, 0, int32(Screen.X), int32(Screen.Y)); // What the camera fills, without the bars beside it
	FRotator Drawn = FRotator::ZeroRotator;
	if (Player && bCamera)
	{
		const bool bOwn = Player->PlayerCameraManager && Player->PlayerCameraManager->GetCameraCacheTime() > 0;
		FMinimalViewInfo View = bOwn ? Player->PlayerCameraManager->GetCameraCacheView() : FMinimalViewInfo();
		if (!bOwn)
		{
			Player->GetPlayerViewPoint(View.Location, View.Rotation);
		}
		Drawn = View.Rotation;
		// Up and down as the screen shows it, whichever way Unreal fits the camera's own to it
		double Aspect = Screen.Y > 0 ? Screen.X / Screen.Y : 1, Up = 0;
		const bool bFlat = View.ProjectionMode == ECameraProjectionMode::Orthographic;
		FSceneViewProjectionData Projection;
		if (Local && Local->ViewportClient && Local->GetProjectionData(Local->ViewportClient->Viewport, Projection) && Projection.ProjectionMatrix.M[0][0] > 0 && Projection.ProjectionMatrix.M[1][1] > 0)
		{
			Up = 1 / Projection.ProjectionMatrix.M[1][1];
			Aspect = Projection.ProjectionMatrix.M[1][1] / Projection.ProjectionMatrix.M[0][0];
			Seen = Projection.GetConstrainedViewRect();
		}
		// What it isn't drawn with now is the camera's own, as it would be drawn: the tangent of half its view, or half its height
		const double Wide = Up && !bFlat ? Up : FMath::Tan(FMath::DegreesToRadians(View.FOV) * 0.5) / Aspect;
		const double High = Up && bFlat ? Up : View.OrthoWidth * 0.5 / Aspect;
		constexpr double Metres = 0.01; // In a centimeter
		Api.player_camera(Match, View.Location.X * Metres, View.Location.Y * Metres, View.Location.Z * Metres, -Drawn.Pitch, Drawn.Yaw, -Drawn.Roll,
			float(FMath::RadiansToDegrees(2 * FMath::Atan(Wide))), float(Aspect),
			float((bFlat ? View.OrthoNearClipPlane : View.GetFinalPerspectiveNearClipPlane()) * Metres),
			float((bFlat ? View.OrthoFarClipPlane : 2.0e8) * Metres), // One with perspective has none: as far as can be said
			float(High * Metres), bFlat);
	}
	if (ScreenType == PURR_UNREAL_NONE)
	{
		return;
	}
	const auto Write = [&](uint32 Place, const auto& Value)
	{
		if (Place != PURR_UNREAL_NONE)
		{
			Api.local(Match, ScreenType, Place, 0, 0, &Value, sizeof Value);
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
		const bool bDown = Input && TouchOf(*Input, i).Value > 0, bJust = Input && Input->WasJustPressed(EKeys::TouchKeys[i]);
		Finger.bHeld |= bDown || bJust;
		Write(Finger.Held, uint8(Finger.bHeld));
		if (bDown || bJust)
		{
			const FVector2f At = TouchOf(*Input, i).Key;
			Write(Finger.At, FIntPoint(FMath::TruncToInt32(At.X) - Seen.Min.X, FMath::TruncToInt32(At.Y) - Seen.Min.Y));
		}
	}
	if (Player)
	{
		// From the camera's, which most often has the same: nothing is sent then. In 1/16777216 of a turn, as the camera's is
		const FRotator Turn = Player->GetControlRotation();
		const auto From = [](double Camera, double Aimed)
		{
			const int32 Way = int32(FMath::RoundToInt64(FRotator::NormalizeAxis(Aimed - Camera) * (16777216.0 / 360.0)));
			return FMath::Abs(Way) <= 1 ? 0 : Way; // The camera's went through a rotation, which rounds it
		};
		const double Level = FMath::Abs(FRotator::NormalizeAxis(Drawn.Roll)) < 0.001 ? 0 : Drawn.Roll; // As the platform sends the camera's
		const int32 Off[] = { From(-Drawn.Pitch, -Turn.Pitch), From(Drawn.Yaw, Turn.Yaw), From(-Level, -Turn.Roll) };
		Write(Control, Off);
	}
}

// `action	AHero	MoveAction	AHero_MoveAction` for a property, `asset	/Game/Input/IA_Move.IA_Move	Asset_IA_Move_1234` for one by its path
void FPurrInput::Learn(const purr_unreal_api& Api, purr_unreal_match* Match)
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
		if (Api.field(Match, Type, TCHAR_TO_UTF8(*(Words.Last() + TEXT("_moved"))), &Field))
		{
			Action.Moved = Field.offset;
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

#if UE_VERSION_OLDER_THAN(5, 8, 0)
// Only what's derived from it is given its mappings there
struct FMappingsOf : UEnhancedPlayerInput
{
	static const TArray<FEnhancedActionKeyMapping>& Get(const UEnhancedPlayerInput& Input)
	{
		return (Input.*&FMappingsOf::GetEnhancedActionMappings)();
	}
};
#endif

// Whether a mouse's movement or its wheel is what drives the action now: how far since the last frame, not where something is
static bool Moves(const UEnhancedPlayerInput& Input, const UInputAction* Action)
{
	const bool bX = Input.GetRawKeyValue(EKeys::MouseX) != 0, bY = Input.GetRawKeyValue(EKeys::MouseY) != 0, bWheel = Input.GetRawKeyValue(EKeys::MouseWheelAxis) != 0;
	if (!bX && !bY && !bWheel)
	{
		return false;
	}
#if UE_VERSION_OLDER_THAN(5, 8, 0)
	const TConstArrayView<FEnhancedActionKeyMapping> Mappings = FMappingsOf::Get(Input);
#else
	const TConstArrayView<FEnhancedActionKeyMapping> Mappings = Input.GetEnhancedActionMappingsView();
#endif
	for (const FEnhancedActionKeyMapping& One : Mappings)
	{
		if (One.Action == Action && ((bX && (One.Key == EKeys::MouseX || One.Key == EKeys::Mouse2D)) || (bY && (One.Key == EKeys::MouseY || One.Key == EKeys::Mouse2D)) || (bWheel && One.Key == EKeys::MouseWheelAxis)))
		{
			return true;
		}
	}
	return false;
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
		FVector3f Value = Is ? FVector3f(Is->GetValue().Get<FVector>()) : FVector3f::ZeroVector, Moved = FVector3f::ZeroVector;
		if (Action.Moved != PURR_UNREAL_NONE && !Value.IsZero() && Moves(*Input, Asset))
		{
			Swap(Value, Moved);
		}
		Moved += Action.Missed;
		Action.Missed = FVector3f::ZeroVector;
		if (!Moved.IsZero())
		{
			Api.local(Match, Type, Action.Moved, 0, 0, &Moved, sizeof Moved); // The match adds up the frames' for its next tick
		}
		Action.bHeld |= Is && Is->GetTriggerEvent() == ETriggerEvent::Triggered;
		const uint8 Held = Action.bHeld;
		if (Action.Value != PURR_UNREAL_NONE)
		{
			Api.local(Match, Type, Action.Value, 0, 0, &Value, sizeof Value);
		}
		if (Action.Held != PURR_UNREAL_NONE)
		{
			Api.local(Match, Type, Action.Held, 0, 0, &Held, sizeof Held);
		}
	}
	Search = Search ? Search - 1 : 15;
}

void FPurrInput::Miss(const APlayerController* Player, UWorld* World, bool bDevices)
{
	const UPlayerInput* Any = Player ? Player->PlayerInput.Get() : nullptr;
	for (int32 i = 0; Any && i < PURR_UNREAL_TOUCHES; i++)
	{
		Fingers[i].bLater |= TouchOf(*Any, i).Value > 0 || Any->WasJustPressed(EKeys::TouchKeys[i]);
	}
	if (!bDevices)
	{
		return;
	}
	purr_unreal_input Devices{};
	Read(Player, Devices);
	Missed = Devices;
	const UEnhancedPlayerInput* Input = Cast<UEnhancedPlayerInput>(Any);
	for (FAction& Action : Actions)
	{
		const UInputAction* Asset = Input && World ? AssetOf(Action, World) : nullptr;
		const FInputActionInstance* Is = Asset ? Input->FindActionInstanceData(Asset) : nullptr;
		if (!Is)
		{
			continue;
		}
		Action.bLater |= Is->GetTriggerEvent() == ETriggerEvent::Triggered;
		if (const FVector3f Value(Is->GetValue().Get<FVector>()); Action.Moved != PURR_UNREAL_NONE && !Value.IsZero() && Moves(*Input, Asset))
		{
			Action.Missed += Value;
		}
	}
}

// What was held while a frame ran is held in the next one, whichever tick that came to
void FPurrInput::Begun()
{
	for (FAction& Action : Actions)
	{
		Action.bLater = false;
	}
	for (FFinger& Finger : Fingers)
	{
		Finger.bLater = false;
	}
}

void FPurrInput::Sent(uint32 Tick)
{
	for (FAction& Action : Actions)
	{
		Action.bHeld |= Action.bLater;
	}
	for (FFinger& Finger : Fingers)
	{
		Finger.bHeld |= Finger.bLater;
	}
	if (Tick != LastTick)
	{
		LastTick = Tick;
		for (FAction& Action : Actions)
		{
			Action.bHeld = Action.bLater;
		}
		for (FFinger& Finger : Fingers)
		{
			Finger.bHeld = Finger.bLater;
		}
	}
}
