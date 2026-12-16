#include "World/NAClimate.h"

#include "World/NATerrainManager.h"
#include "World/NAWorldEnvironment.h"

namespace
{
	const ANAWorldEnvironment* Env(const UObject* WorldContext)
	{
		return WorldContext ? ANAWorldEnvironment::Get(WorldContext) : nullptr;
	}
}

FVector NAClimate::Wind(const UObject* WorldContext)
{
	const ANAWorldEnvironment* Environment = Env(WorldContext);
	return Environment ? Environment->GetWind() : FVector(3.f, 0.f, 0.f);
}

float NAClimate::AirTemperature(const UObject* WorldContext, const FVector& Location)
{
	const ANAWorldEnvironment* Environment = Env(WorldContext);
	const float Base = Environment ? Environment->GetAmbientTemperature() : 18.f;
	const float Daylight = Environment ? Environment->GetDaylight() : 1.f;
	const NATerrain::FBiomeWeights Land = NATerrain::BiomeWeightsAt(Location.X, Location.Y);
	// Deserts swing hard: scorching days, cold clear nights. Peaks are cold; forest shade takes the edge off.
	const float DesertSwing = FMath::Lerp(-7.f, 17.f, Daylight);
	const float Forest = -1.5f * Daylight;
	const float LandOffset = Land.Desert * DesertSwing + Land.Mountains * -5.f + Land.Forest * Forest;
	const float Altitude = FMath::Max(0.f, static_cast<float>(Location.Z)) * 6.5e-5f; // 6.5 C per km (Z in cm).
	return Base + LandOffset - Altitude;
}

float NAClimate::FeltTemperature(const UObject* WorldContext, const FVector& Location, bool bWet)
{
	const ANAWorldEnvironment* Environment = Env(WorldContext);
	const float Air = AirTemperature(WorldContext, Location);
	const float WindSpeed = Wind(WorldContext).Size();
	float Felt = Air;
	if (Air < 12.f)
	{
		Felt -= FMath::Min(10.f, WindSpeed * 0.7f) * (12.f - FMath::Max(Air, -10.f)) / 22.f * 1.6f; // Wind chill.
	}
	if (bWet)
	{
		Felt -= Air < 25.f ? 4.f : 1.f; // Wet clothes steal heat (and cool you in the heat a little).
	}
	if (Environment)
	{
		Felt += 4.f * Environment->GetDaylight() * Environment->GetBlendedProfile().SunScale; // Sunshine.
	}
	return Felt;
}

float NAClimate::WaterTemperature(const UObject* WorldContext, const FVector& Location)
{
	// Water lags behind the air and never freezes solid in this game; high water is snow-melt cold.
	const float Air = AirTemperature(WorldContext, Location);
	return FMath::Clamp(Air * 0.6f + 4.f, 2.f, 26.f);
}

float NAClimate::Flammability(const UObject* WorldContext, const FVector& Location)
{
	const ANAWorldEnvironment* Environment = Env(WorldContext);
	const float Height = NATerrain::HeightAt(Location.X, Location.Y);
	if (Height < NATerrain::WaterLevel() + 60.f || Height > NATerrain::SnowLine() - 1000.f)
	{
		return 0.f; // Water, shore mud and the snowy peaks don't burn.
	}
	if (NATerrain::NormalAt(Location.X, Location.Y).Z < 0.78f)
	{
		return 0.f; // Bare rock cliffs.
	}
	const NATerrain::FBiomeWeights Land = NATerrain::BiomeWeightsAt(Location.X, Location.Y);
	// Fuel: dry grassland burns best, the forest floor well, sparse desert scrub a little, alpine grass less.
	float Fuel = Land.Grassland * 0.9f + Land.Forest * 0.75f + Land.Desert * 0.3f + Land.Mountains * 0.35f;
	if (Environment)
	{
		Fuel *= 1.f - Environment->GetGroundWetness() * 0.95f;
		Fuel *= 1.f - Environment->GetSnowCover();
		Fuel *= FMath::Clamp(0.6f + AirTemperature(WorldContext, Location) / 50.f, 0.4f, 1.3f); // Hot, dry days burn faster.
	}
	return FMath::Clamp(Fuel, 0.f, 1.f);
}
