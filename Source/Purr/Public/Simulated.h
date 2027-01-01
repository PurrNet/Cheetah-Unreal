#pragma once

#include "CoreMinimal.h"
#include "AI/Navigation/NavAreaBase.h"
#include "AI/Navigation/NavLinkDefinition.h"
#include "AI/Navigation/NavigationAvoidanceTypes.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "NavAreas/NavArea_Null.h"
#include <coroutine>
#include <tuple>
#include <utility>
#include "Simulated.generated.h"

class ASimulatedActor;
class UCurveBase;
class UDataAsset;
class UDataTable;
class UInputAction;
class UPurrWheelComponent;
struct FRichCurve;
struct FRuntimeFloatCurve;
struct FRuntimeVectorCurve;
struct FRuntimeCurveLinearColor;

namespace Purr
{
	/** Says that a call is only for simulated code. */
	PURR_API void OnlySimulated(const TCHAR* What);

	/** ...and that what it gives is nothing. Never inlined: the compiler would see a 0 there and refuse `Way / Match::DeltaTime()` as a divide by it (C4723). */
	template <typename T>
	FORCENOINLINE T Outside(const TCHAR* What)
	{
		OnlySimulated(What);
		return T();
	}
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
 * What a packet derives from: what one player's machine tells others' outside the match, as a voice chat's sound. It may be
 * lost, so nothing in the match may hang on it. Its UPROPERTYs are sent, but for Transient ones: 512 bytes at most.
 *
 *   USTRUCT(BlueprintType) struct FVoiceFrame : public FMatchPacket { GENERATED_BODY()  UPROPERTY() TArray<uint8> Data; };
 *   Match->Subscribe<FVoiceFrame>(this, &UVoice::Heard);     // In BeginPlay: void Heard(FPlayerID Sender, const FVoiceFrame& Frame)
 *   Match->SendPacket(Frame);                                // To everyone else, or to a player or a TArray of them
 *
 * Match is this machine's own: GetGameInstance()->GetSubsystem<UPurrMatch>() (PurrMatch.h). Simulated code sends events.
 */
USTRUCT(BlueprintType)
struct FMatchPacket
{
	GENERATED_BODY()
};

/**
 * What the game's own input derives from: what its player does, as this machine's code says it, where devices alone don't,
 * such as the way the camera looks. A game has one.
 *
 *   USTRUCT() struct FAim : public FMatchInput { GENERATED_BODY()  UPROPERTY() float Yaw = 0; };
 *   Session::SetInput(Aim);                          // In Tick, or wherever it's known
 *   SIMULATE(WithOwner) void Move(const FAim& In);   // In the match, on every machine
 *
 * Each UPROPERTY is sent each tick: numbers, bool, enums, vectors, rotators, players, pointers to simulated Actors and structs
 * of those. A member without one stays on this machine.
 *
 * What happened since the last frame, such as how far the mouse moved or a tap, is a UPROPERTY(meta = (Accumulate)): each
 * Session::SetInput adds to it, the next tick takes the sum, and the tick after that has zero. So give only this frame's.
 */
USTRUCT()
struct FMatchInput
{
	GENERATED_BODY()
};

/**
 * What the match's result derives from: who won, the scores, how long it took. A game has one. Simulated code sets it, or changes
 * it as the match goes on, and what the tick of Match::Finish() leaves in it is final.
 *
 *   USTRUCT(BlueprintType) struct FRaceResult : public FMatchResult { GENERATED_BODY()  UPROPERTY() FPlayerID Winner; };
 *   Match::Result<FRaceResult>().Winner = OwnerId;   // In simulated code
 *
 * Tick, a widget and other code of this machine's read it by the same line, still after the match. It holds what means something
 * then: players, numbers, bool, text, enums, vectors, and structs, arrays, sets and maps of those. An Actor is gone by then.
 */
USTRUCT()
struct FMatchResult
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

/**
 * Which players are shown something of the match: FAudience::Only(OwnerId). Visibility::Set gives it to an Actor, one of its
 * components or a group. The rest are never sent what it's of. Simulated code's to make and read; keep one in a UPROPERTY.
 */
USTRUCT(BlueprintType)
struct FAudience
{
	GENERATED_BODY()

	/** Every player, those who join later too. */
	static FAudience All() { return FAudience(); }
	static FAudience None() { return FAudience(); }
	static FAudience Only(FPlayerID Player) { return FAudience(); }
	static FAudience From(const TArray<FPlayerID>& Players) { return FAudience(); }

	void Add(FPlayerID Player) { Purr::OnlySimulated(TEXT("FAudience::Add")); }
	void Remove(FPlayerID Player) { Purr::OnlySimulated(TEXT("FAudience::Remove")); }
	PURR_API bool Contains(FPlayerID Player) const;
	PURR_API bool operator==(const FAudience& Other) const;
	bool operator!=(const FAudience& Other) const { return !(*this == Other); }
};

/** An audience several Actors share, by Visibility::CreateGroup: who joins or leaves it is shown or hidden all of them. Keep it in a UPROPERTY. */
USTRUCT(BlueprintType)
struct FVisibilityGroup
{
	GENERATED_BODY()
};

/**
 * What a player sees, as their machine said with its input: FPlayerCamera::Of(Player), in simulated code. An Actor keeps
 * what it needs of one (its Location, a way to look), not the whole.
 */
USTRUCT(BlueprintType)
struct FPlayerCamera
{
	GENERATED_BODY()

	/** Where it is in the world. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah") FVector Location = FVector::ZeroVector;
	/** The way it looks. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah") FRotator Rotation = FRotator::ZeroRotator;
	/** Across, in degrees. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah") float FOV = 0;
	/** Its width over its height. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah") float AspectRatio = 0;
	/** How far ahead of it what it sees begins. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah") float NearClipPlane = 0;
	/** Of one with perspective, which has none in Unreal, as far as can be said: 2000 km. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah") float FarClipPlane = 0;
	/** Whether it has no perspective. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah") bool bOrthographic = false;
	/** What one with no perspective sees across. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah") float OrthoWidth = 0;

	static FPlayerCamera Of(FPlayerID Player) { return Purr::Outside<FPlayerCamera>(TEXT("FPlayerCamera::Of")); }
};

/**
 * Where something tracked in the real world is and how it's turned (a headset, a hand, a phone), as a UPROPERTY of your
 * FMatchInput. It's sent in small steps, a tenth of a millimetre unless meta = (Precision = 0.001) says coarser, in metres
 * from 0.0001 to 0.1. On a bad connection it stays where it was last known, and other players' follow their motion for a
 * moment. Set it from the tracked component's relative transform, so it's relative to the play area:
 *
 *   Rig.LeftHand = FTrackedTransform(LeftController->GetRelativeTransform());
 */
USTRUCT(BlueprintType)
struct FTrackedTransform
{
	GENERATED_BODY()

	/** Where it is, from the middle of the play area. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") FVector Location = FVector::ZeroVector;
	/** How it's turned in the play area. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") FQuat Rotation = FQuat::Identity;

	FTrackedTransform() {}
	FTrackedTransform(const FVector& At, const FQuat& Turn) : Location(At), Rotation(Turn) {}
	FTrackedTransform(const FVector& At, const FRotator& Turn) : Location(At), Rotation(Turn.Quaternion()) {}
	explicit FTrackedTransform(const FTransform& From) : Location(From.GetLocation()), Rotation(From.GetRotation()) {}
};

/** Who a trace or an overlap of the match's passes by: an Actor, {this, Mate}, a TArray of Actors, or nullptr. */
struct FActorsToIgnore
{
	FActorsToIgnore() {}
	FActorsToIgnore(TYPE_OF_NULLPTR) {}
	FActorsToIgnore(const AActor* Actor) {}
	FActorsToIgnore(std::initializer_list<const AActor*> Actors) {}
	template <typename T> FActorsToIgnore(const TObjectPtr<T>& Actor) : FActorsToIgnore(static_cast<const AActor*>(Actor.Get())) {}
	template <typename T> FActorsToIgnore(const TArray<T>& Actors) {}
};

/**
 * The match's collision as a player saw it: FMatchRewind Past; if (Match::Rewind(Past) && Past.LineTrace(Hit, From, To, this)) ...
 * Its traces and overlaps are Match's own. What has a Purr Body with Rewind ticked is where it was, and the rest where it
 * is now.
 */
USTRUCT(BlueprintType)
struct FMatchRewind
{
	GENERATED_BODY()

