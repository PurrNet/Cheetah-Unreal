#pragma once

#include "CoreMinimal.h"
#include "Engine/HitResult.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include <coroutine>
#include <tuple>
#include <utility>
#include "Simulated.generated.h"

class ASimulatedActor;
class UInputAction;
class UPurrWheelComponent;

namespace Purr
{
	/** Says that a call is only for simulated code. */
	PURR_API void OnlySimulated(const TCHAR* What);
}

// What simulated C++ is written with. `purr` reads a project's marked methods and what they call, and the match runs
// those. Unreal compiles the same methods, so an IDE knows them, and never calls them: each call below says so where
// this machine's own code makes it.

/**
 * Each tick of the match: SIMULATE(), SIMULATE(WithOwner), SIMULATE(After = Method), SIMULATE(Before = Method). It takes
 * nothing, or the input its Actor's player set: SIMULATE(WithOwner) void Move(const FAim& In). FMatchInput says how.
 */
#define SIMULATE(...)
/** When the match says it: ON(Spawned), ON(Damage) for a USTRUCT FDamage that derives from FMatchEvent. */
#define ON(...)
/**
 * When a UPROPERTY of the class changed, after everything else in the tick: ON_CHANGED(Hp) void Weaken(int32 Was). It takes
 * nothing, what it was, or that and what it is: (int32 Was, int32 Now). This machine's own way to hear it:
 * ON_CHANGED(Hp, Local, Verified) UFUNCTION() void ShowHp(int32 Was).
 */
#define ON_CHANGED(...)
/** What a player asks of the match, and who may: COMMAND(WithOwnership), the Actor's owner; COMMAND(WithSender), whoever its first parameter says.
 * COMMAND(WithOwnership, Secret) keeps it on the server: no other player gets what it was sent with, even one who sees the Actor. They get
 * its results, of what they can see. In a game that hides nothing Secret changes nothing. */
#define COMMAND(...)
/**
 * A method of this machine's that simulated code calls: VIEW_CALL() UFUNCTION() void PlayHit(int32 Amount). The call is sent with the tick, and each
 * machine runs the method after it, once, with what it was handed: a sound, an effect, an animation. VIEW_CALL(Verified) waits for the server.
 */
#define VIEW_CALL(...)

/** A player of the match. Its default is nobody. */
USTRUCT(BlueprintType)
struct FPlayerID
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Number = 0;

	bool operator==(const FPlayerID& Other) const { return Number == Other.Number; }
	bool operator!=(const FPlayerID& Other) const { return Number != Other.Number; }
	friend uint32 GetTypeHash(const FPlayerID& Player) { return ::GetTypeHash(Player.Number); }
};

/** What an event of the match derives from. */
USTRUCT()
struct FMatchEvent
{
	GENERATED_BODY()
};

/**
 * What the game's own input derives from: what its player does, as this machine's code says it, where devices alone don't,
 * such as the way the camera looks. A game has one.
 *
 * USTRUCT() struct FAim : public FMatchInput { GENERATED_BODY()  UPROPERTY() float Yaw = 0; };
 * Session::SetInput(Aim);                          // In Tick, or wherever it's known
 * SIMULATE(WithOwner) void Move(const FAim& In);   // In the match, on every machine
 *
 * Each UPROPERTY is sent each tick: numbers, bool, enums, vectors, rotators, players, pointers to simulated Actors and structs
 * of those. A member without one stays on this machine.
 */
USTRUCT()
struct FMatchInput
{
	GENERATED_BODY()
};

/**
 * What a simulated method that waits returns: FMatchTask Reload() { co_await Match::Wait(1.5f); Ammo = 6; }. Reload();
 * starts one, which runs until its first wait and goes on by itself. Keep what it returns in a UPROPERTY to stop it or
 * wait for it. It ends with its Actor.
 */
USTRUCT()
struct FMatchTask
{
	GENERATED_BODY()

	/** Whether it has started and has more to do. Simulated code only. */
	PURR_API bool IsRunning() const;
	/** Ends it where it waits. One that is done is left as it is. Simulated code only. */
	PURR_API void Cancel();

	bool await_ready() const { return true; }
	void await_suspend(std::coroutine_handle<>) const {}
	void await_resume() const {}
};

