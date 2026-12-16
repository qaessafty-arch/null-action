#pragma once

#include "CoreMinimal.h"

/**
 * Local climate, the same on every machine (built from the replicated clock and weather plus the
 * deterministic world shape). Used by survival (body heat), ballistics (wind drift) and fire (spread).
 *
 *   Air temperature = weather/time-of-day base + land (hot desert days, cold desert nights, cool peaks,
 *                     shaded forest) - 6.5 C per 1000 m of altitude.
 *   Felt temperature = air - wind chill (when cold) - wetness + sunshine (by day, in the open).
 */
namespace NAClimate
{
	/** Wind in m/s, a horizontal vector pointing where it blows to. */
	NULLACTION_API FVector Wind(const UObject* WorldContext);
	/** Air temperature (C) at a place, now. */
	NULLACTION_API float AirTemperature(const UObject* WorldContext, const FVector& Location);
	/** What the body feels (C) standing there: wind chill, sun, being wet. */
	NULLACTION_API float FeltTemperature(const UObject* WorldContext, const FVector& Location, bool bWet);
	/** Water temperature (C): mountain lakes and night water are cold. */
	NULLACTION_API float WaterTemperature(const UObject* WorldContext, const FVector& Location);
	/** 0..1 how readily vegetation burns here: dry desert grass high, wet or snowy ground low, rock/sand none. */
	NULLACTION_API float Flammability(const UObject* WorldContext, const FVector& Location);
}
