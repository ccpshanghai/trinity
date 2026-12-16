// Copyright © 2026 CCP ehf.

// Telemetry zones for the AL's per-draw paths. The AL registers its own category, "trinityal",
// because it cannot call trinity's TrinityTelemetryCategory: TrinityALTest_vulkan links the AL alone.

#pragma once
#ifndef ALTelemetry_H
#define ALTelemetry_H

#include <cstdint>
#include <optional>

#include <CcpTelemetry.h>

/// The telemetry category every AL zone belongs to. Like any category it records only while it
/// is active (blue.statistics.SetActiveTelemetryCategories).
inline const CcpTelemetryCategory& TrinityALTelemetryCategory()
{
	static const CcpTelemetryCategory& category = CcpTelemetryCategoryRegister( "trinityal", CcpColor::DarkOrange ).first;
	return category;
}

/// A scoped telemetry zone that costs one call and no allocation while no capture runs.
/// A plain TelemetryZone allocates its state on construction even then, which on a path taken
/// several times per draw adds up to a measurable share of the frame.
class Tr2TelemetryZoneAL
{
public:
	Tr2TelemetryZoneAL( const char* name, const char* filename, uint32_t lineno )
	{
		// The category is looked up first so that it is registered from the first zone on, and a
		// caller can activate it before a capture starts.
		const CcpTelemetryCategory& category = TrinityALTelemetryCategory();
		if( CcpTelemetryIsStarted() )
		{
			m_zone.emplace( category, name, filename, lineno );
		}
	}

	/// Ends the zone before the scope does. Later calls do nothing.
	void End()
	{
		m_zone.reset();
	}

	Tr2TelemetryZoneAL( const Tr2TelemetryZoneAL& ) = delete;
	Tr2TelemetryZoneAL& operator=( const Tr2TelemetryZoneAL& ) = delete;

private:
	std::optional<TelemetryZone> m_zone;
};

/// Opens a zone named `name` (a string that outlives the zone) until the end of the scope.
#define TRINITYAL_ZONE( name ) Tr2TelemetryZoneAL CCP_ANONYMOUS_VARIABLE( trinityAlZone_ )( name, __FILE__, __LINE__ )

#endif