namespace Purr
{
	/** Unreal compiles a method that waits, and runs none of it: the match does. */
	struct FTaskPromise
	{
		struct FNever
		{
			bool await_ready() const noexcept { return false; }
			void await_suspend(std::coroutine_handle<> Frame) const
			{
				Frame.destroy();
				OnlySimulated(TEXT("A method that returns an FMatchTask"));
			}
			void await_resume() const noexcept {}
		};
		FMatchTask get_return_object() const { return FMatchTask(); }
		FNever initial_suspend() const { return FNever(); }
		std::suspend_never final_suspend() const noexcept { return {}; }
		void return_void() const {}
		void unhandled_exception() const {}
	};
}

template <typename... P>
struct std::coroutine_traits<FMatchTask, P...>
{
	using promise_type = Purr::FTaskPromise;
};

/** ON(Touched): this Actor's collision started touching another's, or one that overlaps was entered. */
USTRUCT(BlueprintType)
struct FTouched : public FMatchEvent
{
	GENERATED_BODY()

	/** Nothing where it's scenery. */
	UPROPERTY(BlueprintReadOnly, Category = "Touched")
	TObjectPtr<ASimulatedActor> Other;

	/** One of the two overlaps, and stops nothing. */
	UPROPERTY(BlueprintReadOnly, Category = "Touched")
	bool bSensor = false;
};

/** ON(Parted): they stopped touching. */
USTRUCT(BlueprintType)
struct FParted : public FMatchEvent
{
	GENERATED_BODY()

	/** Nothing where it's scenery, or is gone. */
	UPROPERTY(BlueprintReadOnly, Category = "Parted")
	TObjectPtr<ASimulatedActor> Other;

	UPROPERTY(BlueprintReadOnly, Category = "Parted")
	bool bSensor = false;
};

/** ON(Hit): this Actor's body met another's faster than 1 m a second, each tick they go on meeting that fast. */
USTRUCT(BlueprintType)
struct FHit : public FMatchEvent
{
	GENERATED_BODY()

	/** Nothing where it's scenery, or is gone. */
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	TObjectPtr<ASimulatedActor> Other;

	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	FVector ImpactPoint = FVector::ZeroVector;

	/** The way this Actor was pushed, from the other towards it. */
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	FVector ImpactNormal = FVector::ZeroVector;

	/** How fast they closed on each other there, in centimeters a second. */
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	float Speed = 0;
};

/** What Match::MoveCapsule met. */
USTRUCT(BlueprintType)
struct FCapsuleMove
{
	GENERATED_BODY()

	/** It ended on something, going down. */
	UPROPERTY(BlueprintReadOnly, Category = "Capsule Move")
	bool bFloor = false;
	/** Something over it stopped it, going up. */
	UPROPERTY(BlueprintReadOnly, Category = "Capsule Move")
	bool bCeiling = false;
	/** Something beside it stopped it or turned it. */
	UPROPERTY(BlueprintReadOnly, Category = "Capsule Move")
	bool bSide = false;
};

class USimulatedComponent;

namespace Purr
{
	/** A value a command takes, as the match has it. */
	struct FArgument
	{
		enum EKind : uint8 { Plain, Text, List, Struct };
		EKind Kind = Plain;
		uint32 Size = 0;  // A list's: of one item
		uint32 Count = 0; // A list's items, a struct's parts
		TArray<uint8, TInlineAllocator<32>> Bytes;
		TArray<uint32, TInlineAllocator<8>> Parts; // A struct's: the size of each field, as Unreal declares them, a struct in it by its own

		template <typename T>
		void Add(const T& Value)
		{
			Bytes.Append(reinterpret_cast<const uint8*>(&Value), sizeof(T));
			Size = uint32(sizeof(T));
		}
	};

	PURR_API void PackActor(FArgument& To, const ASimulatedActor* Actor);
	PURR_API void PackActor(FArgument& To, const USimulatedComponent* Part);
	PURR_API void PackActor(FArgument& To, const UPurrWheelComponent* Wheel); // An entity of its own
	/** Whichever of those it is. Nothing, for what the match doesn't have. */
	PURR_API void PackObject(FArgument& To, const UObject* Object);
	PURR_API void PackText(FArgument& To, const FString& Text);
	/** A USTRUCT's fields, which the match lays out as it has them. False for a field it can't take, with an error said where bSay. */
	PURR_API bool PackStruct(FArgument& To, const UScriptStruct& Struct, const void* Value, bool bSay = true);
	/** A list of them, `Stride` bytes apart: each item's fields one after another, the list's Size the parts of them all. */
	PURR_API bool PackStructs(FArgument& To, const UScriptStruct& Struct, const void* Items, int32 Count, int32 Stride);

