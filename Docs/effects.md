<!-- Written by the framework's docs tool from its shared page effects.md: edit that page and write it again, not this file. -->

# Effects

An explosion, a muzzle flash, a hit's sparks: each is something only this machine shows, so you make it in a View
where its cause is (see [What only this machine shows](views.md)). Each machine makes it once, after the tick has run
there, where the match has your object. The match doesn't keep it: it is no entity, and it isn't rolled back, sent
or checked.

```cpp
UCLASS()
class ACannon : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TObjectPtr<UParticleSystem> MuzzleFlash;   // set in Details
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> Boom;
	UPROPERTY() int32 Ticks = 0;

	SIMULATE() void Fire()
	{
		Ticks++;
		if (Ticks % 30 != 0) return;
		ShowFlash(GetActorLocation(), GetActorRotation());
	}

	VIEW_CALL() UFUNCTION() void ShowFlash(const FVector& At, const FRotator& Way)
	{
		UGameplayStatics::SpawnEmitterAtLocation(this, MuzzleFlash, At, Way, FVector(2));
		UGameplayStatics::PlaySoundAtLocation(this, Boom, At);
	}
};
```

What a View reads of the match is as it is at the View's line: the object's place is where the match has it, and a
loop's counter is that pass's. A View inside a loop runs once each time the loop passes it.

The method that makes the effect is marked `VIEW_CALL()`, and what it's called with is worked out at the call. Hand it the
place, as above: a barrel that destroys itself as it explodes still shows the explosion where it stood. A Niagara system is
spawned the same way, by `UNiagaraFunctionLibrary::SpawnSystemAtLocation`.

`SpawnActor` in such a method makes a plain Actor of this machine's (a decal, a shell that falls under Chaos). A simulated
Actor is made by `Match::Spawn`, in the match's code.

## Good to know

- This machine's own scripts (a HUD, a camera, a plain script) make what they like, as always: they aren't part of the
  match.
