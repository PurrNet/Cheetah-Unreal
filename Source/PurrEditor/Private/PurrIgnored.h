#pragma once

#include "CoreMinimal.h"

class UActorComponent;
class UBodySetup;
class ULandscapeHeightfieldCollisionComponent;
class UEdGraphNode;
class UPhysicalMaterial;
class UPhysicsConstraintComponent;
class UPrimitiveComponent;
class UPurrBodyComponent;
class USkeletalMeshComponent;
struct FAnimNotifyEvent;
struct FPurrSaid;

/**
 * What Unreal's Details have for what the match plays that does nothing there, so the build can warn of one that's changed.
 * The plugin's test (PurrSettingsTest.cpp) changes every setting of what the match plays, and fails where one does nothing
 * and isn't here, as a new Unreal's may.
 */
class FPurrIgnored
{
public:
	/** One setting of a thing's that isn't as Unreal has it. */
	struct FSet
	{
		enum class EIs : uint8 { On, Off, Set };
		FString Name;
		EIs Is = EIs::Set;
		FString Back;          // Unreal's own value
		FString Fix;           // What to do instead of setting it back. {0} is the setting, or those that have the same
		bool bWalked = false;  // It's only for what characters walk on
	};
	/** One thing that has some: "Crate's Box". */
	struct FOne
	{
		FString Who;
		TArray<FSet> Sets;
		FString Has; // ...or what it has in words of its own: "Generate Overlap Events off, so it hears nothing. Turn it on."
	};

	/** A component of `Body`'s Actor, null where that has none, or of scenery. bSample: its Actor stands for its class. */
	static void OfShape(const UPrimitiveComponent& Of, const UPurrBodyComponent* Body, bool bWalks, bool bScenery, bool bSample, TArray<FOne>& Out);
	/** Of what a shape is made of. bWeighs: a body's weight comes from it. */
	static void OfMaterial(const UPhysicalMaterial* Of, bool bFalls, bool bWeighs, TArray<FOne>& Out);
	/** bTriangles: it collides by its triangles. */
	static void OfMesh(const UBodySetup* Of, bool bTriangles, TArray<FOne>& Out);
	/** What a Landscape has for its ground there, and what that's painted with. */
	static void OfGround(const ULandscapeHeightfieldCollisionComponent& Of, TArray<FOne>& Out);
	static void OfConstraint(const UPhysicsConstraintComponent& Of, bool bSample, TArray<FOne>& Out);
	/** A class that the match makes Actors of. */
	static void OfClass(const UClass& Of, TArray<FOne>& Out);

	/** The mesh a Purr Animator plays. bHears: the match hears notifies. */
	static void OfAnimated(const USkeletalMeshComponent& Of, bool bHears, TArray<FOne>& Out);
	/** One that the match hears. */
	static void OfNotify(const FAnimNotifyEvent& Of, const FString& Who, TArray<FOne>& Out);
	/** What's to say on a node of an Animation Blueprint, empty where that's nothing. bMovesRoot: its animations move the Actor. */
	static FString OfNode(const UEdGraphNode& Of, bool bMovesRoot);

	/** A component by its Actor, or by its class where all of that have what it has. */
	static FString NameOf(const UActorComponent& Of, bool bOfClass);

	/** Each warning once: what has the same is one, with how many they are. bWalked: the match has characters. */
	static void Say(const TArray<FOne>& All, bool bWalked, TArray<FPurrSaid>& Out);

	/** Every setting there is a warning of, as `Class.Path`, for the test to ask whether Unreal has it still. */
	PURREDITOR_API static TArray<FString> All();
};