	template <typename T>
	struct TListOf { using Type = void; };
	template <typename T, typename Allocator>
	struct TListOf<TArray<T, Allocator>> { using Type = T; };

	template <typename T>
	void Pack(FArgument& To, const T& Value)
	{
		using FItem = typename TListOf<T>::Type;
		if constexpr (std::is_same_v<T, bool>) To.Add(uint8(Value));
		else if constexpr (std::is_enum_v<T>) To.Add(int32(Value));
		else if constexpr (std::is_same_v<T, int32> || std::is_same_v<T, int64> || std::is_same_v<T, uint8> || std::is_same_v<T, float> || std::is_same_v<T, double>) To.Add(Value);
		else if constexpr (std::is_same_v<T, FVector>) To.Add(FVector3f(Value));
		else if constexpr (std::is_same_v<T, FVector2D>) To.Add(FVector2f(Value));
		else if constexpr (std::is_same_v<T, FQuat>) To.Add(FQuat4f(Value));
		else if constexpr (std::is_same_v<T, FRotator>) To.Add(FVector3f(Value.Pitch, Value.Yaw, Value.Roll));
		else if constexpr (std::is_same_v<T, FPlayerID>) To.Add(Value.Number);
		else if constexpr (std::is_same_v<T, FString>) PackText(To, Value);
		else if constexpr (std::is_pointer_v<T>) PackActor(To, Value);
		else if constexpr (!std::is_void_v<FItem>)
		{
			static_assert(!std::is_same_v<FItem, FString>, "A command can't take a TArray<FString> from Unreal yet. Send one FString, or a command for each");
			if constexpr (!std::is_same_v<FItem, FPlayerID> && requires { FItem::StaticStruct(); })
			{
				PackStructs(To, *FItem::StaticStruct(), Value.GetData(), Value.Num(), sizeof(FItem));
			}
			else
			{
				for (const FItem& Item : Value)
				{
					Pack(To, Item);
				}
				To.Kind = FArgument::List;
				To.Count = uint32(Value.Num());
			}
		}
		else if constexpr (requires { T::StaticStruct(); }) PackStruct(To, *T::StaticStruct(), &Value);
		else static_assert(std::is_void_v<T>, "A command can't take this type from Unreal yet. Give it a USTRUCT, or the values one by one");
	}

	template <typename T>
	struct TMethod;
	template <typename C, typename... P>
	struct TMethod<void (C::*)(P...)>
	{
		using FClass = C;
		using FParams = std::tuple<std::decay_t<P>...>;
	};

	/** The text that has a method's name in it, whatever compiler this is. */
	template <auto Method>
	const ANSICHAR* Named()
	{
#if defined(_MSC_VER) && !defined(__clang__)
		return __FUNCSIG__;
#else
		return __PRETTY_FUNCTION__;
#endif
	}

	/** One a Blueprint gives, by its type. False for a type a command can't take. */
	PURR_API bool PackValue(FArgument& To, const FProperty& Type, const void* Value, bool bSay = true);

	template <typename FParams, SIZE_T Skip, SIZE_T... Index, typename... TGiven>
	void PackAll(FArgument* To, std::index_sequence<Index...>, const TGiven&... Given)
	{
		(Pack<std::tuple_element_t<Index + Skip, FParams>>(To[Index], std::tuple_element_t<Index + Skip, FParams>(Given)), ...);
	}

	/** Whether the match has a class: a simulated Actor's, or a simulated component's. */
	PURR_API bool IsSimulated(const UClass* Class);
	/** Whether a value of the match's can point at one of a class: a simulated Actor, a simulated component, a wheel. */
	PURR_API bool IsPointedAt(const UClass* Class);
	/** The Actor whose entity this is: itself, or a component's owner. Nothing for what the match doesn't have. */
	PURR_API const ASimulatedActor* ActorOf(const UObject* Object);

	/** Name: as Purr has it, `AHero_Restart`. */
	PURR_API void SendNamed(const ASimulatedActor& To, const FString& Name, TConstArrayView<FArgument> Arguments);
	/** Method: what Named says. */
	PURR_API void SendCommand(const ASimulatedActor& To, const ANSICHAR* Method, TConstArrayView<FArgument> Arguments);

