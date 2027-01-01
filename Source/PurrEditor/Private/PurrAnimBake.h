#pragma once

#include "CoreMinimal.h"
#include "PurrAnimGraph.h"
#include "PurrIgnored.h"
#include "PurrSaid.h"

class USkeletalMeshComponent;

/** The Animation Blueprints of a level's simulated Actors as the match's animators: their data, and what the plugin's own side of the match reads of them (PurrAnimatorsShown.cpp). */
class FPurrAnimBake
{
public:
	/** Fields: what `purr unreal` wrote of what the match holds, and of what code asks animators for. */
	explicit FPurrAnimBake(TConstArrayView<FString> Fields);

	/** `Animator.Animated { ... }` of an Actor with a Purr Animator. Empty where it has none, or none that can play, which was said. */
	FString Of(const AActor* Actor);
	/** The match's number of a bone or a socket, of a mesh of the Actor that was given to Of last. None where no animator plays it. */
	int32 BoneOf(const USkeletalMeshComponent* On, FName Bone) const;
	/** What those play: controllers, their animations and the notifies the match hears go to Files, as purr bakes them. After every Actor. Gives the Purr the level has besides. */
	FString Text();

	TArray<FString> Lines;              // For game.fields
	TMap<FString, TArray<uint8>> Files; // animators.purrbake (compiler/src/bake_animators.h) and its map, and each animation's poses, which it names
	TArray<FPurrSaid> Errors;           // Where code uses an animator its Actor hasn't, by the code's line. And warnings
	TArray<FPurrIgnored::FOne> Ignored; // What its meshes and notifies have that does nothing in the match
	bool bGood = true;

private:
	struct FAsk // A name that code has for something of an animator's
	{
		FString Class, Kind, Name, Type, At;
	};
	struct FHeard // An event of the match with a notify's name
	{
		FString Event;
		bool bCan = false, bSent = false;
		FString Float, Int, Text; // The fields a notify gives it
		TArray<FString> By; // The classes that hear it, where no code sends it
		FString At;
	};
	struct FPlayed // An Animation Blueprint on a mesh, and that on its Actor
	{
		const UAnimBlueprint* Blueprint = nullptr;
		const USkeletalMesh* Mesh = nullptr;
		FString Key, Name, Class;
		FPurrAnimGraph Graph;
		TSet<int32> Asked;
		TSet<FString> Set; // The variables code names
	};
	struct FEvent
	{
		double Time = 0, Float = 0, Least = 0;
		int32 Int = 0;
		bool bFollows = false;
		FString Text, Name;
	};
	void Fail(const FString& Why);
	void Miss(const AActor* Actor);
	void Check(const AActor* Actor, FPlayed& Its);
	void CheckSet(const FPlayed& Its) const;
	FHeard* Hears(FName Name) { return Name.IsNone() ? nullptr : Heard.Find(Name); }
	FString Clip(const FPlayed& Its, const FPurrAnimGraph::FClip& Is); // Its name, written the first time
	TArray<FEvent> EventsOf(const FPurrAnimGraph::FClip& Is, double Length);
	FString Controller(const FPlayed& Its);
	FString Notifies(TArray<FString>& Sent);
	FString Uses(FString& Map) const;

	TArray<FAsk> Asks;
	TMap<FName, FHeard> Heard;
	TArray<TUniquePtr<FPlayed>> All;
	const USkeletalMeshComponent* Last = nullptr; // Given to Of last, and which plays it
	int32 LastIs = INDEX_NONE;
	TSet<FString> Here, Playing;  // The classes of the match's Actors, and of those with an animator
	TSet<FString> Missed;         // The classes whose Actors have no animator their code uses, said once each
	TMap<FString, FString> Clips; // Their text, by their names
	TArray<FString> Players;      // Which controller the Actors of which classes play
	bool bAny = false;            // Code sets a variable whose name or animator the match alone knows
};
