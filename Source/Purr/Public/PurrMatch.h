#pragma once

#include "CoreMinimal.h"
#include "PurrSettings.h"
#include "Simulated.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "PurrMatch.generated.h"

class APlayerController;
class ASimulatedActor;
class UMatchAuthenticator;
class FPurrGiven;
class FPurrInput;
class FPurrMirror;
class ULevelStreamingDynamic;
struct purr_unreal_match;
struct purr_unreal_status;
struct purr_unreal_input;
struct purr_unreal_api;

/**
 * What follows the match that Play runs, for others to be in it with the code the host saves: the editor's, none in a game.
 * It carries lines between the match and `purr edits` (purr/embed.h, purr_embed_edits_next), in UTF-8.
 */
class IPurrEdits
{
public:
	virtual ~IPurrEdits() = default;
	/** Folder: where the build it runs is. Whether to follow it. */
	virtual bool Began(UPurrMatch& Match, const FString& Folder) = 0;
	virtual void Ended(UPurrMatch& Match) = 0;
	virtual void Told(UPurrMatch& Match, const char* Line) = 0;
};

/**
 * The dedicated server of a game whose Hosting Mode is Dedicated Server, on this computer, for Play: the editor's, none in a
 * game. It's the program Tools > PurrNet > Build Dedicated Server makes, of the level as Play has it.
 */
class IPurrLocalServer
{
public:
	virtual ~IPurrLocalServer() = default;
	/** Builds the level's and runs it on the port. Empty, or why it can't. */
	virtual FString Run(const FString& Level, int32 Port, bool bThisComputerAlone) = 0;
	enum class EState : uint8 { None, Starts, Listens, Ended };
	/** Ended is said once, with why it ended by itself. */
	virtual EState Follow(FString& Why) = 0;
	virtual void Stop() = 0;
};

namespace Purr
{
	struct FArgument;

	/** A type's own text, the same in every module, as each has its own templates. */
	template <typename T>
	const ANSICHAR* TypeText()
	{
#if defined(_MSC_VER) && !defined(__clang__)
		return __FUNCSIG__;
#else
		return __PRETTY_FUNCTION__;
#endif
	}

	/** Who hears a type of packet on this machine, for as long as Of is there. */
	struct FPacketHearer
	{
		TWeakObjectPtr<const UObject> Of;
		const ANSICHAR* Kind = nullptr; // Its method's type, null for what's no method
		bool bGone = false;             // Unsubscribed
		virtual ~FPacketHearer() = default;
		virtual void Call(FPlayerID Sender, const void* Packet) const = 0;
		virtual const void* Method() const = 0;
		virtual bool Is(const ANSICHAR* OtherKind, const void* Other) const = 0;
	};

	template <typename TPacket, typename TObject, typename THeard>
	struct TPacketHearer final : FPacketHearer
	{
		static constexpr bool bMethod = std::is_member_function_pointer_v<THeard>;
		TObject* Object;
		mutable THeard Heard;

		TPacketHearer(TObject* InObject, THeard InHeard) : Object(InObject), Heard(MoveTemp(InHeard))
		{
			Of = InObject;
			if constexpr (bMethod) Kind = TypeText<THeard>();
		}
		virtual void Call(FPlayerID Sender, const void* Packet) const override
		{
			if constexpr (bMethod) (Object->*Heard)(Sender, *static_cast<const TPacket*>(Packet));
			else Heard(Sender, *static_cast<const TPacket*>(Packet));
		}
		virtual const void* Method() const override { return &Heard; }
		virtual bool Is(const ANSICHAR* OtherKind, const void* Other) const override
		{
			if constexpr (bMethod) return !FCStringAnsi::Strcmp(OtherKind, Kind) && *static_cast<const THeard*>(Other) == Heard;
			else return false;
		}
	};
}

/** A field across this frame's rows. The packet can be unaligned, so read each value by copy. */
template <typename T>
class TPurrColumn
{
	friend class UPurrMatch;
	const uint8* Data = nullptr;
	uint32 Stride = 0;
	int32 Count = 0;
	const uint64& Frame;
	const uint64 At;
	explicit TPurrColumn(const uint64& InFrame) : Frame(InFrame), At(InFrame) {}

public:
	TPurrColumn(const TPurrColumn&) = delete;
	int32 Num() const { return Frame == At ? Count : 0; }
	T operator[](int32 Index) const
	{
		T Value{};
		if (uint32(Index) < uint32(Num()))
		{
			FMemory::Memcpy(&Value, Data + SIZE_T(Index) * Stride, sizeof(T));
		}
		return Value;
	}
};

/** Where this machine is with its match. */
UENUM(BlueprintType)
enum class EPurrSessionState : uint8
{
	/** In no match. */
	Offline,
	/** Waiting for the server, then for its world. */
	Connecting,
	/** Playing. */
	Connected,
};