	bool LineTrace(FHitResult& Hit, const FVector& Start, const FVector& End, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility) const { return Purr::Outside<bool>(TEXT("FMatchRewind::LineTrace")); }
	bool SphereTrace(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility) const { return Purr::Outside<bool>(TEXT("FMatchRewind::SphereTrace")); }
	bool BoxTrace(FHitResult& Hit, const FVector& Start, const FVector& End, const FVector& HalfSize, const FRotator& Orientation, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility) const { return Purr::Outside<bool>(TEXT("FMatchRewind::BoxTrace")); }
	bool CapsuleTrace(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, float HalfHeight, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility) const { return Purr::Outside<bool>(TEXT("FMatchRewind::CapsuleTrace")); }
	bool LineTraceMulti(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility) const { return Purr::Outside<bool>(TEXT("FMatchRewind::LineTraceMulti")); }
	bool SphereTraceMulti(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, float Radius, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility) const { return Purr::Outside<bool>(TEXT("FMatchRewind::SphereTraceMulti")); }
	bool BoxTraceMulti(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, const FVector& HalfSize, const FRotator& Orientation, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility) const { return Purr::Outside<bool>(TEXT("FMatchRewind::BoxTraceMulti")); }
	bool CapsuleTraceMulti(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, float Radius, float HalfHeight, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility) const { return Purr::Outside<bool>(TEXT("FMatchRewind::CapsuleTraceMulti")); }
	bool LineTraceForObjects(FHitResult& Hit, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::LineTraceForObjects")); }
	bool SphereTraceForObjects(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::SphereTraceForObjects")); }
	bool BoxTraceForObjects(FHitResult& Hit, const FVector& Start, const FVector& End, const FVector& HalfSize, const FRotator& Orientation, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::BoxTraceForObjects")); }
	bool CapsuleTraceForObjects(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, float HalfHeight, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::CapsuleTraceForObjects")); }
	bool LineTraceMultiForObjects(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::LineTraceMultiForObjects")); }
	bool SphereTraceMultiForObjects(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, float Radius, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::SphereTraceMultiForObjects")); }
	bool BoxTraceMultiForObjects(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, const FVector& HalfSize, const FRotator& Orientation, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::BoxTraceMultiForObjects")); }
	bool CapsuleTraceMultiForObjects(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, float Radius, float HalfHeight, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::CapsuleTraceMultiForObjects")); }
	template <typename T> bool SphereOverlapActors(TArray<T>& Found, const FVector& Location, float Radius, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::SphereOverlapActors")); }
	template <typename T> bool BoxOverlapActors(TArray<T>& Found, const FVector& Location, const FVector& Extent, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::BoxOverlapActors")); }
	template <typename T> bool CapsuleOverlapActors(TArray<T>& Found, const FVector& Location, float Radius, float HalfHeight, const FActorsToIgnore& Ignore = nullptr) const { return Purr::Outside<bool>(TEXT("FMatchRewind::CapsuleOverlapActors")); }
};

/** What FMatchNavMesh::FindPath found. */
UENUM(BlueprintType)
enum class EPathStatus : uint8
{
	/** From the start to the end. */
	Complete,
	/** The end can't be reached: the path is to the nearest point to it that can. */
	Partial,
	/** There's no ground to walk on, or a point that isn't a number. */
	Invalid
};

/**
 * A mesh made in simulated code, the same to the bit on every machine: Ground.AddGrid(FVector::ZeroVector, FVector2D(1600, 1600), FIntPoint(8, 8), Heights).
 * Body->SetMesh(Ground) makes it what the match stands on, and FMatchNavMesh::FromMesh(Ground) what its AI walks over. Keep it in a UPROPERTY, and
 * Tick draws it from its Vertices, its GetTriangles(), Normals and UVs.
 */
USTRUCT(BlueprintType)
struct FMatchMesh
{
	GENERATED_BODY()

	/** The points its triangles are made of. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") TArray<FVector> Vertices;
	/** Its triangles, three a triangle, as the match has them: each faces the way of the cross product of its first side and its second. GetTriangles() is Unreal's order. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") TArray<int32> Indices;
	/** One a vertex, or none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") TArray<FVector> Normals;
	/** One a vertex, or none: along U, and in W, 1 or -1, which way V goes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") TArray<FVector4> Tangents;
	/** One a vertex, or none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") TArray<FVector2D> UVs;

	int32 TriangleCount() const { return Indices.Num() / 3; }
	/** Whether every index is a vertex's, every point a number, and every list is one a vertex or empty. */
	PURR_API bool IsValid() const;
	/** The smallest box around it. Its IsValid is 0 for a mesh with no vertex. */
	FBox GetBounds() const { return FBox(Vertices); }
	/** Its Indices in the order Unreal draws them, for a Procedural Mesh Component's Triangles. This machine's code only. */
	PURR_API TArray<int32> GetTriangles() const;

	void Clear() { Purr::OnlySimulated(TEXT("FMatchMesh::Clear")); }
	/** False, and nothing is added, for a size below 0. So are the shapes below, and past 1,024 of what they're cut into. */
	bool AddBox(const FVector& Center, const FVector& Size) { return Purr::Outside<bool>(TEXT("FMatchMesh::AddBox")); }
	/** Flat ground cut into Cells each way, or a hill where Heights has one for each corner, (X + 1) * (Y + 1) of them, a row along X, then the next along Y. */
	bool AddGrid(const FVector& Center, const FVector2D& Size, const FIntPoint& Cells, const TArray<float>& Heights = TArray<float>()) { return Purr::Outside<bool>(TEXT("FMatchMesh::AddGrid")); }
	bool AddSphere(const FVector& Center, float Radius, int32 Segments, int32 Rings) { return Purr::Outside<bool>(TEXT("FMatchMesh::AddSphere")); }
	/** Upright, along Z. */
	bool AddCylinder(const FVector& Center, float Radius, float Height, int32 Segments) { return Purr::Outside<bool>(TEXT("FMatchMesh::AddCylinder")); }
	void Append(const FMatchMesh& Other) { Purr::OnlySimulated(TEXT("FMatchMesh::Append")); }
	/** Every vertex scaled, then turned, then moved. */
	void Transform(const FVector& Offset, const FQuat& Rotation, const FVector& Scale = FVector(1)) { Purr::OnlySimulated(TEXT("FMatchMesh::Transform")); }
	void Transform(const FVector& Offset, const FRotator& Rotation, const FVector& Scale = FVector(1)) { Purr::OnlySimulated(TEXT("FMatchMesh::Transform")); }
	/** Vertices nearer than Tolerance, with the same normal and UV, made one. Gives how many went. */
	int32 Weld(float Tolerance) { return Purr::Outside<int32>(TEXT("FMatchMesh::Weld")); }
	/** Each triangle and normal turned over. */
	void FlipWinding() { Purr::OnlySimulated(TEXT("FMatchMesh::FlipWinding")); }
	void RecalculateNormals() { Purr::OnlySimulated(TEXT("FMatchMesh::RecalculateNormals")); }
	/** From its UVs and Normals: false, and nothing changed, without both. */
	bool RecalculateTangents() { return Purr::Outside<bool>(TEXT("FMatchMesh::RecalculateTangents")); }
};

/**
 * What the match's AI walks over: Nav = FMatchNavMesh::FromMesh(Ground), then Nav.FindPath(From, To, Corners). Every machine gets the same path, to the
 * bit. Keep it in a UPROPERTY. An AreaMask has a bit for each area it may walk, and -1 is every one.
 */
USTRUCT(BlueprintType)
struct FMatchNavMesh
{
	GENERATED_BODY()

	/** Each triangle's area, 0 to 31, or none for all 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") TArray<int32> Areas;
	/** What a meter costs in each area, 1 or more, or none for all 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") TArray<float> Costs;

	/** Its triangles are the mesh's, which face up. */
	static FMatchNavMesh FromMesh(const FMatchMesh& Mesh) { return Purr::Outside<FMatchNavMesh>(TEXT("FMatchNavMesh::FromMesh")); }
	int32 TriangleCount() const { return Purr::Outside<int32>(TEXT("FMatchNavMesh::TriangleCount")); }
	/** Fills Corners with the points to walk to in turn, the start's and the end's included, each on the ground. */
	EPathStatus FindPath(const FVector& From, const FVector& To, TArray<FVector>& Corners, int32 AreaMask = -1) const { return Purr::Outside<EPathStatus>(TEXT("FMatchNavMesh::FindPath")); }
	/** The point of the ground nearest Point, and the triangle it's on, -1 for no ground. */
	int32 Nearest(const FVector& Point, FVector& OnSurface, int32 AreaMask = -1) const { return Purr::Outside<int32>(TEXT("FMatchNavMesh::Nearest")); }
	/** Whether the ground ends on the way from From straight to To. Hit is where, or To. */
	bool Raycast(const FVector& From, const FVector& To, FVector& Hit, int32 AreaMask = -1) const { return Purr::Outside<bool>(TEXT("FMatchNavMesh::Raycast")); }
};

/** The ground made for one of the project's agents, by its name in Project Settings > Navigation System: FMatchNavigation::For(TEXT("Large")). Keep it in a UPROPERTY, or ask it at once. */
USTRUCT(BlueprintType)
struct FMatchNavAgent
{
	GENERATED_BODY()

	/** None is the project's first. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") FName Name;

	/** Fills Corners with the points to walk to in turn, the start's and the end's included, each on the ground. */
	EPathStatus FindPath(const FVector& From, const FVector& To, TArray<FVector>& Corners, int32 AreaMask = -1) const { return Purr::Outside<EPathStatus>(TEXT("FMatchNavigation::FindPath")); }
	/** The point of the ground nearest Point. False for no ground, and it's Point then. */
	bool Nearest(const FVector& Point, FVector& OnGround, int32 AreaMask = -1) const { return Purr::Outside<bool>(TEXT("FMatchNavigation::Nearest")); }
	/** Whether the ground ends on the way from From straight to To. Hit is where, or To. */
	bool Raycast(const FVector& From, const FVector& To, FVector& Hit, int32 AreaMask = -1) const { return Purr::Outside<bool>(TEXT("FMatchNavigation::Raycast")); }
};

/** What an FMatchNavObstacle is like. */
UENUM(BlueprintType)
enum class EMatchNavShape : uint8
{
	Box,
	Sphere,
	Capsule
};

/**
 * What an Actor blocks of the ground from code, in the Actor's own space: FMatchNavObstacle Crate; Crate.BoxExtent = FVector(60, 60, 50);
 * FMatchNavigation::SetObstacle(this, Crate). A component does the same with its Dynamic Obstacle setting or a Nav Modifier beside it.
 */
USTRUCT(BlueprintType)
struct FMatchNavObstacle
{
	GENERATED_BODY()

	/** What is blocked: a box, a ball or a capsule. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") EMatchNavShape Shape = EMatchNavShape::Box;
	/** Half of a Box's size. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah", meta = (EditCondition = "Shape == EMatchNavShape::Box")) FVector BoxExtent = FVector(32);
	/** Of a Sphere. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah", meta = (EditCondition = "Shape == EMatchNavShape::Sphere")) float SphereRadius = 32;
	/** Of a Capsule. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah", meta = (EditCondition = "Shape == EMatchNavShape::Capsule")) float CapsuleRadius = 22;
	/** Half of a Capsule's height, its round ends too. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah", meta = (EditCondition = "Shape == EMatchNavShape::Capsule")) float CapsuleHalfHeight = 44;
	/** Its middle, from where the Actor is. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") FVector Center = FVector::ZeroVector;
	/** What the ground is there: UNavArea_Null is a hole that every path goes round, UNavArea_Obstacle is crossed where there's no other way, and any other costs what that does. With none it blocks nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") TSubclassOf<UNavArea> AreaClass = UNavArea_Null::StaticClass();
	/** Whether the ground under it is blocked too, where those who walk there are too tall for it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cheetah") bool bIncludeAgentHeight = true;
};

/**
 * Paths over the ground that the level's Nav Mesh Bounds Volumes have made in the editor: FMatchNavigation::FindPath(From, To, Corners). There's nothing
 * to add to the level, and every machine gets the same path, to the bit. An AreaMask has a bit for each area it may walk, and -1 is every one.
 */
struct FMatchNavigation
{
	/** Fills Corners with the points to walk to in turn, the start's and the end's included, each on the ground. */
	static EPathStatus FindPath(const FVector& From, const FVector& To, TArray<FVector>& Corners, int32 AreaMask = -1) { return Purr::Outside<EPathStatus>(TEXT("FMatchNavigation::FindPath")); }
	/** The point of the ground nearest Point. False for no ground, and it's Point then. */
	static bool Nearest(const FVector& Point, FVector& OnGround, int32 AreaMask = -1) { return Purr::Outside<bool>(TEXT("FMatchNavigation::Nearest")); }
	/** Whether the ground ends on the way from From straight to To. Hit is where, or To. */
	static bool Raycast(const FVector& From, const FVector& To, FVector& Hit, int32 AreaMask = -1) { return Purr::Outside<bool>(TEXT("FMatchNavigation::Raycast")); }
	/** The ground made for another of the project's agents, by its name in Project Settings > Navigation System. Without it, it's the first's. */
	static FMatchNavAgent For(FName Agent) { return Purr::Outside<FMatchNavAgent>(TEXT("FMatchNavigation::For")); }
	/** The bit an AreaMask has for an area: MaskOf(UNavArea_Road::StaticClass()) for its ground alone, and ~MaskOf(...) for all the rest. */
	static int32 MaskOf(TSubclassOf<UNavAreaBase> Area) { return Purr::Outside<int32>(TEXT("FMatchNavigation::MaskOf")); }
	/**
	 * Gives an Actor ground made in simulated code, in the Actor's own space, from the next tick on: FMatchNavigation::SetGround(this, FMatchNavMesh::FromMesh(Floor)).
	 * It goes where the Actor does and with it, and a Purr Path Following and the calls above walk it as they do the level's. An empty one takes away what it had.
	 * Radius is of those who walk it: what blocks the ground there is passed by that far.
	 */
	static void SetGround(ASimulatedActor* Actor, const FMatchNavMesh& Ground, float Radius = 50) { Purr::OnlySimulated(TEXT("FMatchNavigation::SetGround")); }
	/**
	 * Blocks the ground where an Actor is, as long as it's there: a crate set down, a wall just built. Every path goes round it, and it goes where the Actor does.
	 * An Actor has one, and another takes its place. The level's NavMesh needs its Runtime Generation set to Dynamic Modifiers Only or Dynamic.
	 */
	static void SetObstacle(ASimulatedActor* Actor, const FMatchNavObstacle& Obstacle) { Purr::OnlySimulated(TEXT("FMatchNavigation::SetObstacle")); }
	/** Takes away what SetObstacle gave it. */
	static void RemoveObstacle(ASimulatedActor* Actor) { Purr::OnlySimulated(TEXT("FMatchNavigation::RemoveObstacle")); }
	/**
	 * Gives an Actor links that paths go over from the next tick on, as a Nav Link Proxy's simple ones, in the Actor's own space:
	 * FMatchNavigation::SetLinks(this, { FNavigationLink(FVector(0, 0, 0), FVector(400, 0, -300)) }). They go where the Actor does and
	 * with it. Others take the place of those it was given, and an empty list takes them away.
	 */
	static void SetLinks(ASimulatedActor* Actor, const TArray<FNavigationLink>& Links) { Purr::OnlySimulated(TEXT("FMatchNavigation::SetLinks")); }
};

/** What of an FPurrWay's path is past a link: in the space of the ground there, in meters and with Y up. */
USTRUCT()
struct FPurrLeg
{
	GENERATED_BODY()

	UPROPERTY() TArray<FVector> Corners;
	UPROPERTY() FVector Position = FVector::ZeroVector;
	UPROPERTY() FQuat Rotation = FQuat::Identity;
};

/** The path of an FPurrWay: in the space of the ground it's on, in meters and with Y up. */
USTRUCT()
struct FPurrRoute
{
	GENERATED_BODY()

	UPROPERTY() EPathStatus Status = EPathStatus::Invalid;
	UPROPERTY() TArray<FVector> Corners;
	UPROPERTY() TArray<FPurrLeg> Ahead;
};

/** The link an FPurrWay is on. */
USTRUCT()
struct FPurrOver
{
	GENERATED_BODY()

	UPROPERTY() bool bAny = false;
};

/** The way a Purr Path Following goes, as the match has it: that component's alone. */
USTRUCT()
struct FPurrWay
{
	GENERATED_BODY()

	UPROPERTY() FPurrRoute Route;
	UPROPERTY() FPurrOver Over;
	UPROPERTY() FName Type; // Whose ground it walks
	UPROPERTY() FVector GroundPosition = FVector::ZeroVector;
	UPROPERTY() FQuat GroundRotation = FQuat::Identity;

	/** None is the agent whose ground fits one of this size. */
	void WalksFor(FName Agent, float Radius, float Height) { Purr::OnlySimulated(TEXT("FPurrWay::WalksFor")); }
	void WalksOver(int32 AreaMask) { Purr::OnlySimulated(TEXT("FPurrWay::WalksOver")); }
	void Sends(const FVector& To) { Purr::OnlySimulated(TEXT("FPurrWay::Sends")); }
	/** bStands: it's on the ground, and so not on its way over a link. */
	void SetsOff(bool bAnew, bool bStands) { Purr::OnlySimulated(TEXT("FPurrWay::SetsOff")); }
	/** Takes it on from where its Actor's feet are: false where there's no ground under it, or no way. */
	bool Heads(const FVector& Feet, float Height, float Near, bool bStands) { return Purr::Outside<bool>(TEXT("FPurrWay::Heads")); }
	/** Whether it's between a link's two ends. */
	bool IsOnLink() const { return Over.bAny; }
	/** Has Who hear ON(SmartLinkReached) where it just came to a smart link. Up is from its feet to its own place. */
	void TellsOfLink(AActor* Who, float Up) { Purr::OnlySimulated(TEXT("FPurrWay::TellsOfLink")); }
	/** Whether it knows its way from where it is. */
	bool IsFound() const { return Purr::Outside<bool>(TEXT("FPurrWay::IsFound")); }
	FVector NextPoint() const { return Purr::Outside<FVector>(TEXT("FPurrWay::NextPoint")); }
	FVector LastPoint() const { return Purr::Outside<FVector>(TEXT("FPurrWay::LastPoint")); }
	/** Where it was sent, which goes with the ground it's on. */
	FVector Goal() const { return Purr::Outside<FVector>(TEXT("FPurrWay::Goal")); }
	/** Where it stands, in its ground's own space. */
	FVector StandsAt() const { return Purr::Outside<FVector>(TEXT("FPurrWay::StandsAt")); }
	/** How long its path is past the next point. */
	float LeftPastNext() const { return Purr::Outside<float>(TEXT("FPurrWay::LeftPastNext")); }
	/** Its corners in the world, or none: in simulated code and in this machine's own. */
	PURR_API TArray<FVector> Points(bool bGoes) const;
};

/**
 * One chunk of an endless world, as it was when it was handed over (Chunks). Keep it in a UPROPERTY of the Actors it has
 * in it, to know which to destroy as it goes.
 */
USTRUCT(BlueprintType)
struct FMatchChunk
{
	GENERATED_BODY()

	/** Which one it is: its least corner is at At * Size. */
	UPROPERTY(BlueprintReadOnly, Category = "Chunks")
	FIntVector At = FIntVector::ZeroValue;
	/** Which of the worlds apart it's in. */
	UPROPERTY(BlueprintReadOnly, Category = "Chunks")
	int32 Dimension = 0;
	/** The players near it. Chunks::Attach shows them an Actor. */
	UPROPERTY(BlueprintReadOnly, Category = "Chunks")
	FVisibilityGroup Group;
	/** The same players, as they were then. */
	UPROPERTY(BlueprintReadOnly, Category = "Chunks")
	FAudience Audience;
	/** A side of it, in centimeters. */
	UPROPERTY(BlueprintReadOnly, Category = "Chunks")
	float Size = 1600;

	FVector Center() const { return (FVector(At) + 0.5) * Size; }
	/** Its name in what is kept of it, "chunk:3,-1,0:0" for the one At 3, -1, 0 of dimension 0. */
	FString Key() const { return FString::Printf(TEXT("chunk:%d,%d,%d:%d"), At.X, At.Y, At.Z, Dimension); }
};

/** ON(ChunkLoading): a player came near a chunk there wasn't. Fill it, the same from one time to the next. */
USTRUCT(BlueprintType)
struct FChunkLoading : public FMatchEvent
{
	GENERATED_BODY()

	/** The chunk to fill. */
	UPROPERTY(BlueprintReadOnly, Category = "Chunks")
	FMatchChunk Chunk;
};

/** ON(ChunkUnloading): nobody has been near a chunk for Chunks::Linger ticks, and it goes the next tick. Destroy the Actors in it. */
USTRUCT(BlueprintType)
struct FChunkUnloading : public FMatchEvent
{
	GENERATED_BODY()

	/** The chunk that goes. */
	UPROPERTY(BlueprintReadOnly, Category = "Chunks")
	FMatchChunk Chunk;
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

	/** One of the two overlaps, and stopped nothing. */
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

	/** Where they met, in the world. */
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	FVector ImpactPoint = FVector::ZeroVector;

	/** The way this Actor was pushed, from the other towards it. */
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	FVector ImpactNormal = FVector::ZeroVector;

	/** How fast they closed on each other there, in centimeters a second. */
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	float Speed = 0;
};

/** ON(ConstraintBroken): a Physics Constraint that held this Actor broke, as its Linear or Angular Breakable says. Both of the two it held hear of it. */
USTRUCT(BlueprintType)
struct FConstraintBroken : public FMatchEvent
{
	GENERATED_BODY()

	/** What it was held to. Nothing where that is the level's own, or is gone. */
	UPROPERTY(BlueprintReadOnly, Category = "Constraint Broken")
	TObjectPtr<ASimulatedActor> Other;

	/** What the constraint held this Actor by in the step it broke in, in the units of its Linear Break Threshold. */
	UPROPERTY(BlueprintReadOnly, Category = "Constraint Broken")
	FVector Force = FVector::ZeroVector;

	/** What the constraint held this Actor by in the step it broke in, in the units of its Angular Break Threshold. */
	UPROPERTY(BlueprintReadOnly, Category = "Constraint Broken")
	FVector Torque = FVector::ZeroVector;
};

/** What Match::MoveCapsule met. */
USTRUCT(BlueprintType)
struct FCapsuleMove
{
	GENERATED_BODY()

	/** It ended on ground it can stand on, going down. */
	UPROPERTY(BlueprintReadOnly, Category = "Capsule Move")
	bool bFloor = false;
	/** Something over it stopped it, going up. */
	UPROPERTY(BlueprintReadOnly, Category = "Capsule Move")
	bool bCeiling = false;
	/** Something beside it stopped it or turned it, or ground too steep to stand on. */
	UPROPERTY(BlueprintReadOnly, Category = "Capsule Move")
	bool bSide = false;
	/** ...and that is a body the physics moves, which a push would move. */
	UPROPERTY(BlueprintReadOnly, Category = "Capsule Move")
	bool bSimulatingPhysics = false;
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
		uint32 Count = 0; // A list's items, a struct's fields
		TArray<uint8, TInlineAllocator<32>> Bytes;
		TArray<FArgument> Parts; // A struct's fields as Unreal declares them, those of the one it derives from first. A list of structs' items

		template <typename T>
		void Add(const T& Value)
		{
			Bytes.Append(reinterpret_cast<const uint8*>(&Value), sizeof(T));
			Size = uint32(sizeof(T));
		}
	};

	/** Whether the match has a type of its own for a struct of Unreal's, as FVector or FRuntimeFloatCurve, and not one of its fields. */
	PURR_API bool IsMath(const UScriptStruct* Struct);
	PURR_API void PackActor(FArgument& To, const ASimulatedActor* Actor);
	PURR_API void PackActor(FArgument& To, const AActor* Actor); // One of the level's that the match has as simulated code points at it
	PURR_API void PackActor(FArgument& To, const USimulatedComponent* Part);
	PURR_API void PackActor(FArgument& To, const UPurrWheelComponent* Wheel); // An entity of its own
	/** A data asset, which the match has as a row: nothing, with an error said, for one it hasn't. */
	PURR_API void PackActor(FArgument& To, const UDataAsset* Asset);
	PURR_API void PackActor(FArgument& To, const UDataTable* Table);
	PURR_API void PackActor(FArgument& To, const UCurveBase* Curve);
	/** A FRichCurve, a FRuntimeFloatCurve, a FRuntimeVectorCurve or a FRuntimeCurveLinearColor: the same. */
	PURR_API void PackCurve(FArgument& To, const UScriptStruct& Struct, const void* Value, bool bSay = true);
	/** Whichever of those a pointer of this class is. Nothing, for what the match doesn't have. */
	PURR_API void PackObject(FArgument& To, const UClass* Type, const UObject* Object);
	/** What implements an interface: its Actor, whose entity it is. */
	PURR_API void PackInterface(FArgument& To, const UObject* Is);
	/** A NavMesh area's class, by the match's number of it. */
	PURR_API void PackArea(FArgument& To, const UClass* Area);
	PURR_API void PackText(FArgument& To, const FString& Text);
	PURR_API void PackText(FArgument& To, FName Name);
	/** A USTRUCT's fields, which the match lays out as it has them. False for a field it can't take, with an error said where bSay. */
	PURR_API bool PackStruct(FArgument& To, const UScriptStruct& Struct, const void* Value, bool bSay = true);
	/** A list of them, `Stride` bytes apart. */
	PURR_API bool PackStructs(FArgument& To, const UScriptStruct& Struct, const void* Items, int32 Count, int32 Stride);

	template <typename T>
	constexpr bool bCurve = std::is_same_v<T, FRichCurve> || std::is_same_v<T, FRuntimeFloatCurve> || std::is_same_v<T, FRuntimeVectorCurve> || std::is_same_v<T, FRuntimeCurveLinearColor>;

	/** Unreal's own structs whose UPROPERTYs the match has, as a USTRUCT's of the project's. */
	template <typename T>
	constexpr bool bUnreals = std::is_same_v<T, FLinearColor> || std::is_same_v<T, FColor> || std::is_same_v<T, FTransform>;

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
		else if constexpr (std::is_same_v<T, FVector4>) To.Add(FVector4f(Value));
		else if constexpr (std::is_same_v<T, FIntPoint> || std::is_same_v<T, FIntVector>) To.Add(Value);
		else if constexpr (std::is_same_v<T, FQuat>) To.Add(FQuat4f(Value));
		else if constexpr (std::is_same_v<T, FRotator>) To.Add(FVector3f(Value.Pitch, Value.Yaw, Value.Roll));
		else if constexpr (std::is_same_v<T, FPlayerID>) To.Add(Value.Number);
		else if constexpr (std::is_same_v<T, FNavAvoidanceMask>) To.Add(Value.Packed);
		else if constexpr (std::is_same_v<T, FNavAgentSelector>) To.Add(int32(Value.GetAgentBits()));
		else if constexpr (std::is_same_v<T, TSubclassOf<UNavArea>>) PackArea(To, Value.Get());
		else if constexpr (std::is_same_v<T, FString> || std::is_same_v<T, FName>) PackText(To, Value);
		else if constexpr (requires { typename T::InterfaceType; }) PackInterface(To, Value.GetObject());
		else if constexpr (requires { typename std::remove_pointer_t<T>::UClassType; Value->_getUObject(); }) PackInterface(To, Value ? Value->_getUObject() : nullptr);
		else if constexpr (std::is_pointer_v<T>) PackActor(To, Value);
		else if constexpr (!std::is_void_v<FItem>)
		{
			static_assert(!std::is_same_v<FItem, FString> && !std::is_same_v<FItem, FName>, "A command can't take a TArray of FString or FName. Send one, or a command for each");
			if constexpr (bUnreals<FItem>) PackStructs(To, *TBaseStructure<FItem>::Get(), Value.GetData(), Value.Num(), sizeof(FItem));
			else if constexpr (!std::is_same_v<FItem, FPlayerID> && !std::is_same_v<FItem, FNavAvoidanceMask> && !std::is_same_v<FItem, FNavAgentSelector> && !bCurve<FItem> && requires { FItem::StaticStruct(); })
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
		else if constexpr (bCurve<T>) PackCurve(To, *T::StaticStruct(), &Value);
		else if constexpr (bUnreals<T>) PackStruct(To, *TBaseStructure<T>::Get(), &Value);
		else if constexpr (requires { T::StaticStruct(); }) PackStruct(To, *T::StaticStruct(), &Value);
		else static_assert(std::is_void_v<T>, "A command can't take this type. Give it a USTRUCT, or the values one by one");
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

	/** Whether a command takes a value of this type, a struct's fields each. */
	PURR_API bool IsSent(const FProperty& Type);
	/** One a Blueprint gives, by its type. False for a type a command can't take. */
	PURR_API bool PackValue(FArgument& To, const FProperty& Type, const void* Value, bool bSay = true);

	template <typename FParams, SIZE_T Skip, SIZE_T... Index, typename... TGiven>
	void PackAll(FArgument* To, std::index_sequence<Index...>, const TGiven&... Given)
	{
		(Pack<std::tuple_element_t<Index + Skip, FParams>>(To[Index], std::tuple_element_t<Index + Skip, FParams>(Given)), ...);
	}

	/** Whether the match has a class: a simulated Actor's, or a simulated component's. */
	PURR_API bool IsSimulated(const UClass* Class);
	/** Whether the match can have a class's assets, data assets, Data Tables and curves, as values that are the same the whole match. */
	PURR_API bool IsAsset(const UClass* Class);
	/** Whether a value of the match's can point at one of a class: an Actor, a simulated component, a wheel, a data asset, a Data Table, a curve. */
	PURR_API bool IsPointedAt(const UClass* Class);
	/** The Actor whose entity this is: itself, or a component's owner. Nothing for what the match doesn't have. */
	PURR_API const ASimulatedActor* ActorOf(const UObject* Object);
	/** The Actor where it implements an interface, or the first simulated component of its that does. */
	PURR_API UObject* AsInterface(ASimulatedActor* Actor, const UClass* Interface);
	PURR_API void SetInterface(const FInterfaceProperty& Type, void* To, UObject* Is);

	/** Name: as Purr has it, `AHero_Restart`. */
	PURR_API void SendNamed(const ASimulatedActor& To, const FString& Name, TConstArrayView<FArgument> Arguments);
	/** Method: what Named says. */
	PURR_API void SendCommand(const ASimulatedActor& To, const ANSICHAR* Method, TConstArrayView<FArgument> Arguments);
	/** Name: a .purr file's command as it has it, `Duel.Heal`. To the Actor this component is of, or with none to the match as a whole. */
	PURR_API void SendNamed(const USimulatedComponent* Of, const TCHAR* Name, TConstArrayView<FArgument> Arguments);

	/** What each command in the header of a .purr file calls: Player->Heal(20), and Duel::Restart(). */
	template <typename... TGiven>
	void SendShared(const USimulatedComponent* Of, const TCHAR* Name, const TGiven&... Given)
	{
		FArgument Arguments[sizeof...(TGiven) + 1];
		[[maybe_unused]] int32 At = 0;
		(Pack(Arguments[At++], Given), ...);
		SendNamed(Of, Name, MakeArrayView(Arguments, sizeof...(TGiven)));
	}

	/** Whether a class's own methods are a .purr file's commands, which send themselves. One that derives from it has methods of its own. */
	template <typename C>
	constexpr bool bShared = requires { requires std::is_same_v<typename C::FPurrShared, C>; };

	template <auto Method, typename... TGiven>
	void SendMethod(const UObject* Of, const ASimulatedActor* To, const TGiven&... Given)
	{
		using FMethod = TMethod<decltype(Method)>;
		using FClass = typename FMethod::FClass;
		using FParams = typename FMethod::FParams;
		constexpr SIZE_T Takes = std::tuple_size_v<FParams>;
		check(Of->IsA(FClass::StaticClass()));
		if constexpr (bShared<FClass>)
		{
			static_assert(Takes == sizeof...(TGiven), "SendCommand takes each value the command does. Call the method itself to leave out what has a default: Player->Heal()");
			(const_cast<FClass*>(static_cast<const FClass*>(Of))->*Method)(Given...);
		}
		else
		{
			constexpr SIZE_T Skip = Takes == sizeof...(TGiven) + 1 ? 1 : 0;
			static_assert(Takes == sizeof...(TGiven) + Skip, "SendCommand takes what the method takes, without the FPlayerID of a COMMAND(WithSender)");
			check(To);
			FArgument Arguments[sizeof...(TGiven) + 1];
			PackAll<FParams, Skip>(Arguments, std::index_sequence_for<TGiven...>(), Given...);
			SendCommand(*To, Named<Method>(), MakeArrayView(Arguments, sizeof...(TGiven)));
		}
	}

	/** Whether an Actor is one of those a Level Instance holds, whose names each instance of that level has. */
	PURR_API bool IsInInstance(const AActor& Actor);
	/** Which of its level's Actors this is, the same in the editor, in Play and in a build. */
	PURR_API uint64 LevelActorKey(const ASimulatedActor& Actor);
	/** ...and which one whose class isn't simulated is, by the simulated Actor of its level that points at it. By is 0 for one that none does. */
	PURR_API uint64 PlainActorKey(uint64 By, const AActor& Actor);
	/** Where that one is, on what it's attached to: by its name and this each machine finds it. */
	PURR_API FVector PlainPlace(const AActor& Actor);

	/**
	 * What Session::SetInput does, for a USTRUCT known by its UScriptStruct. In: anything of the game whose match it is. Without
	 * it, the game whose world is running. False, with an error said once, where it can't be the match's.
	 */
	PURR_API bool SetInput(const UScriptStruct& Struct, const void* Value, const UObject* In = nullptr);

	/** What Match::Result gives this machine's own code: the running game's match's as the last frame shows it, and its last once it's over. */
	PURR_API void* Result(const UScriptStruct& Struct);

	/** Whether this tick has the physics step, which under a time scale not each does: what the plugin's own simulated classes ask. */
	inline bool StepsNow() { return Outside<bool>(TEXT("Purr::StepsNow")); }
	/**
	 * How far what a character stands on goes this tick, as far as that has been moved by now: the rest carries it on after the
	 * tick's last method, held to the plane Across is the normal of, or is taken off its speed where it only lands. Its weight in
	 * kilograms presses down on a body there. UPurrCharacterMovement's.
	 */
	inline FVector FloorMotion(float Weight, const FVector& Across, bool bLands) { return Outside<FVector>(TEXT("Purr::FloorMotion")); }
	/** An Actor's own capsule: its radius, half its height, and how far its feet are under the Actor's place. All 0 for one with none. UPurrPathFollowing's. */
	inline FVector CapsuleOf(const AActor* Actor) { return Outside<FVector>(TEXT("Purr::CapsuleOf")); }
	/** Says why a UPurrPathFollowing has no way: the match's ground, and how far off it stands. */
	inline void SayNoWay(FName Agent, int32 AreaMask, const FVector& Feet, const FVector& To) { OnlySimulated(TEXT("Purr::SayNoWay")); }
	/** What a character that goes at Velocity goes at to pass by the others: UPurrCharacterMovement's. Across: the normal of the plane it's held to, or zero. Weight: how much it leaves to the others, all of it with 1. */
	inline FVector GoAround(const FVector& Velocity, const FVector& Across, float Weight) { return Outside<FVector>(TEXT("Purr::GoAround")); }
	/** The avoidance groups of a UPurrCharacterMovement, a bit each. */
	inline FNavAvoidanceMask Groups(int32 Packed)
	{
		FNavAvoidanceMask Its;
		Its.Packed = Packed;
		return Its;
	}
	/** Pushes the body this Actor's capsule is beside, that way: UPurrCharacterMovement's, whose push factors it takes. bGoes: it did the tick before. */
	inline void PushBeside(const FVector& Way, bool bGoes, float Initial, float Force, bool bScaledToMass, bool bUsingZOffset, float PointZOffsetFactor) { OnlySimulated(TEXT("Purr::PushBeside")); }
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

#if WITH_EDITOR
	/** Each is there from the match's beginning, so a World Partition loads it wherever the player is. */
	virtual bool CanChangeIsSpatiallyLoadedFlag() const override { return false; }
	/** In Play, what the match wouldn't take from Details is greyed there. */
	virtual bool CanEditChange(const FProperty* InProperty) const override;
	virtual bool CanEditChangeComponent(const UActorComponent* Component, const FProperty* InProperty) const override;
	/** What the match blocks the ground with by itself isn't built into the level's NavMesh. */
	virtual bool IsComponentRelevantForNavigation(UActorComponent* Component) const override;
#endif

	/** Whose it is. FPlayerID() for nobody's. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "Cheetah")
	FPlayerID OwnerId;

	/** Whether it's this machine's player's. */
	UFUNCTION(BlueprintPure, Category = "Cheetah")
	bool IsOwner() const { return bMine; }

	/** Its simulated component of a class, or nothing where it has none or this machine isn't shown it (Visibility::Set<UHand>): what a hand or a HUD asks before it draws one. */
	template <typename T>
	T* TryGetComponent() const
	{
		return Cast<T>(K2_TryGetComponent(T::StaticClass()));
	}
	/** Its simulated component of a class, or nothing where it has none or this machine isn't shown it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah", meta = (DisplayName = "Try Get Component", DeterminesOutputType = "ComponentClass"))
	USimulatedComponent* K2_TryGetComponent(TSubclassOf<USimulatedComponent> ComponentClass) const;

	/** Gives it to a player, with the simulated Actors attached to it. Simulated code only. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	void GiveOwnership(FPlayerID Player) { Purr::OnlySimulated(TEXT("GiveOwnership")); }
	/** Makes it nobody's. Simulated code only. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	void RemoveOwnership() { Purr::OnlySimulated(TEXT("RemoveOwnership")); }

	/** Destroys it in so many seconds of the match's, 0 for never. Its class's own is Initial Life Span. Simulated code only. */
	virtual void SetLifeSpan(float InLifespan) override;
	/** The seconds of the match's it has left, 0 where it has no end. Simulated code only. */
	virtual float GetLifeSpan() const override { return Purr::Outside<float>(TEXT("GetLifeSpan")); }

	using AActor::GetAttachedActors;
	/** What's attached to it, of the class it's asked for: TArray<AHero*> Riders; GetAttachedActors(Riders). In simulated code and in this machine's own. */
	template <typename T>
	void GetAttachedActors(TArray<T>& Found, bool bResetArray = true, bool bRecursivelyIncludeAttachedActors = false) const
	{
		TArray<AActor*> All;
		AActor::GetAttachedActors(All, true, bRecursivelyIncludeAttachedActors);
		if (bResetArray) Found.Reset();
		for (AActor* One : All)
			if (auto* Of = Cast<std::remove_pointer_t<decltype(ToRawPtr(DeclVal<T&>()))>>(One)) Found.AddUnique(Of);
	}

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
	/** A player joined the match: ON(PlayerJoined). Rejoined: they were in this match before, and what it keeps of theirs is theirs still. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Player Joined (Simulated)"))
	void OnPlayerJoined(FPlayerID Player, bool bRejoined);
	/** A player left the match: ON(PlayerLeft). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Player Left (Simulated)"))
	void OnPlayerLeft(FPlayerID Player);

	virtual void PreRegisterAllComponents() override;
	virtual void PreInitializeComponents() override;
	virtual void PostRegisterAllComponents() override;

protected:
	virtual void RegisterActorTickFunctions(bool bRegister) override;

private:
	void LeaveCollision();

	// What a Blueprint's event with a Match Command node is made of (K2Node_MatchCommand.cpp)
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah", meta = (BlueprintInternalUseOnly = "true", CustomStructureParam = "Value"))
	void AddToDrawnCommand(const int32& Value);
	DECLARE_FUNCTION(execAddToDrawnCommand);
	UFUNCTION(BlueprintCallable, Category = "Cheetah", meta = (BlueprintInternalUseOnly = "true"))
	void SendDrawnCommand(FName Command);

	friend class FPurrMirror;
	friend class UPurrWheelComponent;
	friend bool Purr::IsInInstance(const AActor& Actor);
	friend uint64 Purr::LevelActorKey(const ASimulatedActor& Actor);
	friend void Purr::PackActor(Purr::FArgument& To, const ASimulatedActor* Actor);
	friend void Purr::SendNamed(const ASimulatedActor& To, const FString& Name, TConstArrayView<Purr::FArgument> Arguments);
	uint64 Birth = 0, Lineage = 0; // The entity it shows
	FGuid Instance; // Which of a Level Instance's it is, in a packaged game
	bool bMine = false;
	bool bIdle = false; // It has no Tick (FPurrMirror::Quiet)
	bool bRegistered = false; // Its components were registered once
	bool bResting = false; // The level's, while this machine isn't shown it (PurrUnseen.cpp)
	struct FPaused
	{
		TWeakObjectPtr<AActor> Actor;
		bool bTicked, bStarts, bBegan; // It ticked, it ticks from when it begins to play, and it had begun to
	};
	TArray<FPaused> Paused; // ...and what rests with it, as it was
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
	/** A player joined the match: ON(PlayerJoined). Rejoined: they were in this match before, and what it keeps of theirs is theirs still. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Player Joined (Simulated)"))
	void OnPlayerJoined(FPlayerID Player, bool bRejoined);
	/** A player left the match: ON(PlayerLeft). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Cheetah", meta = (DisplayName = "On Player Left (Simulated)"))
	void OnPlayerLeft(FPlayerID Player);

protected:
	virtual void BeginPlay() override;
	virtual void RegisterComponentTickFunctions(bool bRegister) override;

private:
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah", meta = (BlueprintInternalUseOnly = "true", CustomStructureParam = "Value"))
	void AddToDrawnCommand(const int32& Value);
	DECLARE_FUNCTION(execAddToDrawnCommand);
	UFUNCTION(BlueprintCallable, Category = "Cheetah", meta = (BlueprintInternalUseOnly = "true"))
	void SendDrawnCommand(FName Command);

	friend class FPurrMirror;
	friend class ASimulatedActor;
	bool bUnseen = false; // This machine isn't shown it, and it has its class's own values
	bool bIdle = false; // It has no Tick
};

/**
 * Who is shown what, for simulated code. A player who isn't is never sent it, so no cheat reads it from their machine.
 *
 *   Visibility::Set(this, FAudience::Only(OwnerId));          // The whole Actor: the others have none of it
 *   Visibility::Set<UHand>(this, FAudience::Only(OwnerId));   // One simulated component of it. TryGetComponent<UHand>() is null for the others
 *   Clues = Visibility::CreateGroup(FAudience::None());       // One audience for many: FVisibilityGroup
 *
 * ON(Shown, Local) hears an Actor come to be on this machine, by a spawn, by joining its match or by being shown it, and
 * ON(Hidden, Local) one that this machine is no longer shown.
 */
namespace Visibility
{
	inline void Set(const ASimulatedActor* Actor, const FAudience& Audience) { Purr::OnlySimulated(TEXT("Visibility::Set")); }
	inline void Set(const ASimulatedActor* Actor, FVisibilityGroup Group) { Purr::OnlySimulated(TEXT("Visibility::Set")); }
	/** Who a group is, from now on: every Actor in it is shown to them alone. */
	inline void Set(FVisibilityGroup Group, const FAudience& Audience) { Purr::OnlySimulated(TEXT("Visibility::Set")); }
	template <typename T, typename TWho>
	void Set(const ASimulatedActor* Actor, const TWho& Who)
	{
		static_assert(std::is_base_of_v<USimulatedComponent, T>, "Visibility::Set<UHand>(this, ...) hides a USimulatedComponent of the Actor. The whole Actor is Visibility::Set(this, ...)");
		static_assert(std::is_same_v<TWho, FAudience> || std::is_same_v<TWho, FVisibilityGroup>, "Say who sees it by an FAudience, as FAudience::Only(OwnerId), or an FVisibilityGroup");
		Purr::OnlySimulated(TEXT("Visibility::Set"));
	}
	/** Whoever is shown the Actor is shown the component again. */
	template <typename T>
	void Reset(const ASimulatedActor* Actor)
	{
		static_assert(std::is_base_of_v<USimulatedComponent, T>, "Visibility::Reset<UHand>(this) shows a USimulatedComponent of the Actor again");
		Purr::OnlySimulated(TEXT("Visibility::Reset"));
	}
	inline FVisibilityGroup CreateGroup(const FAudience& Audience) { return Purr::Outside<FVisibilityGroup>(TEXT("Visibility::CreateGroup")); }
	/** No one is shown what is still in it, so give those Actors another first. */
	inline void DestroyGroup(FVisibilityGroup Group) { Purr::OnlySimulated(TEXT("Visibility::DestroyGroup")); }
}

/**
 * An endless world, for simulated code. A Purr Chunk Viewer component (PurrChunkViewer.h) on a player's Actor keeps the
 * chunks around it loaded, and each player is sent the chunks near them alone:
 *
 *   ON(EarlySpawned)   void Begin() { Chunks::SetSize(1600); }
 *   ON(ChunkLoading)   void Fill(const FChunkLoading& E) { Chunks::Attach(Match::Spawn<AIsland>(E.Chunk.Center()), E.Chunk); }
 *   ON(ChunkUnloading) void Empty(const FChunkUnloading& E); // Destroys the Actors it attached to it
 */
namespace Chunks
{
	/** How big a chunk is, a side, in centimeters. Say it as the match begins: the chunks there already are stay where they were. */
	inline void SetSize(float Centimeters) { Purr::OnlySimulated(TEXT("Chunks::SetSize")); }
	/** 1600 until it's set. */
	inline float Size() { return Purr::Outside<float>(TEXT("Chunks::Size")); }
	/** How many ticks a chunk nobody is near is kept. */
	inline void SetLinger(int32 Ticks) { Purr::OnlySimulated(TEXT("Chunks::SetLinger")); }
	/** 60 until it's set. */
	inline int32 Linger() { return Purr::Outside<int32>(TEXT("Chunks::Linger")); }
	/** Which chunk a place is in, loaded or not. */
	inline FIntVector ChunkAt(const FVector& Location) { return Purr::Outside<FIntVector>(TEXT("Chunks::ChunkAt")); }
	/** Only the players near the chunk are shown the Actor, from now on. Attach it to the next as it goes from one to another. */
	inline void Attach(const ASimulatedActor* Actor, const FMatchChunk& Chunk) { Purr::OnlySimulated(TEXT("Chunks::Attach")); }
}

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

/** How a behavior tree's leaf went this tick. */
UENUM(BlueprintType)
enum class EBehaviorStatus : uint8
{
	/** Not done: it's asked again next tick. */
	Running,
	/** It did what it's for. */
	Success,
	/** It couldn't: a Selector tries its next, and a Sequence gives up. */
	Failure
};

/**
 * A behavior tree of a simulated class: what its Actor tries each tick, in what order. A leaf is a method of the class's
 * that takes nothing and returns an EBehaviorStatus. Where each Actor is in the tree is the match's.
 *
 *   static inline const TBehaviorTree<AGuard> Brain = TBehaviorTree<AGuard>::Selector(
 *       &AGuard::HandleStunned,
 *       TBehaviorTree<AGuard>::Sequence(&AGuard::See, &AGuard::Chase),
 *       TBehaviorTree<AGuard>::Cooldown(10, &AGuard::Patrol));
 *   SIMULATE() void Think() { Brain.Run(this); }
 *
 * A leaf that is Running is asked again next tick, and nothing before it is: Brain.Reset(this) starts from the root.
 * Run and Reset work in simulated code only.
 */
template <typename T>
class TBehaviorTree
{
public:
	// Its own class's method or one of a class above it, which C++ can't tell yet where a static is declared: purr does
	template <typename TOf>
	TBehaviorTree(EBehaviorStatus (TOf::*Leaf)()) {}
	template <typename TOf>
	TBehaviorTree(EBehaviorStatus (TOf::*Leaf)() const) {}

	/** Its children in turn while they succeed: Success once all have, Failure at the first that fails. */
	template <typename... TChildren>
	static TBehaviorTree Sequence(const TChildren&... Children) { return Of(TBehaviorTree(Children)...); }
	/** Its children in turn while they fail: Success at the first that succeeds, Failure once all have failed. */
	template <typename... TChildren>
	static TBehaviorTree Selector(const TChildren&... Children) { return Of(TBehaviorTree(Children)...); }
	/** Its child's Success is Failure, and its Failure Success. */
	static TBehaviorTree Inverter(const TBehaviorTree& Child) { return {}; }
	/** Success whatever its child gives. */
	static TBehaviorTree Succeeder(const TBehaviorTree& Child) { return {}; }
	/** Its child so many times, once a tick at most (0: for ever). Failure at its first. */
	static TBehaviorTree Repeat(int32 Times, const TBehaviorTree& Child) { return {}; }
	/** Its child, then Failure without running it for so many ticks after it finished. */
	static TBehaviorTree Cooldown(int32 Ticks, const TBehaviorTree& Child) { return {}; }
	/** Running for so many ticks, then Success. */
	static TBehaviorTree Wait(int32 Ticks) { return {}; }

	/** Runs this tick's leaves, and gives what the root did when it last finished. Called from the class's own methods with this. */
	EBehaviorStatus Run(T* Self) const { return Purr::Outside<EBehaviorStatus>(TEXT("TBehaviorTree::Run")); }
	/** The tree from its root again, at the next run. */
	void Reset(T* Self) const { Purr::OnlySimulated(TEXT("TBehaviorTree::Reset")); }

private:
	TBehaviorTree() {}
	template <typename... TChildren>
	static TBehaviorTree Of(const TChildren&... Children)
	{
		static_assert(sizeof...(TChildren) > 0, "Sequence and Selector take a node or more");
		return {};
	}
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
	/** Seconds of Match::Time() since simulated code last opened a level, or since the match began. */
	inline float TimeSinceLevelLoad() { return Purr::Outside<float>(TEXT("Match::TimeSinceLevelLoad")); }
	/** The tick's own length, as UnscaledDeltaTime. */
	inline float Dt() { return Purr::Outside<float>(TEXT("Match::Dt")); }
	/** The ticks' own seconds, as UnscaledTime. */
	inline float T() { return Purr::Outside<float>(TEXT("Match::T")); }

	/** Ends the match for everyone, at this tick's end. Each machine's session says that it finished. */
	inline void Finish() { Purr::OnlySimulated(TEXT("Match::Finish")); }
	/**
	 * What the match comes to: the one value of your USTRUCT that derives from FMatchResult. Simulated code sets it in any tick,
	 * Match::Result<FRaceResult>().Winner = OwnerId;, and this machine's own code reads it, still after the match, for a winner screen.
	 */
	template <typename T>
	T& Result()
	{
		static_assert(std::is_base_of_v<FMatchResult, T> && !std::is_same_v<FMatchResult, T>, "Match::Result takes a USTRUCT of yours that derives from FMatchResult: Match::Result<FRaceResult>()");
		return *static_cast<T*>(Purr::Result(*T::StaticStruct()));
	}

	/** co_await Match::Wait(1.5f): goes on that many seconds of the match later, and a tick later at the soonest. */
	inline FMatchTask Wait(float Seconds) { return Purr::Outside<FMatchTask>(TEXT("Match::Wait")); }
	/** co_await Match::NextTick(): goes on in the next tick. */
	inline FMatchTask NextTick() { return Purr::Outside<FMatchTask>(TEXT("Match::NextTick")); }
	/** co_await Match::WaitUntil([this] { return bReady; }): goes on once it says yes, asked at once and then each tick, and a tick later at the soonest. */
	inline FMatchTask WaitUntil(TFunctionRef<bool()> Ready) { return Purr::Outside<FMatchTask>(TEXT("Match::WaitUntil")); }
	/** co_await Match::WaitWhile([this] { return bBusy; }): goes on once it says no, asked right away and then each tick, and a tick later at the soonest. */
	inline FMatchTask WaitWhile(TFunctionRef<bool()> Busy) { return Purr::Outside<FMatchTask>(TEXT("Match::WaitWhile")); }

	/** A whole number from Min to Max, both included, the same on every machine. */
	inline int32 RandRange(int32 Min, int32 Max) { return Purr::Outside<int32>(TEXT("Match::RandRange")); }
	inline float FRandRange(float Min, float Max) { return Purr::Outside<float>(TEXT("Match::FRandRange")); }
	/** From 0 to 1. */
	inline float FRand() { return Purr::Outside<float>(TEXT("Match::FRand")); }
	/** A direction, of length 1. */
	inline FVector VRand() { return Purr::Outside<FVector>(TEXT("Match::VRand")); }

	// Traces and overlaps, each by the name Unreal's own node has. Ignore is often `this`: the one Actor it passes by. A
	// channel or a kind of object is written out where it's called (ECC_Pawn), as the match is built by it.

	/**
	 * The first of the match's collision from Start to End that blocks Channel. Where it met is in Hit's ImpactPoint,
	 * ImpactNormal, Location, Distance and Time, and GetActor() is nothing for scenery.
	 */
	inline bool LineTrace(FHitResult& Hit, const FVector& Start, const FVector& End, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::LineTrace"));
	}
	/** The first of the match's collision that a ball going from Start to End meets, by what blocks Channel. */
	inline bool SphereTrace(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::SphereTrace"));
	}
	/** The first of the match's collision that a box going from Start to End, turned by Orientation, meets, by what blocks Channel. HalfSize is half its size. */
	inline bool BoxTrace(FHitResult& Hit, const FVector& Start, const FVector& End, const FVector& HalfSize, const FRotator& Orientation, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::BoxTrace"));
	}
	/** The first of the match's collision that an upright capsule going from Start to End meets, by what blocks Channel. HalfHeight is with its round ends. */
	inline bool CapsuleTrace(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, float HalfHeight, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::CapsuleTrace"));
	}

	/**
	 * What overlaps Channel from Start to End, nearest first, up to the first that blocks it, which is last. Says whether
	 * something blocked it: Hits may have what it only overlapped, its bBlockingHit false, when nothing did.
	 */
	inline bool LineTraceMulti(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::LineTraceMulti"));
	}
	/** What overlaps Channel on the way of a ball going from Start to End, nearest first, up to the first that blocks it, which is last. */
	inline bool SphereTraceMulti(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, float Radius, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::SphereTraceMulti"));
	}
	/** What overlaps Channel on the way of a box going from Start to End, turned by Orientation, nearest first, up to the first that blocks it, which is last. HalfSize is half its size. */
	inline bool BoxTraceMulti(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, const FVector& HalfSize, const FRotator& Orientation, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::BoxTraceMulti"));
	}
	/** What overlaps Channel on the way of an upright capsule going from Start to End, nearest first, up to the first that blocks it, which is last. HalfHeight is with its round ends. */
	inline bool CapsuleTraceMulti(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, float Radius, float HalfHeight, const FActorsToIgnore& Ignore = nullptr, ECollisionChannel Channel = ECC_Visibility)
	{
		return Purr::Outside<bool>(TEXT("Match::CapsuleTraceMulti"));
	}

	/**
	 * The first of these kinds of object from Start to End, whatever it answers to a channel: ECC_Pawn,
	 * ECC_TO_BITFIELD(ECC_Pawn) | ECC_TO_BITFIELD(ECC_Vehicle), or FCollisionObjectQueryParams::AllDynamicObjects.
	 */
	inline bool LineTraceForObjects(FHitResult& Hit, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::LineTraceForObjects"));
	}
	/** The first of these kinds of object that a ball going from Start to End meets, whatever it answers to a channel. */
	inline bool SphereTraceForObjects(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::SphereTraceForObjects"));
	}
	/** The first of these kinds of object that a box going from Start to End, turned by Orientation, meets, whatever it answers to a channel. HalfSize is half its size. */
	inline bool BoxTraceForObjects(FHitResult& Hit, const FVector& Start, const FVector& End, const FVector& HalfSize, const FRotator& Orientation, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::BoxTraceForObjects"));
	}
	/** The first of these kinds of object that an upright capsule going from Start to End meets, whatever it answers to a channel. HalfHeight is with its round ends. */
	inline bool CapsuleTraceForObjects(FHitResult& Hit, const FVector& Start, const FVector& End, float Radius, float HalfHeight, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::CapsuleTraceForObjects"));
	}

	/** Each of these kinds of object from Start to End, nearest first. */
	inline bool LineTraceMultiForObjects(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::LineTraceMultiForObjects"));
	}
	/** Each of these kinds of object that a ball going from Start to End meets, nearest first. */
	inline bool SphereTraceMultiForObjects(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, float Radius, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::SphereTraceMultiForObjects"));
	}
	/** Each of these kinds of object that a box going from Start to End, turned by Orientation, meets, nearest first. HalfSize is half its size. */
	inline bool BoxTraceMultiForObjects(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, const FVector& HalfSize, const FRotator& Orientation, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::BoxTraceMultiForObjects"));
	}
	/** Each of these kinds of object that an upright capsule going from Start to End meets, nearest first. HalfHeight is with its round ends. */
	inline bool CapsuleTraceMultiForObjects(TArray<FHitResult>& Hits, const FVector& Start, const FVector& End, float Radius, float HalfHeight, const FCollisionObjectQueryParams& Objects, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::CapsuleTraceMultiForObjects"));
	}

	/**
	 * What an Actor's own collision would stop at, moved from Start to End as it is turned, every shape of it at once:
	 * FHitResult Hit; if (Match::ActorSweep(Hit, this, GetActorLocation(), GetActorLocation() + Motion)) ... Nothing moves.
	 * Each shape meets what it collides with, by its own responses, so there's no channel to give. Hit's Location is where the
	 * Actor would be. What it overlaps or touches at Start is passed by, and so is what it only overlaps on the way.
	 */
	inline bool ActorSweep(FHitResult& Hit, const AActor* Actor, const FVector& Start, const FVector& End) { return Purr::Outside<bool>(TEXT("Match::ActorSweep")); }
	/** Everything it would stop at on the way, nearest first: what two of its shapes meet is there twice. */
	inline bool ActorSweepMulti(TArray<FHitResult>& Hits, const AActor* Actor, const FVector& Start, const FVector& End) { return Purr::Outside<bool>(TEXT("Match::ActorSweepMulti")); }

	/**
	 * Fills Found with the match's Actors of its class whose collision a ball there meets, one that only overlaps too, and
	 * says whether there's any: TArray<AHero*> Near; if (Match::SphereOverlapActors(Near, At, 300, this)) ... Each is there
	 * once, in an order that is the same on every machine and isn't by how near it is. Passes by Ignore.
	 */
	template <typename T>
	bool SphereOverlapActors(TArray<T>& Found, const FVector& Location, float Radius, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::SphereOverlapActors"));
	}
	/** Fills Found with the match's Actors of its class whose collision a box along the world's axes meets, one that only overlaps too, and says whether there's any. Extent is half its size. */
	template <typename T>
	bool BoxOverlapActors(TArray<T>& Found, const FVector& Location, const FVector& Extent, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::BoxOverlapActors"));
	}
	/** Fills Found with the match's Actors of its class whose collision an upright capsule meets, one that only overlaps too, and says whether there's any. HalfHeight is with its round ends. */
	template <typename T>
	bool CapsuleOverlapActors(TArray<T>& Found, const FVector& Location, float Radius, float HalfHeight, const FActorsToIgnore& Ignore = nullptr)
	{
		return Purr::Outside<bool>(TEXT("Match::CapsuleOverlapActors"));
	}

	/**
	 * Past is the match's collision as the player who owns this Actor saw it when they gave this tick's input, so a shot is
	 * fair to who fired it: if (Match::Rewind(Past) && Past.LineTrace(Hit, From, To, this)) ... False where that's further
	 * back than Max Rewind (Project Settings > Plugins > PurrNet Cheetah), and for an Actor with no owner.
	 */
	inline bool Rewind(FMatchRewind& Past) { return Purr::Outside<bool>(TEXT("Match::Rewind")); }

	/**
	 * Takes this Actor along Motion as far as its capsule can go: it slides along walls, climbs steps up to MaxStepHeight
	 * where it goes sideways, and takes ground steeper than WalkableFloorAngle for a wall. The capsule stands up however the
	 * Actor is turned. With a PlaneNormal it keeps to the upright plane that faces that way, for a side scroller: (0, 1, 0)
	 * for the XZ plane. A UPurrCharacterMovement walks by this; call it to write a movement of your own.
	 */
	inline FCapsuleMove MoveCapsule(const FVector& Motion, float MaxStepHeight = 45, float WalkableFloorAngle = 45, const FVector& PlaneNormal = FVector::ZeroVector)
	{
		return Purr::Outside<FCapsuleMove>(TEXT("Match::MoveCapsule"));
	}
	/**
	 * How far what this Actor's capsule stands on goes this tick, where it touches it, in cm: a lift that code moves, a disc
	 * that turns, a body the physics moves. Zero on what stands still, and in the air. Where a later method moves the lift, the
	 * next tick gives that way, so a movement that asks in each tick is one tick behind it and never left.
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

	/** Puts an Actor in the match, at this tick's end. The lines right after it can use it as any other Actor. */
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
	 * false again before one runs. A member with meta = (Accumulate) is added up instead, and is in one tick. Simulated methods
	 * take it: SIMULATE(WithOwner) void Move(const FAim& In).
	 */
	template <typename T>
	bool SetInput(const T& What)
	{
		static_assert(std::is_base_of_v<FMatchInput, T>, "Session::SetInput takes a USTRUCT that derives from FMatchInput");
		return Purr::SetInput(*T::StaticStruct(), &What);
	}
}

/** The devices, camera and screen of the player whose Actor this is, for simulated code. */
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

	// APlayerController's own, of the player's camera and pointer as their machine had them when it sent this tick's
	// input. False, and zeros, where there is none: no pointer over the game, or a place behind the camera

	/** Where the pointer is in the world: a place at the camera, and the way from there. */
	inline bool DeprojectMousePositionToWorld(FVector& WorldLocation, FVector& WorldDirection) { return Purr::Outside<bool>(TEXT("Input::DeprojectMousePositionToWorld")); }
	inline bool DeprojectScreenPositionToWorld(float ScreenX, float ScreenY, FVector& WorldLocation, FVector& WorldDirection) { return Purr::Outside<bool>(TEXT("Input::DeprojectScreenPositionToWorld")); }
	inline bool ProjectWorldLocationToScreen(const FVector& WorldLocation, FVector2D& ScreenLocation) { return Purr::Outside<bool>(TEXT("Input::ProjectWorldLocationToScreen")); }
	/** The first of the match's collision under the pointer that blocks Channel. The match has one collision for each Actor, so bTraceComplex is false. */
	inline bool GetHitResultUnderCursor(ECollisionChannel Channel, bool bTraceComplex, FHitResult& Hit) { return Purr::Outside<bool>(TEXT("Input::GetHitResultUnderCursor")); }
	inline bool GetHitResultAtScreenPosition(const FVector2D& ScreenPosition, ECollisionChannel Channel, bool bTraceComplex, FHitResult& Hit) { return Purr::Outside<bool>(TEXT("Input::GetHitResultAtScreenPosition")); }
	inline bool GetMousePosition(float& LocationX, float& LocationY) { return Purr::Outside<bool>(TEXT("Input::GetMousePosition")); }
	inline bool GetMousePosition(double& LocationX, double& LocationY) { return Purr::Outside<bool>(TEXT("Input::GetMousePosition")); }
	/** Where a finger is on the screen, or last was, and whether it's down. Pressed and let go are the keys EKeys::TouchKeys[ETouchIndex::Touch1]. */
	inline void GetInputTouchState(ETouchIndex::Type FingerIndex, float& LocationX, float& LocationY, bool& bIsCurrentlyPressed) { Purr::OnlySimulated(TEXT("Input::GetInputTouchState")); }
	inline void GetInputTouchState(ETouchIndex::Type FingerIndex, double& LocationX, double& LocationY, bool& bIsCurrentlyPressed) { Purr::OnlySimulated(TEXT("Input::GetInputTouchState")); }
	/** The first of the match's collision under a finger that's down. */
	inline bool GetHitResultUnderFinger(ETouchIndex::Type FingerIndex, ECollisionChannel Channel, bool bTraceComplex, FHitResult& Hit) { return Purr::Outside<bool>(TEXT("Input::GetHitResultUnderFinger")); }
	inline void GetViewportSize(int32& SizeX, int32& SizeY) { Purr::OnlySimulated(TEXT("Input::GetViewportSize")); }
	/** Where the camera is, and the way it looks. */
	inline void GetPlayerViewPoint(FVector& Location, FRotator& Rotation) { Purr::OnlySimulated(TEXT("Input::GetPlayerViewPoint")); }
	/** The Player Controller's: the way the player aims, whatever the camera does. */
	inline FRotator GetControlRotation() { return Purr::Outside<FRotator>(TEXT("Input::GetControlRotation")); }
}