	template <auto Method, typename... TGiven>
	void SendMethod(const UObject* Of, const ASimulatedActor* To, const TGiven&... Given)
	{
		using FMethod = TMethod<decltype(Method)>;
		using FParams = typename FMethod::FParams;
		constexpr SIZE_T Takes = std::tuple_size_v<FParams>;
		constexpr SIZE_T Skip = Takes == sizeof...(TGiven) + 1 ? 1 : 0;
		static_assert(Takes == sizeof...(TGiven) + Skip, "SendCommand takes what the method takes, without the FPlayerID of a COMMAND(WithSender)");
		check(To && Of->IsA(FMethod::FClass::StaticClass()));
		FArgument Arguments[sizeof...(TGiven) + 1];
		PackAll<FParams, Skip>(Arguments, std::index_sequence_for<TGiven...>(), Given...);
		SendCommand(*To, Named<Method>(), MakeArrayView(Arguments, sizeof...(TGiven)));
	}

	/** Which of its level's Actors this is, the same in the editor, in Play and in a build. */
	PURR_API uint64 LevelActorKey(const AActor& Actor);

	/**
	 * What Session::SetInput does, for a USTRUCT known by its UScriptStruct. In: anything of the game whose match it is. Without
	 * it, the game whose world is running. False, with an error said once, where it can't be the match's.
	 */
	PURR_API bool SetInput(const UScriptStruct& Struct, const void* Value, const UObject* In = nullptr);

	/** Never inlined: the compiler would see a 0 there and refuse `Way / Match::DeltaTime()` as a divide by it (C4723). */
	template <typename T>
	FORCENOINLINE T Outside(const TCHAR* What)
	{
		OnlySimulated(What);
		return T();
	}

	/** Whether this tick has the physics step, which under a time scale not each does: what the plugin's own simulated classes ask. */
	inline bool StepsNow() { return Outside<bool>(TEXT("Purr::StepsNow")); }
}

/**
 * An Actor the match simulates. Its UPROPERTYs are the match's: the same on every machine, and rolled back. A member
 * without one is this machine's alone.
 */
UCLASS(Abstract)
class PURR_API ASimulatedActor : public AActor
{
	GENERATED_BODY()

public:
	ASimulatedActor();

	/** Whose it is. FPlayerID() for nobody's. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "Cheetah")
	FPlayerID OwnerId;

	/** Whether it's this machine's player's. */
	UFUNCTION(BlueprintPure, Category = "Cheetah")
	bool IsOwner() const { return bMine; }

	/** Gives it to a player. Simulated code only. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	void GiveOwnership(FPlayerID Player) { Purr::OnlySimulated(TEXT("GiveOwnership")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	void RemoveOwnership() { Purr::OnlySimulated(TEXT("RemoveOwnership")); }

	/**
	 * Sends one of this Actor's COMMAND methods to the match, which runs it on every machine: from a button, an input
	 * event, or anything else of this machine's. Hero->SendCommand<&AHero::Restart>(5). One WithSender isn't given who:
	 * the match knows. Calling the method itself changes nothing in the match.
	 */
	template <auto Method, typename... TGiven>
	void SendCommand(const TGiven&... Given) const
	{
		Purr::SendMethod<Method>(this, this, Given...);
	}

	/** Says an event to this Actor alone. Simulated code only. */
	template <typename T>
	void Send(const T& Event)
	{
		static_assert(std::is_base_of_v<FMatchEvent, T>, "Send takes a USTRUCT that derives from FMatchEvent");
		Purr::OnlySimulated(TEXT("Send"));
	}

	// A Blueprint's own simulated graphs, which begin at these. The match runs them, and Unreal never does. The editor
	// writes each as a method of the mark it stands for (PurrBlueprints.cpp).