/** Why a machine left a match, with the values of purr's DisconnectReason. */
UENUM(BlueprintType)
enum class EPurrDisconnectReason : uint8
{
	/** This machine left. */
	Left,
	/** The server stopped answering, or never did. */
	TimedOut,
	/** The server runs another build of the game: the message says what differs. */
	WrongBuild,
	/** The server's machine left, which ended the match. */
	ServerLeft,
	/** It couldn't start: no network, a port in use, an address that isn't one, a room nobody has. */
	Failed,
	/** The match ended: its last scene unloaded. */
	Ended,
	/** The server sent it away, with a message. */
	Kicked,
	/** The server sent it away, with a message, and keeps it out for the rest of the match. */
	Banned,
	/** The match, or the server, has no room left. */
	Full,
	/** The match takes no new players. */
	Closed,
	/** Who this player is wasn't accepted. */
	Denied,
};

/** This machine left a match, was sent out of it, or failed to join one: why, and a message in words to show the player. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPurrDisconnected, EPurrDisconnectReason, Reason, const FString&, Message);
/** This machine is in a match. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPurrConnected);
/** The code others join the match with, or empty where they can't. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPurrRoomChanged, const FString&, Room);
/** A player came or left. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPurrPlayerChanged, FPlayerID, Player);
/** Another machine hosts the match now: bServer says if that is this one. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPurrHostChanged, bool, bServer);

/** How Open, Join or ConnectTo went. */
struct FPurrSessionResult
{
	/** This machine is in the match, or others can join the one it opened. */
	bool bOk = false;
	/** Why it failed. Left if another of these calls took its place. */
	EPurrDisconnectReason Reason = EPurrDisconnectReason::Left;
	/** Why it failed, in words to show the player. Empty if there is nothing to add. */
	FString Message;
	/** The code others join the match with. Empty for a match without one. */
	FString Room;
};

DECLARE_DELEGATE_OneParam(FPurrSessionDone, const FPurrSessionResult&);

/** An entity of the match, the same for its whole life. */
USTRUCT(BlueprintType)
struct PURR_API FPurrEntity
{
	GENERATED_BODY()

	uint64 Birth = 0;
	uint64 Lineage = 0;

	bool operator==(const FPurrEntity& Other) const { return Birth == Other.Birth && Lineage == Other.Lineage; }
	friend uint32 GetTypeHash(const FPurrEntity& Entity) { return HashCombine(::GetTypeHash(Entity.Birth), ::GetTypeHash(Entity.Lineage)); }
};

/** Where time travel has the match: the ticks it keeps, and the one that shows. */
struct FPurrTravel
{
	enum class EState : uint8
	{
		Off,    // Keeps nothing
		None,   // There's no match it can pause: Why says why
		Live,   // The match runs, recorded
		Paused, // Showing a tick. With bBackground the match goes on behind it, as others play it
		Replay, // Showing a recording
	};
	EState State = EState::Off;
	int32 First = 0, Kept = 0, Last = 0, Shown = 0; // Ticks before Kept are made again as they're shown
	int32 TickRate = 60;
	int32 Checked = 0;                              // The last tick of a recording made again and compared so far
	int32 Differs = 0, Unreadable = 0;              // A recording's first tick that this build has otherwise, or can't replay
	bool bPlaying = false, bBackground = false;
	uint8 OtherBuild = 0; // 1: its rules were others. 2: its data too, so nothing is checked
	uint8 Followed = 0;   // 1 and 2: kept to show, not to go on from or save. 3: another machine's, which can be saved
	enum ECan : uint8 { Pause = 1, Back = 2, Step = 4, Continue = 8, Save = 16, Open = 32 };
	uint8 Can = 0; // What would do something now: ECan's, or-ed
	uint64 Hash = 0;              // The shown tick's world's
	uint64 Got = 0, Expected = 0; // At Differs: this build's, and the recording's
	FString Why, Refused;

	bool CanPause() const { return (Can & Pause) != 0; }
	bool IsPaused() const { return State == EState::Paused || (State == EState::Replay && !bPlaying); }
};

/** Where this machine is with its match, and what the match counts. */
struct FPurrStatus
{
	EPurrSessionState State = EPurrSessionState::Offline;
	bool bServer = false, bOpen = false; // This machine runs it, and others can join it
	uint8 Consensus = 0;                 // 1 while a Consensus room opens, 2 in one
	uint16 Match = 0;                    // Which: another once one is started, joined or taken over
	int32 Player = 0, PingMs = 0, Tick = 0, DelayTicks = 0;
	int32 AheadTicks = 0;                // Run past the last confirmed one
	float JoinProgress = 0;              // On its way into the match, 0 to 1
	uint32 Desyncs = 0;                  // Worlds sent again, in this match so far
	uint32 SentRate = 0, ReceivedRate = 0, AgainRate = 0; // Bytes, bytes and ticks run again after a correction, a second
	FString Room, Message;               // The message: why the last match ended, or why there is no room
	TArray<int32> Players;               // Who is in it, the lowest number first
};

/** What UPurrMatch::Words says: the editor's windows have the same in every engine. */
enum class EPurrWords : uint8
{
	Session,    // What this machine does in the match
	Travel,     // Where time travel is
	TravelNote, // What to know of it: why the match can't be paused, why a recording wasn't shown, what differs in it
};

