// Copyright © 2026 CCP ehf.

#pragma once

// Inert stand-ins for the audio module's Blue classes (audio2), which this engine build does not link.
// Resource files that hold audio objects load with them and play no sound; engine code that creates
// an emitter by name (Tr2AudioStretchBase, EveSOF observers, EveChildAudio, AudioGameObject) gets one.
// AudGeometry is left out on purpose: EveSpaceObject2 and EveChildMesh tolerate its absence, and a
// registered one would copy every mesh's audio geometry for nothing.

#include <IBluePlacementObserver.h>
#include <IStretchAudio.h>
#include <ITr2AudEmitter.h>
#include <ITr2AudParentBall.h>
#include <ITriFunction.h>
#include <ITriConstants.h>

BLUE_CLASS( AudParameter ) :
	public IRoot
{
public:
	EXPOSE_TO_BLUE();
	AudParameter( IRoot* lockobj = nullptr );
};
BLUE_DECLARE_VECTOR( AudParameter );
TYPEDEF_BLUECLASS( AudParameter );

BLUE_CLASS( AudEmitter ) :
	public ITr2AudEmitter,
	public IBluePlacementObserver,
	public ITr2AudParentBall
{
public:
	EXPOSE_TO_BLUE();
	AudEmitter( IRoot* lockobj = nullptr );

	// ITr2AudEmitter
	void Initialize( const std::string& name, const std::wstring& prefix, const Vector3& position ) override;
	int SetPosition( const Vector3& front, const Vector3& top, const Vector3& pos ) override;
	void SetName( const std::string& name ) override;
	void SetPrefix( const std::wstring& prefix ) override;
	unsigned int SendEvent( const std::wstring& name, bool bypassPrefix = false ) override;
	bool SetSwitch( const std::wstring& switchGroup, const std::wstring& switchState ) override;
	bool SetRTPC( const std::wstring& rtpcName, float rtpcValue ) override;
	bool SetAttenuationScalingFactor( const float scalingFactor ) override;
	std::string GetName() override;
	void SetVisibility( bool visible ) override;
	void Mute() override;
	void Unmute() override;
	void ForceCullingStateChange() override;
	void ReleaseForcedCullingState() override;

	// IBluePlacementObserver
	void UpdatePlacement( const Vector3& front, const Vector3& top, const Vector3& pos ) override;

	// ITr2AudParentBall
	void SetParentBall( IRoot* ball ) override;

private:
	std::string m_name;
	std::wstring m_eventPrefix;
	float m_scalingFactor;
	float m_minNormalizedScalingFactor;
	float m_maxNormalizedScalingFactor;
	bool m_normalizeAttenuationScaling;
	PAudParameterVector m_parameters;
};
TYPEDEF_BLUECLASS( AudEmitter );

BLUE_CLASS( AudEventKey ) :
	public IRoot
{
public:
	EXPOSE_TO_BLUE();
	AudEventKey( IRoot* lockobj = nullptr );

	float m_time;
	std::wstring m_value;
};
BLUE_DECLARE_VECTOR( AudEventKey );
TYPEDEF_BLUECLASS( AudEventKey );

BLUE_CLASS( AudEventCurve ) :
	public ITriFunction
{
public:
	EXPOSE_TO_BLUE();
	AudEventCurve( IRoot* lockobj = nullptr );

	// ITriFunction: the keys would send their events to the observer's emitter; there is no sound.
	void UpdateValue( double time ) override;

private:
	std::string m_name;
	TRIEXTRAPOLATION m_extrapolation;
	PAudEventKeyVector m_keys;
	IRootPtr m_sourceTriObserver;
};
TYPEDEF_BLUECLASS( AudEventCurve );

BLUE_CLASS( StretchAudio ) :
	public IStretchAudio
{
public:
	EXPOSE_TO_BLUE();
	StretchAudio( IRoot* lockobj = nullptr );

	// IStretchAudio
	void Start() override;
	void Stop() override;
	void Update( Vector3& sourcePosition, Vector3& destPosition ) override;
	ITr2AudEmitterPtr FindEmitterByName( const char* name ) override;

private:
	ITr2AudEmitterPtr m_sourceEmitter;
	ITr2AudEmitterPtr m_destEmitter;
	ITr2AudEmitterPtr m_stretchEmitter;
};
TYPEDEF_BLUECLASS( StretchAudio );