	/** Each tick of the match, the same on every machine: SIMULATE(). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "Simulated Tick"))
	void SimulatedTick();
	/** Each tick, for an Actor a player owns, whose input it reads: SIMULATE(WithOwner). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "Simulated Tick (With Owner)"))
	void SimulatedTickWithOwner();
	/** As it comes to be in the match: ON(Spawned). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Spawned (Simulated)"))
	void OnSpawned();
	/** As it leaves the match: ON(Destroyed). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Destroyed (Simulated)"))
	void OnMatchDestroyed();
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Player Joined (Simulated)"))
	void OnPlayerJoined(FPlayerID Player);
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Player Left (Simulated)"))
	void OnPlayerLeft(FPlayerID Player);

	virtual void PreInitializeComponents() override;

private:
	// What a Blueprint's event with a Match Command node is made of (K2Node_MatchCommand.cpp)
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah", meta = (BlueprintInternalUseOnly = "true", CustomStructureParam = "Value"))
	void AddToDrawnCommand(const int32& Value);
	DECLARE_FUNCTION(execAddToDrawnCommand);
	UFUNCTION(BlueprintCallable, Category = "Cheetah", meta = (BlueprintInternalUseOnly = "true"))
	void SendDrawnCommand(FName Command);

	friend class FPurrMirror;
	friend class UPurrWheelComponent;
	friend void Purr::PackActor(Purr::FArgument& To, const ASimulatedActor* Actor);
	friend void Purr::SendNamed(const ASimulatedActor& To, const FString& Name, TConstArrayView<Purr::FArgument> Arguments);
	uint64 Birth = 0, Lineage = 0; // The entity it shows
	bool bMine = false;
	TFunction<void()> Arrive; // Its Blueprint's components, as the match has them, once it has them and before any BeginPlay
};

/**
 * A part of a simulated Actor, with UPROPERTYs of the match's and SIMULATE, ON and COMMAND methods of its own: health,
 * an inventory, anything several Actors have. It's on the Actor's own entity, so a member that holds one is always this
 * Actor's, and an Actor has one of a class.
 */
UCLASS(Abstract, Blueprintable, ClassGroup = (Purr), meta = (BlueprintSpawnableComponent), HideCategories = (Activation, AssetUserData, Cooking, Tags, Sockets, ComponentTick, Variable, Navigation, Replication, ComponentReplication))
class PURR_API USimulatedComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USimulatedComponent();

	/** The Actor this is a part of. */
	ASimulatedActor* GetOwner() const { return Cast<ASimulatedActor>(Super::GetOwner()); }
	template <typename T>
	T* GetOwner() const { return Cast<T>(Super::GetOwner()); }

	/** Sends one of this component's COMMAND methods to the match: Hero->Health->SendCommand<&UHealth::Refill>(5) */
	template <auto Method, typename... TGiven>
	void SendCommand(const TGiven&... Given) const
	{
		Purr::SendMethod<Method>(this, GetOwner(), Given...);
	}

	// A Blueprint's own simulated graphs, as ASimulatedActor's

	/** Each tick of the match, the same on every machine: SIMULATE(). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "Simulated Tick"))
	void SimulatedTick();
	/** Each tick, where a player owns the Actor, whose input it reads: SIMULATE(WithOwner). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "Simulated Tick (With Owner)"))
	void SimulatedTickWithOwner();
	/** As its Actor comes to be in the match: ON(Spawned). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Spawned (Simulated)"))
	void OnSpawned();
	/** As its Actor leaves the match: ON(Destroyed). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Destroyed (Simulated)"))
	void OnMatchDestroyed();
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Player Joined (Simulated)"))
	void OnPlayerJoined(FPlayerID Player);
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Player Left (Simulated)"))
	void OnPlayerLeft(FPlayerID Player);

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah", meta = (BlueprintInternalUseOnly = "true", CustomStructureParam = "Value"))
	void AddToDrawnCommand(const int32& Value);
	DECLARE_FUNCTION(execAddToDrawnCommand);
	UFUNCTION(BlueprintCallable, Category = "Cheetah", meta = (BlueprintInternalUseOnly = "true"))
	void SendDrawnCommand(FName Command);
};

/**
 * A state machine over an enum UPROPERTY of a simulated class: set the field to change state. Each state names its
 * Enter, Simulate and Exit, methods of the class with no parameters (nullptr for none). Run enters a state set since the
 * last run, the old state's Exit first, then runs the state's Simulate.
 *
 *   static inline const TStateMachine<AGuard, EGuardMode> Machine = TStateMachine(&AGuard::Mode)
 *       .State(EGuardMode::Patrol, nullptr, &AGuard::Patrol)
 *       .State(EGuardMode::Chase, &AGuard::Shout, &AGuard::Chase, &AGuard::Calm);
 *   SIMULATE() void Think() { Machine.Run(this); }
 *
 * It's the match's: Run, Restart and TicksIn work in simulated code only.
 */
template <typename T, typename TState>
class TStateMachine
{
public:
	using FMethod = void (T::*)();