/** A row of the Profiler window: a system of the tick or a view of the frame, over the span asked for. */
struct FPurrProfileRow
{
	FString Name, File; // As the project's code has them
	int32 Line = 0, Column = 0;
	double Share = 0;   // Of the time of all its table's, 0 to 1
	FText Columns[5];   // Milliseconds a tick (a view's: a frame), percent, milliseconds a run, the last run's, runs a tick
};

/** What the Profiler window shows of a span of the match, slowest first, in words (purr/embed.h, purr_embed_profile_window). */
struct FPurrProfile
{
	uint32 Number = 0; // Another whenever the rest is, 0 for nothing yet
	bool bPaused = false; // No tick runs
	FText Summary, Cost, Highest; // The second is what rollbacks cost, empty where no tick ran
	TArray<double> Bars; // A tick's milliseconds in each quarter second kept, the newest last
	TArray<FPurrProfileRow> Systems, Views;
};

/**
 * The match this game instance runs: started from the build purr made of the project's simulated code, stepped every
 * frame, its entities' places put on the Actors that show them.
 */
UCLASS()
class PURR_API UPurrMatch : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	/**
	 * Starts a match of this machine's own, and leaves the one it's in: Open lets others join it. In a menu, a level with no
	 * simulated Actors, it waits for the level that Open Level brings, and Leave takes that back. The level's own build is what
	 * it plays, or the one in Folder. False where it can't, which the Output Log explains.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah")
	bool Start(const FString& Folder = TEXT(""));

	/** Ends the match. The Actors that showed it stay, and follow it no more. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah")
	void Stop();

	/** Whether this level has a match to start, open or join. GetState says whether this machine is in one. */
	UFUNCTION(BlueprintPure, Category = "Cheetah")
	bool IsRunning() const { return Match != nullptr; }

	/** Ticks the match has run, predicted ones included. */
	UFUNCTION(BlueprintPure, Category = "Cheetah")
	int32 GetTick() const;

	/**
	 * Lets other machines join this match, and starts one first where this machine is in none: in a room, whose code GetRoom says once PurrLay answered, and on a port (0: the
	 * default). With Project Settings > Plugins > PurrNet Cheetah > Hosting Mode at Consensus and no port, it opens a
	 * Consensus room, and a new match starts there once PurrLay let this player in, in the level this one is in:
	 * OnDisconnected says if it didn't. In a menu, a level with no simulated Actors, it waits for the level that Open Level
	 * brings, whose match starts with its room. Leave takes that back. False where this machine only joined a match.
	 * Code is a room code of your own instead of a random one: 6 letters and digits, without I, O, 0 and 1, like "K7QF2M".
	 * If another room has it, the room doesn't open and OnDisconnected says so.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool Open(int32 Port = 0, const FString& Code = TEXT(""));

	/** No more machines can join. Those in it stay. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool Close();

	/** Leaves this match for the one in the room with this code. OnDisconnected says if that fails. In a menu, it waits for a level as Open does: the one the room was opened from. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool Join(const FString& Code);

	/** Whether Project Settings' start flags name this game, which then has a room of this computer's to meet others in: Open's, and JoinTestRoom's. */
	static bool HasTestRoom();
	/** Leaves this match for the one in that room, as Start Client Flags do: with Player Hosted, straight from a game on this computer that hosts. */
	bool JoinTestRoom();

	/**
	 * Leaves this match for the one at an address. With "/0" after the address, a dedicated server there makes a match, and
	 * with "/" and a match's number this machine joins that one. OnDisconnected says if that fails.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool ConnectTo(const FString& Address, int32 Port = 7777);

	/**
	 * The same, and Done has how it went: once others can join the match, or this machine is in it, or why not. Level is for a
	 * menu: the level the match is played in, as Open Level takes it. The menu stays until this machine is in the match, and then
	 * the level opens. If it fails, the menu stays. Without Level, it is this level's match, or the next one's that opens.
	 */
	void Open(FPurrSessionDone Done, int32 Port = 0, const FString& Code = FString());
	void Open(const FString& Level, FPurrSessionDone Done, int32 Port = 0, const FString& Code = FString());
	void Join(const FString& Code, FPurrSessionDone Done);
	void Join(const FString& Code, const FString& Level, FPurrSessionDone Done);
	void ConnectTo(const FString& Address, int32 Port, FPurrSessionDone Done);
	void ConnectTo(const FString& Address, int32 Port, const FString& Level, FPurrSessionDone Done);

	/** Leaves the match this machine is in, for none until Start, Open or a join, and takes back one of those that waits for a level. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool Leave();

	/** Sends a player out of the match this machine runs: their OnDisconnected hears Kicked and the reason. They can join again. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool KickPlayer(FPlayerID Player, const FString& Reason);

	/** Sends every player on another machine out of the match this one runs. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool KickAll(const FString& Reason);

	/** Sends a player out of the match this machine runs and keeps them out of it: their OnDisconnected hears Banned and the reason. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool BanPlayer(FPlayerID Player, const FString& Reason);

	/** Lets a player BanPlayer sent out join again. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool UnbanPlayer(FPlayerID Player);

	/** Ends the match this machine runs, for everyone in it: their OnDisconnected hears Ended. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	bool EndMatch();

	/** What others join this match by, empty until there is a room. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	FString GetRoom() const;

	/**
	 * Where this match's Consensus room is, like "france", for everyone in it. Empty in any other match, and in none. After a
	 * join it can take a moment to be known.
	 */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	FString GetRegion() const;

	/** Whether this machine is in a match, or on its way into one. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	EPurrSessionState GetState() const;

	/** Who is in the match, the lowest number first. Nobody in no match. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	TArray<FPlayerID> GetPlayers() const;

	/** Round trip to the host in milliseconds. 0 on the host and alone. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	int32 GetPing() const;

	/** How far this machine is on its way into the match, from 0 to 1, for a loading bar: 1 once it's in, and 0 outside a match. It never goes back during a join. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	float GetJoinProgress() const;

	/** Whether this machine runs the match's server. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	bool IsServer() const;

	/** How this machine joins a Consensus match that's under way. It applies to the next join, so a game can always check its ranked matches and never those among friends. Starts as Project Settings > Plugins > PurrNet Cheetah > Late Joiners. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	void SetLateJoiners(EPurrLateJoiners LateJoiners);

	/** Where a player who joins late gets the match from: SetLateJoiners changes it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	EPurrLateJoiners GetLateJoiners() const;

	/** With Late Joiners at Checked, how many seconds this machine may take to play the match from its start before it takes a player's copy instead: 1 to 3600. The others have no limit, so call SetLateJoiners first where the game's is one of them. Starts as Project Settings > Plugins > PurrNet Cheetah > Late Join Limit. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session")
	void SetLateJoinLimit(int32 Seconds);

	/** How many seconds this machine may take to play the match from its start: SetLateJoinLimit changes it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Session")
	int32 GetLateJoinLimit() const;

	/** How softly Actors move to their right place after a wrong prediction. 1 adapts to the player's ping, 2 takes twice as long, 0 jumps at once. Changes only what this machine shows. Starts as Project Settings > Plugins > PurrNet Cheetah > Correction Smoothing. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	void SetCorrectionSmoothing(float Smoothing);

	/** How softly Actors move to their right place after a wrong prediction: SetCorrectionSmoothing changes it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	float GetCorrectionSmoothing() const;

	/** Runs the simulation on its own thread, so a slow tick doesn't hold up the frame. What you see is one frame later, or more while ticks are slow. Starts as Project Settings > Plugins > PurrNet Cheetah > Separate Thread. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	void SetSeparateThread(bool bOn);

	/** Whether the simulation runs on its own thread: SetSeparateThread changes it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	bool GetSeparateThread() const;

	/** Turns the desync check on or off for this match: Project Settings > Plugins > PurrNet Cheetah > Desync Check says what it does, and starts every match with it. Does nothing in a Shipping game. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Debug")
	void SetDesyncCheck(bool bOn);

	/**
	 * Saves the match to bytes that LoadCheckpoint goes on from: a Continue button's, kept in a USaveGame. Only the machine
	 * that runs the match's server can. False where it can't be, and Message has why.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Save")
	bool SaveCheckpoint(TArray<uint8>& Bytes, FString& Message);

	/**
	 * Ends this match for the saved one, on this machine, with this player as the one who saved it. Fields are matched by name
	 * where the game changed since, and Message has what was dropped. False where it isn't a checkpoint of this game's, Message has
	 * why, and the match goes on.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Save")
	bool LoadCheckpoint(const TArray<uint8>& Bytes, FString& Message);
	/** Lost: what changed code couldn't keep of it, empty for nothing. */
	bool LoadCheckpoint(const TArray<uint8>& Bytes, FString& Message, FString& Lost);

	/** This machine left a match, was sent out of it, or failed to join one. */
	UPROPERTY(BlueprintAssignable, Category = "Cheetah|Session")
	FPurrDisconnected OnDisconnected;

	/** This machine is in a match, its own or another's. GetPlayers has who is there. */
	UPROPERTY(BlueprintAssignable, Category = "Cheetah|Session")
	FPurrConnected OnConnected;

	/** The code others join the match with. Empty once it is closed, or this machine left. */
	UPROPERTY(BlueprintAssignable, Category = "Cheetah|Session")
	FPurrRoomChanged OnRoomChanged;

	/** Another player is in the match. Those who were there before this machine are in GetPlayers. */
	UPROPERTY(BlueprintAssignable, Category = "Cheetah|Session")
	FPurrPlayerChanged OnPlayerJoined;

	/** Another player left the match. */
	UPROPERTY(BlueprintAssignable, Category = "Cheetah|Session")
	FPurrPlayerChanged OnPlayerLeft;

	/** The match went to another host: bServer says if that is this machine. A Consensus room has no host. */
	UPROPERTY(BlueprintAssignable, Category = "Cheetah|Session")
	FPurrHostChanged OnHostChanged;

	/**
	 * Calls Heard for each packet of a type that another player's machine sends this one: Subscribe<FVoiceFrame>(this, &UVoice::Heard),
	 * with void Heard(FPlayerID Sender, const FVoiceFrame& Frame). It goes on from match to match, until Unsubscribe or until Object
	 * is gone. Heard may be a lambda that takes the same, too.
	 */
	template <typename TPacket, typename TObject, typename THeard>
	void Subscribe(TObject* Object, THeard Heard)
	{
		static_assert(std::is_base_of_v<UObject, TObject>, "Subscribe takes the UObject that hears it, an Actor, a component or a widget: Subscribe<FVoiceFrame>(this, &UVoice::Heard)");
		if constexpr (std::is_member_function_pointer_v<THeard>)
		{
			static_assert(std::is_invocable_v<THeard, TObject*, FPlayerID, const TPacket&>, "What hears a packet takes who sent it and the packet: void Heard(FPlayerID Sender, const FVoiceFrame& Frame)");
		}
		else
		{
			static_assert(std::is_invocable_v<THeard, FPlayerID, const TPacket&>, "What hears a packet takes who sent it and the packet: [this](FPlayerID Sender, const FVoiceFrame& Frame) { }");
		}
		HearPackets(PacketType<TPacket>(), MakeShared<Purr::TPacketHearer<TPacket, TObject, THeard>>(Object, MoveTemp(Heard)));
	}

	/** Heard no longer hears that type. */
	template <typename TPacket, typename TObject, typename THeard>
	void Unsubscribe(TObject* Object, THeard Heard)
	{
		static_assert(std::is_member_function_pointer_v<THeard>, "Unsubscribe takes the method Subscribe had. For a lambda, leave it out: Unsubscribe<FVoiceFrame>(this) stops all of this object's");
		ForgetPackets(PacketType<TPacket>(), Object, Purr::TypeText<THeard>(), &Heard);
	}
	/** Nothing of Object's hears that type any longer. */
	template <typename TPacket>
	void Unsubscribe(const UObject* Object) { ForgetPackets(PacketType<TPacket>(), Object, nullptr, nullptr); }

	/**
	 * Sends a packet to every other player's machine, whose Subscribe hears it: what a voice chat, a cursor or an add-on tells them
	 * outside the match. It's sent once and may be lost, and no replay has it. At most 512 bytes, and 60 a second of each type.
	 * False where it wasn't sent, and the Output Log says why. For this machine's own code, on the game's thread.
	 */
	template <typename TPacket>
	bool SendPacket(const TPacket& Packet) { return SendPacketOf(PacketType<TPacket>(), &Packet, nullptr); }
	/** Sends a packet to one player's machine, whose Subscribe hears it. */
	template <typename TPacket>
	bool SendPacket(const TPacket& Packet, FPlayerID Player)
	{
		const TConstArrayView<FPlayerID> To = MakeArrayView(&Player, 1);
		return SendPacketOf(PacketType<TPacket>(), &Packet, &To);
	}
	/** Sends a packet to these players' machines, such as a team's. An empty list sends it to nobody. */
	template <typename TPacket>
	bool SendPacket(const TPacket& Packet, TConstArrayView<FPlayerID> Players) { return SendPacketOf(PacketType<TPacket>(), &Packet, &Players); }

	// The same for a packet known by its UScriptStruct. Players: null for everyone else
	bool SendPacketOf(const UScriptStruct& Struct, const void* Packet, const TConstArrayView<FPlayerID>* Players);
	void HearPackets(const UScriptStruct& Struct, const TSharedRef<Purr::FPacketHearer>& Hearer);
	void ForgetPackets(const UScriptStruct& Struct, const UObject* Object, const ANSICHAR* Kind, const void* Method);
	/** Sets a pointer to what shows that entity here: null where none does, or it's of another class. */
	void PointAt(const FProperty& Property, void* To, const FPurrEntity& Entity) const;

	/** Whether the entity is this machine's player's. */
	bool IsMine(const FPurrEntity& Entity) const;

	/** This frame's entities that have the component. */
	TArray<FPurrEntity> FindAll(const ANSICHAR* Component) const;

	/** The Actor shows the entity: it has the entity's place, until the entity or the Actor goes. A place that other code
	 *  gives it stands until the match moves the entity. */
	void Show(const FPurrEntity& Entity, AActor* Actor);

	/** Where the entity is in the world, in Unreal's units. False where it's gone or has no place. */
	bool GetPlace(const FPurrEntity& Entity, FTransform& OutPlace) const;

	/** A component's field of an entity, as plain bytes of T's size. False where it isn't there or isn't T's size. */
	template <typename T>
	bool Read(const FPurrEntity& Entity, const ANSICHAR* Component, const ANSICHAR* Field, T& Out) const
	{
		static_assert(std::is_trivially_copyable_v<T>, "A field is read as plain bytes: a number, a bool or a struct of them");
		return ReadBytes(Entity, Component, Field, &Out, sizeof(T));
	}

	/** Visit a field once for all matching entities, including those without Actors. Use the rows only inside Visit. */
	template <typename T, typename Visitor>
	bool Read(const ANSICHAR* Component, const ANSICHAR* Field, Visitor&& Visit) const
	{
		static_assert(std::is_trivially_copyable_v<T>, "Read a plain value matching the field's layout");
		TPurrColumn<T> Column(ViewFrame);
		if (!ColumnBytes(Component, Field, sizeof(T), Column.Data, Column.Count, Column.Stride)) return false;
		Visit(static_cast<const TPurrColumn<T>&>(Column));
		return true;
	}

	/** Reuse the array's capacity. Return the number of values, or INDEX_NONE for an invalid field or size. */
	template <typename T>
	int32 CopyTo(const ANSICHAR* Component, const ANSICHAR* Field, TArray<T>& Out) const
	{
		static_assert(std::is_trivially_copyable_v<T>, "Copy a plain value matching the field's layout");
		const uint8* Data = nullptr;
		int32 Count = 0;
		uint32 Stride = 0;
		if (!ColumnBytes(Component, Field, sizeof(T), Data, Count, Stride)) return INDEX_NONE;
		Out.SetNumUninitialized(Count, EAllowShrinking::No);
		if (Count && Stride == sizeof(T)) FMemory::Memcpy(Out.GetData(), Data, SIZE_T(Count) * sizeof(T));
		else for (int32 I = 0; I < Count; ++I)
		{
			FMemory::Memcpy(Out.GetData() + I, Data + SIZE_T(I) * Stride, sizeof(T));
		}
		return Count;
	}

	/** What the Blueprint node Copy Match Field does, for a UPROPERTY of a class or of its Actors' component, or their place. INDEX_NONE where it can't: Why. */
	int32 CopyField(const UClass& Class, const UClass* Component, FName Field, const FArrayProperty& Into, void* To, FString& Why) const;

	/** Match::Result's, for this game instance's match: as its last frame shows it, or as one starts where there's none. */
	void* Result(const UScriptStruct& Struct);
	/** Copies the match's result into a struct of its type. False where the match has none of it, as one starts, and Why where it never will. */
	bool CopyResult(const UScriptStruct& Struct, void* Into, FString& Why) const;

	/** Whose devices the match reads: null for the game instance's first local player. */
	void UseInputOf(APlayerController* Player) { InputOf = Player; }

	/** Session::SetInput's, for this game instance's match, or its next where none runs. */
	bool SetInput(const UScriptStruct& Struct, const void* Value);

	/** Steps the match by hand, for a test or a program with no world to tick it. */
	void Advance(float DeltaSeconds);
	void ShowFrame(bool bRead, double Began); // What the match's frame made

	/** The Actor that shows an entity of a simulated class. Null where none does. */
	ASimulatedActor* GetActor(const FPurrEntity& Entity) const;
	/** The Actor that shows an entity, or the one the entity is a part of the body of: a second shape of it, or a wheel. Null where none does. */
	ASimulatedActor* GetActorWith(const FPurrEntity& Entity) const;
	/** The entity a level's Actor shows, a simulated one or one simulated code points at. None: the match hasn't it. */
	FPurrEntity GetEntityOf(const AActor* Actor) const;

	/** Sends a command, as ASimulatedActor::SendCommand does, by the name it has in Purr. False, and Why says what's wrong. */
	bool Command(const FPurrEntity& Entity, const FString& Name, TConstArrayView<Purr::FArgument> Arguments, FString& Why);

	// Time travel, for a debugger: the editor's Time Travel window calls these

	/** Keeps the last Seconds of ticks to show again, and records the match. 0 for none. */
	void KeepTicks(float Seconds);
	FPurrTravel GetTravel() const;
	/** Stops at the latest tick, or goes on from it. Others in the match play on. */
	bool SetPaused(bool bPaused);
	bool StepTick();
	bool ShowTick(int32 Tick);
	/** The match goes on from the tick shown, for every player. */
	bool ContinueFromHere();
	/** Writes the match from its start to a .purrrec. */
	bool SaveRecording(const FString& File);
	bool Replay(const FString& File, FString& Why);
	void EndReplay();
	/** Gives the match what a UPROPERTY of a simulated Actor or its component holds now, or where its root is. False, and Why says what's wrong: empty for what isn't the match's. */
	bool Change(UObject& Of, const FProperty& Property, FString& Why);
