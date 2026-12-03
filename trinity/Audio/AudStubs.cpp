// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "AudStubs.h"

AudParameter::AudParameter( IRoot* )
{
}

AudEmitter::AudEmitter( IRoot* lockobj ) :
	m_scalingFactor( 1.0f ),
	m_minNormalizedScalingFactor( 1.0f ),
	m_maxNormalizedScalingFactor( 1.0f ),
	m_normalizeAttenuationScaling( false ),
	PARENTLOCK( m_parameters )
{
}

void AudEmitter::Initialize( const std::string& name, const std::wstring& prefix, const Vector3& )
{
	m_name = name;
	m_eventPrefix = prefix;
}

int AudEmitter::SetPosition( const Vector3&, const Vector3&, const Vector3& )
{
	return 0;
}

void AudEmitter::SetName( const std::string& name )
{
	m_name = name;
}

void AudEmitter::SetPrefix( const std::wstring& prefix )
{
	m_eventPrefix = prefix;
}

unsigned int AudEmitter::SendEvent( const std::wstring&, bool )
{
	return 0;
}

bool AudEmitter::SetSwitch( const std::wstring&, const std::wstring& )
{
	return false;
}

bool AudEmitter::SetRTPC( const std::wstring&, float )
{
	return false;
}

bool AudEmitter::SetAttenuationScalingFactor( const float scalingFactor )
{
	m_scalingFactor = scalingFactor;
	return true;
}

std::string AudEmitter::GetName()
{
	return m_name;
}

void AudEmitter::SetVisibility( bool )
{
}

void AudEmitter::Mute()
{
}

void AudEmitter::Unmute()
{
}

void AudEmitter::ForceCullingStateChange()
{
}

void AudEmitter::ReleaseForcedCullingState()
{
}

void AudEmitter::UpdatePlacement( const Vector3&, const Vector3&, const Vector3& )
{
}

void AudEmitter::SetParentBall( IRoot* )
{
}

AudEventKey::AudEventKey( IRoot* ) :
	m_time( 0.0f )
{
}

AudEventCurve::AudEventCurve( IRoot* lockobj ) :
	m_extrapolation( TRIEXT_CONSTANT ),
	PARENTLOCK( m_keys )
{
}

void AudEventCurve::UpdateValue( double )
{
}

StretchAudio::StretchAudio( IRoot* )
{
}

void StretchAudio::Start()
{
}

void StretchAudio::Stop()
{
}

void StretchAudio::Update( Vector3&, Vector3& )
{
}

ITr2AudEmitterPtr StretchAudio::FindEmitterByName( const char* name )
{
	for( const ITr2AudEmitterPtr& emitter : { m_sourceEmitter, m_destEmitter, m_stretchEmitter } )
	{
		if( emitter && emitter->GetName() == name )
		{
			return emitter;
		}
	}
	return nullptr;
}