	explicit TStateMachine(TState T::*Field) {}

	/** A state and its methods. */
	TStateMachine State(TState Value, FMethod Enter = nullptr, FMethod Simulate = nullptr, FMethod Exit = nullptr) const { return *this; }

	/** Enters a state set since the last run, then runs the state's Simulate. Called from the class's own methods with this. */
	void Run(T* Self) const { Purr::OnlySimulated(TEXT("TStateMachine::Run")); }
	/** Enters the state again at the next run, though it hasn't changed. */
	void Restart(T* Self) const { Purr::OnlySimulated(TEXT("TStateMachine::Restart")); }
	/** Ticks since the state was entered: 0 in the tick it was. */
	int32 TicksIn(const T* Self) const { return Purr::Outside<int32>(TEXT("TStateMachine::TicksIn")); }
};

/** The match, for simulated code. */
namespace Match
{
	/** A tick's length, in seconds, by the match's time scale: what moves by it slows down and pauses with the match. */
	inline float DeltaTime() { return Purr::Outside<float>(TEXT("Match::DeltaTime")); }
	/** Seconds since the match began, by its time scale: it stands still while the match is paused. */
	inline float Time() { return Purr::Outside<float>(TEXT("Match::Time")); }
	/** Ticks since the match began. A time scale doesn't change them. */
	inline int32 Tick() { return Purr::Outside<int32>(TEXT("Match::Tick")); }

	/**
	 * How fast the match goes, on every machine: 0 pauses it, 1 is its normal speed, and a number between slows it down. It's the
	 * match's own, sent and rolled back with it, and Unreal's Set Global Time Dilation stays this machine's.
	 */
	inline void SetTimeScale(float Scale) { Purr::OnlySimulated(TEXT("Match::SetTimeScale")); }
	/** What SetTimeScale last set, 1 until it does. */
	inline float TimeScale() { return Purr::Outside<float>(TEXT("Match::TimeScale")); }
	/** The physics step's length, in seconds, which the time scale doesn't change: a slow match has fewer steps. */
	inline float FixedDeltaTime() { return Purr::Outside<float>(TEXT("Match::FixedDeltaTime")); }
	/** Seconds the physics has gone through. */
	inline float FixedTime() { return Purr::Outside<float>(TEXT("Match::FixedTime")); }
	/** A tick's length, in seconds, whatever the time scale: for a menu's timer in a paused match. */
	inline float UnscaledDeltaTime() { return Purr::Outside<float>(TEXT("Match::UnscaledDeltaTime")); }
	/** Seconds since the match began, whatever the time scale was. */
	inline float UnscaledTime() { return Purr::Outside<float>(TEXT("Match::UnscaledTime")); }
	/** The tick's own length, as UnscaledDeltaTime. */
	inline float Dt() { return Purr::Outside<float>(TEXT("Match::Dt")); }
	/** The ticks' own seconds, as UnscaledTime. */
	inline float T() { return Purr::Outside<float>(TEXT("Match::T")); }

	/** Ends the match for everyone, at this tick's end. Each machine's session says that it finished. */
	inline void Finish() { Purr::OnlySimulated(TEXT("Match::Finish")); }

	/** co_await Match::Wait(1.5f): goes on that many seconds of the match later, and a tick later at the soonest. */
	inline FMatchTask Wait(float Seconds) { return Purr::Outside<FMatchTask>(TEXT("Match::Wait")); }
	/** co_await Match::NextTick(): goes on in the next tick. */
	inline FMatchTask NextTick() { return Purr::Outside<FMatchTask>(TEXT("Match::NextTick")); }

	/** A whole number from Min to Max, both included, the same on every machine. */
	inline int32 RandRange(int32 Min, int32 Max) { return Purr::Outside<int32>(TEXT("Match::RandRange")); }
	inline float FRandRange(float Min, float Max) { return Purr::Outside<float>(TEXT("Match::FRandRange")); }
	/** From 0 to 1. */
	inline float FRand() { return Purr::Outside<float>(TEXT("Match::FRand")); }
	/** A direction, of length 1. */
	inline FVector VRand() { return Purr::Outside<FVector>(TEXT("Match::VRand")); }

