#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Simulated.h"
#include "PurrBody.generated.h"

UENUM(BlueprintType)
enum class EPurrBodyType : uint8
{
	/** Pushed by gravity, by what it meets, and by impulses. */
	Dynamic,
	/** Goes where code puts its Actor, and pushes what's in its way. */
	Kinematic,
};

/**
 * Makes a simulated Actor a body of the match's physics, the same on every machine. Its shapes are the Actor's own
 * collision: a Box, Sphere or Capsule Component, or a Static Mesh's simple collision. Unreal's Simulate Physics isn't
 * the same on two machines, so the match doesn't use it.
 */
UCLASS(ClassGroup = (Purr), meta = (BlueprintSpawnableComponent), HideCategories = (Activation, AssetUserData, Collision, Cooking, Tags, Sockets, ComponentTick, Variable, Navigation, Replication, ComponentReplication))
class PURR_API UPurrBodyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	EPurrBodyType Type = EPurrBodyType::Dynamic;

	/** In kilograms. 0 is what its shapes' size and their physical materials' density make it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body", meta = (ClampMin = 0, Units = "kg", EditCondition = "Type == EPurrBodyType::Dynamic"))
	float Mass = 0;

	/** How much of the project's gravity pulls it: 0 is none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body", meta = (EditCondition = "Type == EPurrBodyType::Dynamic"))
	float GravityScale = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body", meta = (ClampMin = 0))
	float LinearDamping = 0.01f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body", meta = (ClampMin = 0))
	float AngularDamping = 0;

	/** For what is small and fast: it doesn't pass through another moving body between two ticks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	bool bUseCCD = false;

	/**
	 * Keeps where it was, for Match::Rewind: a shot is held against it where the player who fired saw it. For what can be
	 * shot, and Max Rewind in Project Settings > Plugins > PurrNet Cheetah says how far back.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	bool bRewind = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constraints")
	bool bLockXTranslation = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constraints")
	bool bLockYTranslation = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constraints")
	bool bLockZTranslation = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constraints")
	bool bLockXRotation = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constraints")
	bool bLockYRotation = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Constraints")
	bool bLockZRotation = false;

	// What simulated code says of a body: Body->AddImpulse(...), by Unreal's own names of a primitive's physics

	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	FVector GetPhysicsLinearVelocity() const { return Purr::Outside<FVector>(TEXT("GetPhysicsLinearVelocity")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	FVector GetPhysicsAngularVelocityInRadians() const { return Purr::Outside<FVector>(TEXT("GetPhysicsAngularVelocityInRadians")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	FVector GetPhysicsAngularVelocityInDegrees() const { return Purr::Outside<FVector>(TEXT("GetPhysicsAngularVelocityInDegrees")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	float GetMass() const { return Purr::Outside<float>(TEXT("GetMass")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	float GetLinearDamping() const { return Purr::Outside<float>(TEXT("GetLinearDamping")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	float GetAngularDamping() const { return Purr::Outside<float>(TEXT("GetAngularDamping")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	bool IsGravityEnabled() const { return Purr::Outside<bool>(TEXT("IsGravityEnabled")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	bool IsRewindEnabled() const { return Purr::Outside<bool>(TEXT("IsRewindEnabled")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	bool IsSimulatingPhysics() const { return Purr::Outside<bool>(TEXT("IsSimulatingPhysics")); }
	UFUNCTION(BlueprintPure, Category = "Cheetah|Body")
	bool IsAnyRigidBodyAwake() const { return Purr::Outside<bool>(TEXT("IsAnyRigidBodyAwake")); }

	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetPhysicsLinearVelocity(FVector NewVelocity, bool bAddToCurrent = false) { Purr::OnlySimulated(TEXT("SetPhysicsLinearVelocity")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetPhysicsAngularVelocityInRadians(FVector NewVelocity, bool bAddToCurrent = false) { Purr::OnlySimulated(TEXT("SetPhysicsAngularVelocityInRadians")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetPhysicsAngularVelocityInDegrees(FVector NewVelocity, bool bAddToCurrent = false) { Purr::OnlySimulated(TEXT("SetPhysicsAngularVelocityInDegrees")); }
	/** In kilogram centimeters a second, or a change of its speed whatever it weighs. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void AddImpulse(FVector Impulse, bool bVelChange = false) { Purr::OnlySimulated(TEXT("AddImpulse")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void AddAngularImpulseInRadians(FVector Impulse, bool bVelChange = false) { Purr::OnlySimulated(TEXT("AddAngularImpulseInRadians")); }
	/** For this tick: call it each tick it pushes. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void AddForce(FVector Force) { Purr::OnlySimulated(TEXT("AddForce")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void AddTorqueInRadians(FVector Torque) { Purr::OnlySimulated(TEXT("AddTorqueInRadians")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetEnableGravity(bool bGravityEnabled) { Purr::OnlySimulated(TEXT("SetEnableGravity")); }
	/** Whether it keeps where it was from now on, for Match::Rewind (Rewind in its Details). */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetEnableRewind(bool bKeepsPast) { Purr::OnlySimulated(TEXT("SetEnableRewind")); }
	/** Dynamic, or else Kinematic. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetSimulatePhysics(bool bSimulate) { Purr::OnlySimulated(TEXT("SetSimulatePhysics")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetLinearDamping(float InDamping) { Purr::OnlySimulated(TEXT("SetLinearDamping")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetAngularDamping(float InDamping) { Purr::OnlySimulated(TEXT("SetAngularDamping")); }
	/**
	 * What it meets from now on is the mesh's triangles, by their front: the ground of a level made in the match. A body of triangles stands still, so it's
	 * Static from then on. Give it again after a change to the mesh.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetMesh(const FMatchMesh& Mesh) { Purr::OnlySimulated(TEXT("SetMesh")); }
	/** ...by its own points and triangles, in the order FMatchMesh's Indices are. */
	void SetMesh(const TArray<FVector>& Vertices, const TArray<int32>& Indices) { Purr::OnlySimulated(TEXT("SetMesh")); }
	/** What each collision component of the Actor does from now on with what is of that channel: ECR_Block, ECR_Overlap or ECR_Ignore. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetCollisionResponseToChannel(ECollisionChannel Channel, ECollisionResponse NewResponse) { Purr::OnlySimulated(TEXT("SetCollisionResponseToChannel")); }
	/** ...with everything: ECR_Ignore, and it goes through the level. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetCollisionResponseToAllChannels(ECollisionResponse NewResponse) { Purr::OnlySimulated(TEXT("SetCollisionResponseToAllChannels")); }
	/** The kind of object the Actor is from now on, to what it meets and to traces: ECC_Pawn, or one of the project's own. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void SetCollisionObjectType(ECollisionChannel Channel) { Purr::OnlySimulated(TEXT("SetCollisionObjectType")); }
	/** Takes away what SetMesh gave it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void ClearMesh() { Purr::OnlySimulated(TEXT("ClearMesh")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void WakeAllRigidBodies() { Purr::OnlySimulated(TEXT("WakeAllRigidBodies")); }
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Body")
	void PutAllRigidBodiesToSleep() { Purr::OnlySimulated(TEXT("PutAllRigidBodiesToSleep")); }
};
