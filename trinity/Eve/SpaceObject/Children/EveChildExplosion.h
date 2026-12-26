// Copyright © 2016 CCP ehf.

#pragma once
#ifndef EveChildExplosion_H
#define EveChildExplosion_H

#include "EveChildContainer.h"

#include <memory>
#include <unordered_set>

BLUE_DECLARE( Tr2SphereShapeAttributeGenerator );
BLUE_DECLARE_VECTOR( Tr2SphereShapeAttributeGenerator );
BLUE_DECLARE( Tr2ParticleSystem );

class EveExplosionInstancePool;

// --------------------------------------------------------------------------------------
// Description:
//   EveChildExplosion is a specialized EveSpaceObject2 child class that creates an
//   explosion animation. The explosion contains multiple "local" explosions and a single
//   "global" explosion.
//   Each local and global explosion that plays is an instance copied from its template.
//   A copy shares the template's effects that hold no per-instance state. A finished
//   instance is reset and kept in a pool shared by every explosion with the same
//   templateKey, and the next explosion that needs it takes it instead of copying.
//   The settings explosionPoolSize and explosionShareEffects turn this off.
// --------------------------------------------------------------------------------------
BLUE_CLASS( EveChildExplosion ) :
	public EveChildContainer
{
public:
	EXPOSE_TO_BLUE();

	EveChildExplosion( IRoot* lockobj = nullptr );
	~EveChildExplosion();

	void Play();
	void Stop();
	void SetLocalExplosionTransforms( const std::vector<Matrix>& transforms );
	void AddLocalExplosionTransform( const Matrix& transform );
	void ClearLocalExplosionTransforms();
	void SetGlobalExplosionOffset( const Vector3& offset );

	// Fills the pool of this explosion's templateKey with fresh copies until each of its
	// templates has min( count, explosionPoolSize ) free instances. Returns the number of free
	// instances of the key afterwards. Does nothing with explosionPoolSize 0.
	uint32_t Prime( uint32_t count );
	// The free instances in the pool of this explosion's templateKey.
	std::vector<EveSpaceObjectChildPtr> GetPooledInstances();
	// Drops the free instances of this explosion's templateKey.
	void ClearPool();
	// Drops the free instances of every templateKey.
	void ClearAllPools();
	// Instance counts over all explosions since process start or ResetPoolStats: copied, reused,
	// returned and discarded (see EveExplosionInstancePool::Stats).
	std::map<std::string, uint64_t> GetPoolStats();
	// One count of GetPoolStats by name; 0 for an unknown name.
	uint64_t GetPoolStat( const std::string& name );
	void ResetPoolStats();
	// The effects the instances of this explosion's templates share with the templates instead
	// of copying them, with setting explosionShareEffects on.
	std::vector<IRootPtr> GetSharedEffects();

	void UpdateSyncronous( const EveUpdateContext& updateContext, const EveChildUpdateParams& params );
	void RegisterWithQuadRenderer( Tr2QuadRenderer & quadRenderer );


	//////////////////////////////////////////////////////////////////////////////////////
	// EveEntity
	void RegisterComponents() override;
	void UnRegisterComponents() override;

private:
	struct Transform
	{
		Quaternion rotation;
		Vector3 position;
	};

	// Which template an instance was made from: m_localExplosion or m_globalExplosion for index 0,
	// item index - 1 of m_localExplosions or m_globalExplosions otherwise.
	struct TemplateSlot
	{
		bool global;
		uint32_t index;
	};

	struct LiveInstance
	{
		IRoot* instance;
		TemplateSlot slot;
	};

	// What the copy override reads while one instance is copied.
	struct CopyContext
	{
		const EveChildExplosion* self;
		// Local instances share the objects under m_localExplosionShared; global ones copy them.
		bool shareLocalShared;
	};

	void CalculateExplosionTimes( uint32_t localExplosionCount );
	void EnsureTemplateCache();
	void FindSharedObjects();
	void FindShareableEffects( IRoot * templateRoot );
	bool IsShared( IRoot * object ) const;
	void SpawnLocalExplosion( const Matrix& transform );
	IRoot* GetTemplate( TemplateSlot slot ) const;
	std::string GetSlotName( TemplateSlot slot ) const;
	std::vector<TemplateSlot> GetTemplateSlots() const;
	EveExplosionInstancePool* GetPool();
	EveSpaceObjectChildPtr CopyTemplate( TemplateSlot slot, Transform * transform );
	EveSpaceObjectChildPtr AcquireInstance( TemplateSlot slot, Transform * transform );
	void ReleaseInstance( IRoot * instance );
	void ReleaseInstances( const std::vector<EveSpaceObjectChildPtr>& instances );
	bool ResetInstance( IRoot * instance, IRoot * templateRoot );
	bool AdoptLocalInstance( IRoot * instance, IRoot * sharedRoot );
	void MoveEmitters( IRoot * instance, const Transform& transform );
	static ICopier::OverrideResult CopyElement( IRoot * source, IRoot * *dest, ICopier * copier, void* context );
	static void UpdateEmitter( IRoot * source, IRoot * *dest, ICopier * copier, void* context );
	static void MoveEmitter( IRoot * object, const Transform& transform );

	// Delay from explosion start to the first "local" explosion in seconds
	float m_localExplosionDelay;
	// Maximum interval between local explosions in seconds
	float m_localExplosionInterval;
	// Coefficent to apply to m_localExplosionInterval for consecutive explosions
	float m_localExplosionIntervalFactor;
	// Store the localExplosion times in seconds so we can safely calculate the global explosion time
	std::vector<float> m_localExplosionTimes;
	// Delay from explosion start to the "global" explosion in seconds
	float m_globalExplosionDelay;
	float m_countdownToGlobalExplosionStart;
	// Time from the start of the explosion to the point when original model needs to be switched to the wreck
	float m_wreckSwitchTime;
	float m_wreckSwitchOffsetFromGlobalStart;
	// Total duration of a single local explosion
	float m_localDuration;
	// Duration of the global explosion
	float m_globalDuration;
	float m_totalDuration;



	// Child containing local explosion effect
	EveSpaceObjectChildPtr m_localExplosion;
	PEveSpaceObjectChildVector m_localExplosions;
	// Child containing shared parts of the local explosion effect (particle systems etc.)
	EveSpaceObjectChildPtr m_localExplosionShared;
	// Child containing global explosion effect
	EveSpaceObjectChildPtr m_globalExplosion;
	PEveSpaceObjectChildVector m_globalExplosions;
	PEveSpaceObjectChildVector m_globalExplosionInstances;
	EveChildContainerPtr m_globalExplosionContainer;

	// Transforms for local explosions
	TrackableStdVector<Matrix> m_localExplosionTransforms;
	// Cache of all blue objects in m_localExplosionShared
	TrackableStdHashSet<IRoot*> m_sharedObjects;
	// The particle systems among m_sharedObjects, cleared when playback stops
	std::vector<Tr2ParticleSystemPtr> m_sharedParticleSystems;
	// Effects of the templates that instances share instead of copying
	std::unordered_set<IRoot*> m_shareableEffects;
	// The template objects m_sharedObjects and m_shareableEffects were computed for; they are
	// recomputed when one of these is replaced
	std::vector<IRootPtr> m_templateSignature;

	// Key of the process-wide instance pool; an empty key uses m_ownPool
	std::string m_templateKey;
	std::string m_poolKey;
	std::shared_ptr<EveExplosionInstancePool> m_pool;
	std::shared_ptr<EveExplosionInstancePool> m_ownPool;
	// The instances playing now and their templates
	std::vector<LiveInstance> m_liveInstances;

	// Time since the start of playback
	float m_playTime;
	// Time to the next local explosion
	float m_nextLocalExplosionTime;
	// Time to the start of the global explosion
	float m_globalExplosionTime;
	// Index into m_localExplosionTransforms for the next local explosion
	size_t m_nextLocalExplosion;

	// Global explosion scaling
	Vector3 m_globalExplosionScaling;
	Vector3 m_globalExplosionOffset;

	// Local explosion scaling
	Vector3 m_localExplosionScaling;

	// Is the effect playing
	bool m_isPlaying;
};

TYPEDEF_BLUECLASS( EveChildExplosion );

#endif