	/**
	 * The first of the match's collision from Start to End that blocks Channel, passing by Ignore: often `this`. Where it
	 * met is in Hit's ImpactPoint, ImpactNormal, Location, Distance and Time, and GetActor() is nothing for scenery.
	 */
	inline bool LineTrace(FHitResult& Hit, const FVector& Start, const FVector& End, const AActor* Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::LineTrace"));
	}
	/** ...of a ball that goes there. */
	inline bool SphereTrace(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, const AActor* Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::SphereTrace"));
	}

	/**
	 * Fills Found with the match's Actors of its class whose collision a ball there meets, one that only overlaps too, and
	 * says whether there's any: TArray<AHero*> Near; if (Match::SphereOverlapActors(Near, At, 300, this)) ... Each is there
	 * once, in an order that is the same on every machine and isn't by how near it is. Passes by Ignore.
	 */
	template <typename T>
	bool SphereOverlapActors(TArray<T>& Found, const FVector& Location, float Radius, const AActor* Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::SphereOverlapActors"));
	}
	/** ...a box along the world's axes meets. Extent is half its size. */
	template <typename T>
	bool BoxOverlapActors(TArray<T>& Found, const FVector& Location, const FVector& Extent, const AActor* Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::BoxOverlapActors"));
	}

	/**
	 * Takes this Actor along Motion as far as its capsule can go: it slides along walls, climbs steps up to MaxStepHeight
	 * where it goes sideways, and takes ground steeper than WalkableFloorAngle for a wall. The capsule stands up however the
	 * Actor is turned. A UPurrCharacterMovement walks by this; call it to write a movement of your own.
	 */
	inline FCapsuleMove MoveCapsule(const FVector& Motion, float MaxStepHeight = 45, float WalkableFloorAngle = 45)
	{
		return Purr::Outside<FCapsuleMove>(TEXT("Match::MoveCapsule"));
	}
	/**
	 * How far what this Actor's capsule stands on goes this tick, where it touches it, in cm: a lift that code moves, a disc
	 * that turns, a body the physics moves. Zero on what stands still, and in the air.
	 */
	inline FVector FloorMotion() { return Purr::Outside<FVector>(TEXT("Match::FloorMotion")); }
	/** Half of how tall this Actor's capsule is, its round ends included. 0 with no capsule. */
	inline float CapsuleHalfHeight() { return Purr::Outside<float>(TEXT("Match::CapsuleHalfHeight")); }
	/**
	 * Makes this Actor's capsule that tall. Its feet and the Actor stay where they are: the capsule's middle goes down or up.
	 * False, and nothing changes, where something over it leaves no room to grow.
	 */
	inline bool SetCapsuleHalfHeight(float HalfHeight) { return Purr::Outside<bool>(TEXT("Match::SetCapsuleHalfHeight")); }
	/** The World Settings' gravity, in cm/s2: -980 as Unreal has it. */
	inline float GravityZ() { return Purr::Outside<float>(TEXT("Match::GravityZ")); }

	/** Puts an Actor in the match, at this tick's end. The lines right after it can set its fields. */
	template <typename T>
	T* Spawn(const FTransform& Place)
	{
		static_assert(std::is_base_of_v<ASimulatedActor, T>, "Match::Spawn takes a class that derives from ASimulatedActor");
		return Purr::Outside<T*>(TEXT("Match::Spawn"));
	}
	template <typename T>
	T* Spawn(const FVector& Location) { return Spawn<T>(FTransform(Location)); }
	template <typename T>
	T* Spawn(const FVector& Location, const FQuat& Rotation) { return Spawn<T>(FTransform(Rotation, Location)); }
	template <typename T>
	T* Spawn(const FVector& Location, const FRotator& Rotation) { return Spawn<T>(FTransform(Rotation, Location)); }

	/**
	 * Puts an Actor of the class that Class holds in the match: a C++ one's, or a Blueprint's with the values it sets.
	 * Nothing, and nullptr, where Class is empty.
	 */
	template <typename T>
	T* Spawn(const TSubclassOf<T>& Class, const FTransform& Place) { return Spawn<T>(Place); }
	template <typename T>
	T* Spawn(const TSubclassOf<T>& Class, const FVector& Location) { return Spawn<T>(FTransform(Location)); }
	template <typename T>
	T* Spawn(const TSubclassOf<T>& Class, const FVector& Location, const FQuat& Rotation) { return Spawn<T>(FTransform(Rotation, Location)); }
	template <typename T>
	T* Spawn(const TSubclassOf<T>& Class, const FVector& Location, const FRotator& Rotation) { return Spawn<T>(FTransform(Rotation, Location)); }