#if WITH_EDITOR
	/** Keeps the settings of an Actor's Purr Body and its Purr Wheels as the match has them, for its Details. */
	void Inspect(AActor& Actor);
	/** Why this machine can't change the match now, empty where it can: it runs the match, or is in a Consensus room of editors alone. */
	FString WhyFixed() const;
	/** Whether a change of it in Details does something: the match's where it can be changed, and this machine's own. */
	bool CanEdit(const UObject& Of, const FProperty& Property) const;
#endif
	/** How long every match keeps its ticks from its start. The editor sets it. */
	static float KeepSeconds;

	// What SetCorrectionSmoothing was last given, which later matches of this subsystem start with too
	TOptional<float> CorrectionSmoothing;

	// What SetLateJoiners and SetLateJoinLimit were last given, the same
	TOptional<EPurrLateJoiners> LateJoiners;
	TOptional<int32> LateJoinLimit;
	void SayLateJoin();

	// As SetSeparateThread was last given
	TOptional<bool> SeparateThread;
	bool bStepping = false; // A frame of the match runs on the simulation's own thread
	float Owed = 0;         // Seconds since the last one began

	/** Whether matches time their systems and views: the editor's Profiler window sets it. */
	static bool bProfiled;
	/** What was timed in the last Seconds, or since ClearProfile for 0. Whether Out has other numbers than it had. */
	bool ReadProfile(float Seconds, FPurrProfile& Out) const;
	void ClearProfile();
	/** Milliseconds of Unreal's frame spent in the match, and then on the Actors that show it: the average of the last frames timed. */
	FVector2D ProfiledFrame() const;
	/** For the editor's Match window. */
	FPurrStatus ReadStatus() const;
	/** Empty for nothing to say. */
	FString Words(EPurrWords Of) const;

	/**
	 * Registers a build with the project a Consensus room is of, for a match whose room waits for it: the editor's to set,
	 * null in a packaged game. Build is its simulation's ID, and Then takes why it couldn't be, or nothing.
	 */
	static TFunction<void(const FString& Project, const FString& Build, int32 Players, TFunction<void(const FString& Why)> Then)> Register;

	/**
	 * Builds the match of a level that Play opens and that isn't the one it was pressed in, as a menu's Open Level does, into
	 * the folder of LevelFile: the editor's to set, null in a game. False where it couldn't be, which the Output Log says.
	 */
	static TFunction<bool(const FString& Level)> BuildLevel;

	/** Hears of each match this machine starts, opens or joins in Play, before its first frame. bAlone: one of its own that it didn't open. The editor's to set, null in a game. */
	static TFunction<void(UPurrMatch& Match, bool bAlone)> Starting;

	/** Who follows the matches of this process: the editor's to set, null in a game. */
	static IPurrEdits* Edits;
	/** Who runs the project's dedicated server beside Play: the editor's to set, null in a game. */
	static IPurrLocalServer* LocalServer;
	/** A line of `purr edits` for the match. False for one that's the editor's. */
	bool EditsTake(const char* Line);

	/** The level the editor's build was made of, written beside it. */
	static FString LevelFile();

	/** Whether that is the build compiled as a packaged game's is, in a folder of its own: the editor's to set. */
	static bool bOptimized;

	/** The folder of the build the match runs, or ran last. */
	const FString& GetBuildFolder() const { return MatchFolder; }

	/** The folder of a packaged game that has a folder for each level's build, by StagedName. */
	static FString StagedFolder();

	/** A level's folder there. Level: its package, as /Game/Maps/Arena. */
	static FString StagedName(const FString& Level);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override { Advance(DeltaSeconds); }
	virtual TStatId GetStatId() const override;
	virtual ETickableTickType GetTickableTickType() const override;
	virtual bool IsTickable() const override { return Match || Early.IsSet(); }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	// Who joins a dedicated server's matches, which has no Unreal in it: the project's authenticator with no match here, each
	// player's answer given to Answers. False where there's none to make, which the Output Log says
	using FAnswers = TFunction<void(uint64 Player, const FString& Account, const FString* Message)>;
	bool CheckFor(FAnswers Answers);
	void CheckPlayer(uint64 Player, TConstArrayView<uint8> Payload);

	// UMatchAuthenticator's answers. With no payload or account and no message either, the check is broken: purr has words for it
	bool IsCheckedBy(const UMatchAuthenticator* One) const { return (Match || Checks) && Authenticator == One; }
	void Prove(const FString* Payload, const FString* Message);
	void Answer(uint64 Player, const FString& Account, const FString* Message);

