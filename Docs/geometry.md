<!-- Written by the framework's docs tool from its shared page geometry.md: edit that page and write it again, not this file. -->

# Procedural geometry

`Geometry.Mesh` builds a mesh in simulated code: boxes, spheres, cylinders and height grids added together, close
points welded, normals and tangents worked out. It is the match's own math, so a mesh made from the match's values
has the same bits on every machine. Hand it to a mesh collider to make it the ground, or to
`Navigation.NavMesh` to walk AI over it (see [Navigation](navigation.md)).

In Unreal it is `FMatchMesh`, with Z up and lengths in centimeters, and the ground is a Purr Body's.

```cpp
UCLASS()
class AIsland : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Triangles = 0;
	UPROPERTY() FVector Middle = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrBodyComponent> Body;

	AIsland() { Body = CreateDefaultSubobject<UPurrBodyComponent>(TEXT("Body")); }   // #include "PurrBody.h"

	ON(Spawned) void Build()
	{
		TArray<float> Heights;
		for (int32 Y = 0; Y <= 8; Y++)
		{
			for (int32 X = 0; X <= 8; X++) Heights.Add(25 * (X + Y));
		}

		FMatchMesh Mesh;
		Mesh.AddGrid(FVector::ZeroVector, FVector2D(1600, 1600), FIntPoint(8, 8), Heights);
		Mesh.AddCylinder(FVector(0, 0, 200), 150, 200, 8);
		Mesh.Weld(0.1f);
		Mesh.RecalculateNormals();

		Triangles = Mesh.TriangleCount();
		Middle = Mesh.GetBounds().GetCenter();
		Body->SetMesh(Mesh);
	}
};
```

A grid of 8 by 8 cells has 9 by 9 corners: its heights are one a corner, a row along x, then the next along z (or
none, for flat ground).

## What a mesh has

| Member | What it does |
|---|---|
| `AddBox(Center, Size)`, `AddSphere(Center, Radius, Segments, Rings)`, `AddCylinder(Center, Radius, Height, Segments)`, `AddGrid(Center, Size, Cells, Heights)` | Add a shape (`false`, and nothing added, for a size below zero or too many segments) |
| `Append(Other)` | Adds another mesh's triangles |
| `Transform(Offset, Rotation, Scale)` | Moves, turns and scales every vertex |
| `Weld(Tolerance)` | Makes vertices closer than `Tolerance` one, and gives how many went |
| `FlipWinding()` | Turns every triangle and normal over |
| `RecalculateNormals()`, `RecalculateTangents()` | Work out the normals, and the tangents from the UVs |
| `TriangleCount()`, `GetBounds()` (an `FBox`), `IsValid()` | What the mesh is |
| `Clear()` | Empties every list |
| `Vertices`, `Normals`, `Tangents`, `UVs`, `Indices` | Its lists, three indices a triangle |
| `GetTriangles()` | The indices as Unreal draws them, for this machine's code |

In a Blueprint they are nodes under Cheetah > Match > Mesh.

A mesh is its lists, which you may read and fill yourself as well as with the calls above: each vertex's position;
the indices, three a triangle, into the positions; and the normals, uvs and tangents (where the table above has
them), one a vertex or none at all (the calls that work them out fill them). A tangent's `w` is the sign of its
bitangent.

`IsValid()` says whether the lists agree: each per-vertex list empty or as long as the positions, every index in range,
every point finite.

Welding joins only vertices whose normals, uvs and tangents are equal as well as their positions, so tiles added one
by one (each with uvs from 0 to 1) never weld. A navigation mesh needs no weld: it joins triangles where their corners
meet ([A grid with blocked cells](navigation.md#a-grid-with-blocked-cells)).

A triangle's front is the side from which its corners go clockwise. Unreal draws the counterclockwise side as the
front. In this machine's code, give what draws it `GetTriangles()`:

```cpp
Mesh->CreateMeshSection(0, Ground.Vertices, Ground.GetTriangles(), Ground.Normals, Ground.UVs, {}, {}, false);   // a Procedural Mesh Component, in Tick
```

## The mesh as a collider

A mesh collider is a static body's shape: dynamic and kinematic bodies don't collide with one. Set it again whenever
the mesh changes, or clear it.

- `Body->SetMesh(Mesh)` on the Actor's **Purr Body** sets it (`SetMesh(Vertices, Indices)` from your own lists), and
  `Body->ClearMesh()` removes it. The body is Static from then on.
