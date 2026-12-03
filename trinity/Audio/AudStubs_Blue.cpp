// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "AudStubs.h"
#include "TriConstants.h"

BLUE_DEFINE( AudParameter );
BLUE_DEFINE( AudEmitter );
BLUE_DEFINE( AudEventKey );
BLUE_DEFINE( AudEventCurve );
BLUE_DEFINE( StretchAudio );
BLUE_DEFINE_INTERFACE( ITr2AudParentBall );

const Be::ClassInfo* AudParameter::ExposeToBlue()
{
	EXPOSURE_BEGIN( AudParameter, "An audio parameter. This engine has no audio: it only loads." )
		MAP_INTERFACE( AudParameter )
	EXPOSURE_END()
}

const Be::ClassInfo* AudEmitter::ExposeToBlue()
{
	EXPOSURE_BEGIN( AudEmitter, "An audio emitter. This engine has no audio: it keeps its attributes and plays nothing." )
		MAP_INTERFACE( AudEmitter )
		MAP_INTERFACE( ITr2AudEmitter )
		MAP_INTERFACE( IBluePlacementObserver )
		MAP_INTERFACE( ITr2AudParentBall )
		MAP_ATTRIBUTE( "name", m_name, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "eventPrefix", m_eventPrefix, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "scalingFactor", m_scalingFactor, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "minNormalizedScalingFactor", m_minNormalizedScalingFactor, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "maxNormalizedScalingFactor", m_maxNormalizedScalingFactor, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "normalizeAttenuationScaling", m_normalizeAttenuationScaling, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "parameters", m_parameters, "", Be::READ | Be::PERSIST )
	EXPOSURE_END()
}

const Be::ClassInfo* AudEventKey::ExposeToBlue()
{
	EXPOSURE_BEGIN( AudEventKey, "A key of an audio event curve." )
		MAP_INTERFACE( AudEventKey )
		MAP_ATTRIBUTE( "time", m_time, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "value", m_value, "The audio event's name", Be::READWRITE | Be::PERSIST )
	EXPOSURE_END()
}

const Be::ClassInfo* AudEventCurve::ExposeToBlue()
{
	EXPOSURE_BEGIN( AudEventCurve, "A curve of audio events. This engine has no audio: its keys send nothing." )
		MAP_INTERFACE( AudEventCurve )
		MAP_INTERFACE( ITriFunction )
		MAP_ATTRIBUTE( "name", m_name, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE_WITH_CHOOSER( "extrapolation", m_extrapolation, "", Be::READWRITE | Be::PERSIST | Be::ENUM, TriExtrapolation )
		MAP_ATTRIBUTE( "keys", m_keys, "", Be::READ | Be::PERSIST )
		MAP_ATTRIBUTE( "sourceTriObserver", m_sourceTriObserver, "The observer whose emitter would play the events", Be::READWRITE | Be::PERSIST )
	EXPOSURE_END()
}

const Be::ClassInfo* StretchAudio::ExposeToBlue()
{
	EXPOSURE_BEGIN( StretchAudio, "A stretch effect's audio. This engine has no audio: it keeps its emitters and plays nothing." )
		MAP_INTERFACE( StretchAudio )
		MAP_INTERFACE( IStretchAudio )
		MAP_ATTRIBUTE( "sourceEmitter", m_sourceEmitter, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "destinationEmitter", m_destEmitter, "", Be::READWRITE | Be::PERSIST )
		MAP_ATTRIBUTE( "stretchEmitter", m_stretchEmitter, "", Be::READWRITE | Be::PERSIST )
	EXPOSURE_END()
}