private:
	template <typename TPacket>
	static const UScriptStruct& PacketType()
	{
		static_assert(std::is_base_of_v<FMatchPacket, TPacket>, "A packet is a USTRUCT that derives from FMatchPacket: USTRUCT(BlueprintType) struct FVoiceFrame : public FMatchPacket");
		return *TPacket::StaticStruct();
	}
	TSharedPtr<class FPurrPackets> Packets; // Who hears which, from the subsystem's start to its end
	bool bProfiling = false; // This match was told to
	TArray<FVector2D> ProfiledFrames; // The last ones, from ProfiledNext round
	int32 ProfiledNext = 0;
	uint64 ViewFrame = 0;
	bool ColumnBytes(const ANSICHAR* Component, const ANSICHAR* Field, uint32 Size, const uint8*& Data, int32& Count, uint32& Stride) const;
	void Authenticate();
	bool MakeAuthenticator();
	void RegisterBuild();
	void FollowEdits();
	bool bEdits = false; // Edits follows this match
	void Begin(UWorld* World);
	// The game of a level, in no match yet
	bool Load(const FString& Folder);
	bool LoadLevel(const FString& Level, UWorld& World, bool bHas);
	bool IsMenu() const;
	purr_unreal_status StatusNow() const;
	// What is asked of the session, and who hears how that went
	struct FAsked
	{
		int32 What = 0;
		FString Text;
		int32 Number = 0;
		FPurrSessionDone Done = FPurrSessionDone();
		FString Level = FString(); // Which takes this one's place, once it went well
		float Waited = 0;          // With no level on its way
	};
	bool Ask(const FAsked& Asked);
	bool Ask(int32 What, const FString& Text = FString(), int32 Number = 0) { return Ask(FAsked{ What, Text, Number }); }
	TArray<TPair<uint32, FPurrSessionDone>> Awaited; // By their requests' numbers
	uint32 LastAsk = 0;                              // The last Open's, Join's or ConnectTo's
	FPurrSessionDone TakeAwaited(uint32 Request);
	void TellAwaited(const TCHAR* Why);
	void HearSession(const purr_unreal_api& Api);
	void CountMatch();
	bool bCounted = false; // The match this machine is in was
	// Start, Open, Join or ConnectTo asked for before the level whose match it is of: the last of them, for that match's start
	TOptional<FAsked> Early;
	bool ForgetEarly();
	// ...and asked for with that level's name: its match runs under this level, which shows none of it till it's known how
	// that went. Then the level opens, or this one stays with no match
	bool AskUnder(FAsked Asked);
	enum class EUnder : uint8 { None, Asks, Enters };
	EUnder Under = EUnder::None;
	uint32 UnderAsk = 0;       // That request's number
	bool bOtherBuilt = false;  // The editor's build is that level's, not this one's
	static FAsked TestRoomAsked();
	void AskByFlags();
	void RunServer(bool bJoins);
	void FollowServer();
	enum class EServer : uint8 { None, Joined, Watched, JoinedAgain, WatchedAgain };
	EServer Server = EServer::None; // LocalServer runs this level's: whether this game joins it too, and whether it's to be built again
	void WaitEarly(float DeltaSeconds);
	bool IsTravelling() const;
	void SayOpening(const purr_unreal_api& Api);
	bool ReadBytes(const FPurrEntity& Entity, const ANSICHAR* Component, const ANSICHAR* Field, void* Out, uint32 Size) const;
	bool PlaceOfRow(uint32 Row, FTransform& OutPlace) const;

