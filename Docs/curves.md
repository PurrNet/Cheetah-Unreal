<!-- Written by the framework's docs tool from its shared page curves.md: edit that page and write it again, not this file. -->

# Curves

How fast a car turns as it goes faster, how a door eases open, how a shot's kick dies away: a shape a designer draws, and code
asks for its height at a time or a speed. Simulated code asks as any other code does, and every machine gets the same number.

```cpp
#pragma once

#include "Curves/CurveFloat.h"
#include "Simulated.h"
#include "Turbine.generated.h"

UCLASS()
class ATurbine : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) FRuntimeFloatCurve PowerByHeat;          // Drawn here, or an asset
	UPROPERTY(EditAnywhere) TObjectPtr<UCurveFloat> WhenOverheated;  // An asset
	UPROPERTY() float Heat = 0;
	UPROPERTY() float Power = 0;

	SIMULATE() void Run()
	{
		Heat = FMath::Min(Heat + 10 * Match::DeltaTime(), 100.0f);
		if (Heat >= 100 && WhenOverheated) Power = WhenOverheated->GetFloatValue(Heat);
		else Power = PowerByHeat.GetRichCurveConst()->Eval(Heat);
	}
};
```

The match has the curve as you drew it: its keys with their tangents and weights, and what comes before the first key and after
the last. They're read when purr builds the game.

**A curve is the same the whole match.** A simulated method that adds a key or moves one is refused. For another shape, draw a
second curve and choose between them, as the example does.

- `UCurveFloat`, `UCurveVector` and `UCurveLinearColor` assets, `FRuntimeFloatCurve`, `FRuntimeVectorCurve`,
  `FRuntimeCurveLinearColor` and `FRichCurve` can be in a simulated Actor or component, a `USTRUCT`, a `TArray` or a [data asset](scriptable-objects.md).
- Which curve a field holds is the match's: set it, keep it, or send it in a [command](commands.md).
- In a Blueprint's simulated graph, use **Get Float Value**, **Get Vector Value**, **Get Linear Color Value**,
  **Get Time Range** and **Get Curve Value**.
- For a curve that plays by itself, use a [Timeline](coroutines.md#timelines).
