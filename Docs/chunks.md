<!-- Written by the framework's docs tool from its shared page chunks.md: edit that page and write it again, not this file. -->

# Endless worlds

`Chunks` cuts an endless world into cubes of one size, and keeps only the ones near a player. A **viewer**, on a
player's entity, keeps the chunks around it loaded for that player. A chunk is made when a viewer comes near, and you
fill it. Once nobody has been near it for a while, it goes, and you empty it. Each player is sent only the chunks near
their viewers, with what you put in them.

```cpp
UCLASS()
class AIslet : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FMatchChunk Chunk;
};

UCLASS()
class AExplorer : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrChunkViewerComponent> Viewer;

	AExplorer()
	{
		Viewer = CreateDefaultSubobject<UPurrChunkViewerComponent>(TEXT("Viewer"));   // #include "PurrChunkViewer.h"
		Viewer->Radius = FIntVector(2, 2, 1);                    // two chunks to each side, one up and down
	}
};

UCLASS()
class AWorldStreamer : public ASimulatedActor
{
	GENERATED_BODY()
public:
	ON(EarlySpawned) void Configure()
	{
		Chunks::SetSize(1600);                                   // a chunk's side, in centimeters
		Chunks::SetLinger(60);                                   // ticks a chunk stays after everybody has left it
	}

	ON(PlayerJoined) void Join(FPlayerID Player)
	{
		for (AExplorer* Theirs : Match::FindAll<AExplorer>())
		{
			if (Theirs->OwnerId == Player) return;               // they came back, and still have it
		}

		AExplorer* One = Match::Spawn<AExplorer>(FVector::ZeroVector);
		One->GiveOwnership(Player);                              // whose chunks its viewer keeps
	}

	ON(ChunkLoading) void Fill(const FChunkLoading& Loading)
	{
		if (Loading.Chunk.At.Z != 0) return;
		AIslet* Islet = Match::Spawn<AIslet>(Loading.Chunk.Center());
		Islet->Chunk = Loading.Chunk;
		Chunks::Attach(Islet, Loading.Chunk);                    // sent only to players near the chunk
	}

	ON(ChunkUnloading) void Empty(const FChunkUnloading& Unloading)
	{
		for (AIslet* Islet : Match::FindAll<AIslet>())
		{
			if (Islet->Chunk.Key() == Unloading.Chunk.Key()) Islet->Destroy();
		}
	}
};
```

Put one `WorldStreamer` in the level. A **Purr Chunk Viewer** can be added in a Blueprint's Details too: its **Radius** and
**Dimension** are there, and it keeps chunks for the player who owns its Actor. In a graph the events are **Match Event Chunk
Loading** and **Chunk Unloading**.

## What a chunk has

Each grid coordinate is the floor of the world coordinate divided by the chunk size. With 16 m
chunks, chunk (0, 0, 0) covers `[0, 16)` on each axis and has center (8, 8, 8). At X = −0.1 m
you are in column −1. At X = 16 m you are in column 1.

A viewer with a Y radius of zero follows its current layer. If you populate only layer 0,
a player descending to Y = −0.01 m on uneven ground stops seeing it. Give the viewer a Y
radius of 1 to keep layer 0 in range while crossing between layers −1 and 0.

| Member | What it is |
|---|---|
| `Chunk.At` | Its place on the grid of chunks (`FIntVector`) |
| `Chunk.Center()` | Its middle, in the world |
| `Chunk.Dimension` | Its dimension |
| `Chunk.Key()` | Text that names it, to save and load it by |
| `Chunk.Group`, `Chunk.Audience` | Its visibility group, and the players near it this tick (see [Hiding state from players](visibility.md)) |
| `Chunks::ChunkAt(Location)` | The place on the grid of the chunk a point is in |

## Rules

- **A viewer needs its player.** A viewer whose player isn't set keeps nothing loaded.
- **What you put in a chunk is yours to remove.** Putting something in a chunk decides who is sent it; it doesn't
  destroy it when the chunk goes. Destroy it when the chunk is unloading, if it should leave the match too.
- **Dimensions are worlds apart.** A viewer sees only its own dimension's chunks. Change a viewer's dimension to move
  its player to another: the old chunks go after the linger, and the new ones are made and filled.
- **The server holds every loaded chunk**, and each player only those near them. So chunks don't go together with
  host migration (see [When the host leaves](network.md#when-the-host-leaves)).
- **Count nearby chunks locally** for a debug display. If a globally visible streamer changes a total
  whenever a distant player loads or unloads chunks, other players can't predict those changes.
  Their [projection repairs](visibility.md#predicting-without-a-secret) can rise even while they stand still.

- `Viewer->Dimension = 1` in simulated code moves its player between dimensions, and `Viewer->Radius` how far they are sent.
- `Chunks::Attach(Actor, Chunk)` puts an Actor in a chunk, on the lines right after its spawn or later.
- A command about something in a chunk runs for the players near it, and for the server
  ([who runs a command](commands.md#who-runs-a-command)).

## Rooms, areas and levels

A match is one world: its scene, and what code spawns into it. What a game calls its rooms or areas are parts of that
world, and an endless world of chunks is only one of them:

| You want | In the match |
|---|---|
| Rooms of a level, a house, an arena split in parts | Parts of the scene. Walls keep bodies apart; collision layers keep one part's bodies from touching another's ([Layers](physics.md#layers)) |
| To know who is in which room | A trigger for each room, and its touches ([Touches](physics.md#touches)) |
| A room players outside it can't see into | A visibility group for what's in it ([Hiding state from players](visibility.md)) |
| A big world, only the parts near players | Chunks, above |
| Worlds apart in one match (an instance per team) | Chunk dimensions: each team's viewers in a dimension of its own |
| Another level | A scene loaded by simulated code ([Restarting, the next level, and scenes beside each other](scene-loads.md)) |

Dimensions decide who is sent what, not what collides: put them apart in space too, or on other collision layers. A
room of [Networking](network.md#rooms-on-purrnets-relay) is a whole match: one room is one match.