#if !UE_BUILD_SHIPPING
	FString ConsoleFolder;
	TMap<FString, TWeakObjectPtr<UFunction>> LocalCommands;
	void RegisterLocalCommands();
	FString InvokeLocal(const FString& Request, bool& bSuccess);
	void RegisterConsole();
	void UnregisterConsole();
	bool ConsoleShortcuts(const APlayerController* Player, purr_unreal_input& Devices); // False: one of them stopped the match
	void IndexShortcuts(const FString& Saved);
	TArray<int32> BoundKeys;
	uint64 ConsoleBuild = 0;
	TArray<FString> ConsoleNames;
#endif
	purr_unreal_match* Match = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMatchAuthenticator> Authenticator; // This match's, where the project names one
	bool bChecksJoins = false; // It names one, which may have failed to load: then nobody joins
	FAnswers Checks;           // A dedicated server's, in place of a match
	FString Registering;       // The build the editor was asked to register, until it answers
	TSharedPtr<FPurrInput> Input;
	TMap<FString, TSharedPtr<FPurrGiven>> Given; // The player's inputs that the game's own code sets, by their names, once it has
	TSharedPtr<FPurrMirror> Mirror;
	TSharedPtr<class FPurrResult> Results; // What the game's own code read of the match's result, once it has
#if WITH_EDITOR
	TArray<TWeakObjectPtr<UActorComponent>> Inspected; // Bodies and wheels a Details panel has shown