	/** Every Actor of a class: for (AHero* Hero : Match::FindAll<AHero>()). Or every component of one, or every UPurrWheelComponent. */
	template <typename T>
	TArray<T*> FindAll()
	{
		static_assert(std::is_same_v<UPurrWheelComponent, T> || std::is_base_of_v<ASimulatedActor, T> || std::is_base_of_v<USimulatedComponent, T>,
			"Match::FindAll takes a class that derives from ASimulatedActor or USimulatedComponent, or UPurrWheelComponent");
		return Purr::Outside<TArray<T*>>(TEXT("Match::FindAll"));
	}

	/**
	 * Keeps an Actor in the match when a level opens, at this tick's end, as Unity's DontDestroyOnLoad: Match::Keep(this). It
	 * lives on in each level after, until destroyed.
	 */
	inline void Keep(const AActor* Actor) { Purr::OnlySimulated(TEXT("Match::Keep")); }

	/** Says an event to every Actor that hears it. */
	template <typename T>
	void Send(const T& Event)
	{
		static_assert(std::is_base_of_v<FMatchEvent, T>, "Match::Send takes a USTRUCT that derives from FMatchEvent");
		Purr::OnlySimulated(TEXT("Match::Send"));
	}
}

/** This machine's place in the match, for its own code: Tick, an input event, a widget. */
namespace Session
{
	/**
	 * What this machine's player does, from now until the next call: a USTRUCT of yours that derives from FMatchInput. Every tick
	 * sends the last one set, and one set before the match starts is its first. A bool set true is seen by a tick even if it's
	 * false again before one runs. Simulated methods take it: SIMULATE(WithOwner) void Move(const FAim& In).
	 */
	template <typename T>
	bool SetInput(const T& What)
	{
		static_assert(std::is_base_of_v<FMatchInput, T>, "Session::SetInput takes a USTRUCT that derives from FMatchInput");
		return Purr::SetInput(*T::StaticStruct(), &What);
	}
}

/** The devices of the player whose Actor this is, for simulated code. */
namespace Input
{
	inline bool IsKeyDown(const FKey& Key) { return Purr::Outside<bool>(TEXT("Input::IsKeyDown")); }
	inline bool WasKeyJustPressed(const FKey& Key) { return Purr::Outside<bool>(TEXT("Input::WasKeyJustPressed")); }
	inline bool WasKeyJustReleased(const FKey& Key) { return Purr::Outside<bool>(TEXT("Input::WasKeyJustReleased")); }
	/** EKeys::Gamepad_LeftX, EKeys::MouseX and the rest. */
	inline float Axis(const FKey& Key) { return Purr::Outside<float>(TEXT("Input::Axis")); }
	/** EKeys::Gamepad_Left2D, EKeys::Gamepad_Right2D, EKeys::Mouse2D. */
	inline FVector2D Axis2D(const FKey& Key) { return Purr::Outside<FVector2D>(TEXT("Input::Axis2D")); }

	// Enhanced Input's, as the player's mappings, modifiers and triggers make them: a UPROPERTY() of this Actor's that
	// holds the asset, Input::Axis2D(MoveAction). Triggered is each tick it is, Started the first of them, and Completed the one after the last.
	inline bool Triggered(const UInputAction* Action) { return Purr::Outside<bool>(TEXT("Input::Triggered")); }
	inline bool Started(const UInputAction* Action) { return Purr::Outside<bool>(TEXT("Input::Started")); }
	inline bool Completed(const UInputAction* Action) { return Purr::Outside<bool>(TEXT("Input::Completed")); }
	inline float Axis(const UInputAction* Action) { return Purr::Outside<float>(TEXT("Input::Axis")); }
	inline FVector2D Axis2D(const UInputAction* Action) { return Purr::Outside<FVector2D>(TEXT("Input::Axis2D")); }
	inline FVector Axis3D(const UInputAction* Action) { return Purr::Outside<FVector>(TEXT("Input::Axis3D")); }
}