#endif
	// The levels simulated code opens, by their number in the match: 0 is the one it began in
	TArray<FString> Levels;
	void ReadLevels();
	uint64 LevelsOf = 0;       // The build they're of
	bool bOpensLevels = false; // Its simulated code opens one, or its own again
	FString MatchFolder;       // The match's
	TWeakObjectPtr<UWorld> StartedIn;
	FPurrEntity LevelShown;    // The scene of the match whose level Unreal has, and that level's number
	int32 LevelNumber = 0;
	uint16 LevelMatch = 0;     // ...and which match that was
	bool bLevelSeen = false;
	bool bStartHeld = false;   // The next frame starts a match, which SayOpening tells where
	FString Opening;           // The level Unreal is opening for the match, until it's there
	FString Sought;            // That level still, once another came in its place
	bool FollowLevel(const purr_unreal_api& Api);
	// The levels simulated code streams, by their number in the match: 0 is none
	TArray<FString> Streams;
	struct FStreamed
	{
		TWeakObjectPtr<ULevelStreamingDynamic> Level;
		FPurrEntity Scene; // The match's that it shows
		bool bShown = false; // Its Actors are the mirror's
		bool bMissing = false; // The project has no such level, which was said once
	};
	TMap<int32, FStreamed> StreamsLoaded; // Those Unreal has, or is loading, for the match
	void FollowStreams(const purr_unreal_api& Api);
	TWeakObjectPtr<APlayerController> InputOf;
	uint32 RowOf(const FPurrEntity& Entity) const; // In this frame, or PURR_UNREAL_NONE
	struct FShown
	{
		TWeakObjectPtr<AActor> Actor;
		FTransform Place; // Where the match last had it...
		bool bPlaced = false; // ...once it has been put there
	};
	TMap<FPurrEntity, FShown> Shown; // By Show
	FString Said; // The last problem, said once while it lasts
};
