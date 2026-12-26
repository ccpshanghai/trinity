// Copyright © 2016 CCP ehf.

#include "StdAfx.h"
#include "EveChildExplosion.h"
#include "EveExplosionInstancePool.h"
#include "Eve/EveUpdateContext.h"
#include "Particle/Tr2SphereShapeAttributeGenerator.h"
#include "Particle/Tr2DynamicEmitter.h"
#include "Particle/Tr2GpuSharedEmitter.h"
#include "Particle/Tr2GpuUniqueEmitter.h"
#include "Particle/Tr2ParticleSystem.h"
#include "Curves/TriCurveSet.h"
#include "Controllers/Tr2Controller.h"
#include "Shader/Tr2Effect.h"
#include "TriSettingsRegistrar.h"

#include <Find.h>
#include <IBlueStructureList.h>
#include <BlueSharedString.h>
#include <functional>

// Free instances kept per template of a templateKey; 0 copies every instance and destroys it
// when it finishes.
uint32_t g_explosionPoolSize = 4;
TRI_REGISTER_SETTING( "explosionPoolSize", g_explosionPoolSize );

// Whether instances share the template effects that hold no per-instance state.
bool g_explosionShareEffects = true;
TRI_REGISTER_SETTING( "explosionShareEffects", g_explosionShareEffects );

namespace
{

IRoot* RootOf( IRoot* object )
{
	return object ? object->GetRootObject() : nullptr;
}

// Calls fn( child, embedded ) for each object a persisted member or a list or dict item of
// `object` holds. Embedded children (lists that are members) are passed as they are, other
// children as their root object.
template <typename Fn>
void ForEachPersistedChild( IRoot* object, const Fn& fn )
{
	EnumerateChildren(
		object,
		[&]( IRoot* child, auto, const Be::VarEntry* entry, auto ) {
			if( entry->mType == Be::IROOTPTR )
			{
				fn( RootOf( child ), false );
			}
			else
			{
				fn( child, true );
			}
		},
		[&]( IRoot* item, auto ) { fn( RootOf( item ), false ); },
		[&]( IRoot* item, auto ) { fn( RootOf( item ), false ); },
		[]( const Be::VarEntry* entry ) { return ( entry->mEditFlags & Be::PERSIST ) != 0; } );
}

// Calls fn( object ) once for `root` and each object it holds through persisted members,
// without entering objects for which skip( object ) is true.
template <typename Skip, typename Fn>
void ForEachObject( IRoot* root, const Skip& skip, const Fn& fn )
{
	std::unordered_set<IRoot*> visited;
	std::vector<IRoot*> stack{ root };
	while( !stack.empty() )
	{
		IRoot* object = stack.back();
		stack.pop_back();
		if( !visited.insert( object ).second )
		{
			continue;
		}
		fn( object );
		ForEachPersistedChild( object, [&]( IRoot* child, bool ) {
			if( child && !skip( child ) )
			{
				stack.push_back( child );
			}
		} );
	}
}

// Copies a persisted value member from `source` to `dest` when they differ. Returns whether it
// changed. Members that own memory other than strings (C strings, Python objects, weak references,
// binary blocks) are left alone.
bool RestoreValue( const Be::VarEntry* entry, Be::Var* dest, Be::Var* source )
{
	switch( entry->mType )
	{
	case Be::LONG:
	case Be::FLOAT:
	case Be::DOUBLE:
	case Be::BOOL:
	case Be::INT64:
	case Be::FLOATARRAY:
	case Be::DOUBLEARRAY:
	case Be::INTARRAY:
	case Be::BYTE:
	case Be::SHORT:
	case Be::ULONG:
	case Be::UINT64:
		if( memcmp( dest, source, entry->mSize ) == 0 )
		{
			return false;
		}
		memcpy( dest, source, entry->mSize );
		return true;
	case Be::CHARARRAY:
		if( strncmp( reinterpret_cast<const char*>( dest ), reinterpret_cast<const char*>( source ), entry->mSize ) == 0 )
		{
			return false;
		}
		memcpy( dest, source, entry->mSize );
		return true;
	case Be::STDSTRING:
	{
		auto& d = *reinterpret_cast<std::string*>( dest );
		auto& s = *reinterpret_cast<const std::string*>( source );
		if( d == s )
		{
			return false;
		}
		d = s;
		return true;
	}
	case Be::STDWSTRING:
	{
		auto& d = *reinterpret_cast<std::wstring*>( dest );
		auto& s = *reinterpret_cast<const std::wstring*>( source );
		if( d == s )
		{
			return false;
		}
		d = s;
		return true;
	}
	case Be::SHAREDSTRING:
	{
		auto& d = *reinterpret_cast<BlueSharedString*>( dest );
		auto& s = *reinterpret_cast<const BlueSharedString*>( source );
		if( d == s )
		{
			return false;
		}
		d = s;
		return true;
	}
	default:
		return false;
	}
}

// Walks a template and a copy of it side by side: the same class, the same persisted members and
// the same list lengths. Objects for which isShared() is true on either side are not entered.
// With restoreValues, the copy's persisted values are set back to the template's, and a member
// with the NOTIFY flag tells its object as a script assignment would. onPair( template, copy ) runs
// after the children of each pair of non-embedded objects.
class ParallelWalk
{
public:
	using IsShared = std::function<bool( IRoot* )>;
	using OnPair = std::function<void( IRoot*, IRoot* )>;

	ParallelWalk( bool restoreValues, IsShared isShared, OnPair onPair ) :
		m_restoreValues( restoreValues ),
		m_isShared( std::move( isShared ) ),
		m_onPair( std::move( onPair ) )
	{
	}

	// False when the two trees differ in shape; the copy may then be partly restored.
	bool Run( IRoot* templateRoot, IRoot* copyRoot )
	{
		return Walk( RootOf( templateRoot ), RootOf( copyRoot ), false );
	}

private:
	bool Skip( IRoot* a, IRoot* b ) const
	{
		return a == b || ( m_isShared && ( m_isShared( a ) || m_isShared( b ) ) );
	}

	bool WalkReference( IRoot* a, IRoot* b )
	{
		a = RootOf( a );
		b = RootOf( b );
		if( !a && !b )
		{
			return true;
		}
		if( !a || !b )
		{
			return false;
		}
		return Skip( a, b ) || Walk( a, b, false );
	}

	bool Walk( IRoot* a, IRoot* b, bool embedded )
	{
		if( !m_visited.insert( b ).second )
		{
			return true;
		}
		if( a->ClassType() != b->ClassType() )
		{
			return false;
		}
		INotifyPtr notify;
		if( !embedded && m_restoreValues )
		{
			notify = BlueCastPtr( b );
		}
		const Be::ClassInfo* type = a->ClassType();
		for( ssize_t xtraoffs = 0; type; xtraoffs += type->mOffsetToParent, type = type->mParentClassInfo )
		{
			for( const Be::VarEntry* entry = type->mMemberTable; entry->mName; entry++ )
			{
				if( !( entry->mEditFlags & Be::PERSIST ) || !entry->mSize )
				{
					continue;
				}
				Be::Var* source = BLUEMAPMEMBEROFFSET( a, entry, type, xtraoffs );
				Be::Var* dest = BLUEMAPMEMBEROFFSET( b, entry, type, xtraoffs );
				if( entry->mType == Be::IROOTPTR )
				{
					if( !WalkReference( source->mIRootPtr, dest->mIRootPtr ) )
					{
						return false;
					}
				}
				else if( entry->mType == Be::IROOT )
				{
					if( !Walk( reinterpret_cast<IRoot*>( source ), reinterpret_cast<IRoot*>( dest ), true ) )
					{
						return false;
					}
				}
				else if( m_restoreValues && RestoreValue( entry, dest, source ) && ( entry->mEditFlags & Be::NOTIFY ) && notify )
				{
					notify->OnModified( dest );
				}
			}
		}
		if( IListPtr listA = BlueCastPtr( a ) )
		{
			IListPtr listB = BlueCastPtr( b );
			if( !listB || listA->GetSize() != listB->GetSize() )
			{
				return false;
			}
			for( ssize_t i = 0; i < listA->GetSize(); ++i )
			{
				if( !WalkReference( listA->GetAt( i ), listB->GetAt( i ) ) )
				{
					return false;
				}
			}
		}
		if( !embedded && m_onPair )
		{
			m_onPair( a, b );
		}
		return true;
	}

	bool m_restoreValues;
	IsShared m_isShared;
	OnPair m_onPair;
	std::unordered_set<IRoot*> m_visited;
};

// Repoints every persisted reference and list item in the tree of `root` that targets a key of
// `replacements` to its value. Does not enter the keys, the values or objects for which
// isShared() is true.
void ReplaceReferences( IRoot* root, const std::unordered_map<IRoot*, IRoot*>& replacements, const std::function<bool( IRoot* )>& isShared )
{
	static const Be::IID irootType( "IRoot" );
	std::unordered_set<IRoot*> targets;
	for( auto& it : replacements )
	{
		targets.insert( it.first );
		targets.insert( it.second );
	}
	std::unordered_set<IRoot*> visited;
	std::vector<std::pair<IRoot*, bool>> stack{ { RootOf( root ), false } };
	auto push = [&]( IRoot* child, bool embedded ) {
		if( child && !targets.count( child ) && !isShared( child ) )
		{
			stack.emplace_back( child, embedded );
		}
	};
	while( !stack.empty() )
	{
		auto [object, embedded] = stack.back();
		stack.pop_back();
		if( !visited.insert( object ).second )
		{
			continue;
		}
		INotifyPtr notify;
		if( !embedded )
		{
			notify = BlueCastPtr( object );
		}
		const Be::ClassInfo* type = object->ClassType();
		for( ssize_t xtraoffs = 0; type; xtraoffs += type->mOffsetToParent, type = type->mParentClassInfo )
		{
			for( const Be::VarEntry* entry = type->mMemberTable; entry->mName; entry++ )
			{
				if( !( entry->mEditFlags & Be::PERSIST ) || !entry->mSize )
				{
					continue;
				}
				Be::Var* value = BLUEMAPMEMBEROFFSET( object, entry, type, xtraoffs );
				if( entry->mType == Be::IROOT )
				{
					push( reinterpret_cast<IRoot*>( value ), true );
					continue;
				}
				if( entry->mType != Be::IROOTPTR || !value->mIRootPtr )
				{
					continue;
				}
				auto found = replacements.find( RootOf( value->mIRootPtr ) );
				if( found == replacements.end() )
				{
					push( RootOf( value->mIRootPtr ), false );
					continue;
				}
				IRoot* replacement = nullptr;
				if( !found->second->QueryInterface( entry->mIID ? *entry->mIID : irootType, (void**)&replacement ) )
				{
					continue;
				}
				IRoot* old = value->mIRootPtr;
				value->mIRootPtr = replacement;
				old->Unlock();
				if( ( entry->mEditFlags & Be::NOTIFY ) && notify )
				{
					notify->OnModified( value );
				}
			}
		}
		if( IListPtr list = BlueCastPtr( object ) )
		{
			for( ssize_t i = 0; i < list->GetSize(); ++i )
			{
				IRoot* item = RootOf( list->GetAt( i ) );
				auto found = replacements.find( item );
				if( found == replacements.end() )
				{
					push( item, false );
				}
				else if( list->Remove( i ) )
				{
					list->Insert( i, found->second );
				}
			}
		}
	}
}

// Puts the playback state that copying does not carry (curve sets, emitters, controllers and
// particles) back to where a fresh copy starts. Runs after the persisted values were restored:
// a particle system's maxParticleCount is then the template's, written raw, and its buffers are
// rebuilt to match.
void ResetRuntimeState( IRoot* object )
{
	if( TriCurveSetPtr curveSet = BlueCastPtr( object ) )
	{
		curveSet->ResetForReuse();
	}
	else if( Tr2DynamicEmitterPtr emitter = BlueCastPtr( object ) )
	{
		emitter->ResetForReuse();
	}
	else if( Tr2GpuUniqueEmitterPtr uniqueEmitter = BlueCastPtr( object ) )
	{
		uniqueEmitter->ResetForReuse();
	}
	else if( Tr2GpuSharedEmitterPtr sharedEmitter = BlueCastPtr( object ) )
	{
		sharedEmitter->ResetForReuse();
	}
	else if( Tr2ControllerPtr controller = BlueCastPtr( object ) )
	{
		controller->ResetForReuse();
	}
	else if( Tr2ParticleSystemPtr particleSystem = BlueCastPtr( object ) )
	{
		particleSystem->ResetForReuse();
	}
}

const char* ClassName( IRoot* object )
{
	return object->ClassType()->mClassId->GetName();
}

// Effect parameters whose value lives in the parameter and changes only when something writes it.
bool IsStaticParameter( IRoot* object )
{
	static const std::unordered_set<std::string> names = {
		"Tr2FloatParameter",
		"Tr2Vector2Parameter",
		"Tr2Vector3Parameter",
		"Tr2Vector4Parameter",
		"Tr2Matrix4Parameter",
		"TriFloatArrayParameter",
		"TriTextureParameter",
	};
	return names.count( ClassName( object ) ) != 0;
}

// Holders that only read their effect when they draw.
bool IsPlainEffectHolder( IRoot* object )
{
	static const std::unordered_set<std::string> names = { "Tr2MeshArea", "EveChildQuad" };
	return names.count( ClassName( object ) ) != 0;
}

}

EveChildExplosion::EveChildExplosion( IRoot* lockobj ) :
	EveChildContainer( lockobj ),
	PARENTLOCK( m_localExplosions ),
	PARENTLOCK( m_globalExplosions ),
	PARENTLOCK( m_globalExplosionInstances ),
	m_localExplosionDelay( 0.f ),
	m_localExplosionInterval( 1.f ),
	m_localExplosionIntervalFactor( 1.f ),
	m_globalExplosionDelay( 0.f ),
	m_wreckSwitchTime( 0.f ),
	m_wreckSwitchOffsetFromGlobalStart( 0.f ),
	m_localDuration( 0.f ),
	m_globalDuration( 0.f ),
	m_totalDuration( 0.f ),
	m_localExplosionTransforms( "EveExplosion::m_localExplosionOrigins" ),
	m_sharedObjects( "EveExplosion::m_sharedObjects" ),
	m_playTime( 0.f ),
	m_nextLocalExplosionTime( 0.f ),
	m_globalExplosionTime( 0.f ),
	m_countdownToGlobalExplosionStart( 0.f ),
	m_nextLocalExplosion( 0 ),
	m_isPlaying( false ),
	m_globalExplosionScaling( 1.0f, 1.0f, 1.0f ),
	m_localExplosionScaling( 1.0f, 1.0f, 1.0f ),
	m_globalExplosionOffset( 0.0f, 0.0f, 0.0f )
{
}

EveChildExplosion::~EveChildExplosion()
{
}

// --------------------------------------------------------------------------------
// Description:
//    Registers itself and its children with the scene registration container.
//    This is so we don't have to traverse the tree every frame
// --------------------------------------------------------------------------------
void EveChildExplosion::RegisterComponents()
{
	EveChildContainer::RegisterComponents();
}

// --------------------------------------------------------------------------------
// Description:
//    Unregisters itself and its children with the scene registration container.
// --------------------------------------------------------------------------------
void EveChildExplosion::UnRegisterComponents()
{
	// manually unregister the global explosion container
	if( m_globalExplosionContainer )
	{
		if( EveEntityPtr entity = BlueCastPtr( m_globalExplosionContainer ) )
		{
			entity->UnRegister( GetComponentRegistry() );
		}
	}
	EveChildContainer::UnRegisterComponents();
}

// --------------------------------------------------------------------------------------
// Description:
//   Starts explosion playback
// --------------------------------------------------------------------------------------
void EveChildExplosion::Play()
{
	Stop();
	if( !m_localExplosion && !m_globalExplosion && m_localExplosions.empty() && m_globalExplosions.empty() )
	{
		return;
	}

	m_nextLocalExplosionTime = m_localExplosionDelay;
	m_nextLocalExplosion = 0;
	m_objects.Append( m_localExplosionShared );
	EnsureTemplateCache();
	CalculateExplosionTimes( uint32_t( m_localExplosionTransforms.size() ) );
	m_playTime = 0;
	m_countdownToGlobalExplosionStart = m_globalExplosionTime;

	RebuildLocalTransform();
	m_isPlaying = true;
}

// --------------------------------------------------------------------------------------
// Description:
//   Stops explosion playback. The playing instances go back to the pool of templateKey.
// --------------------------------------------------------------------------------------
void EveChildExplosion::Stop()
{
	// manually unregister the global explosion container
	if( this->IsInRegistry() )
	{
		UnRegisterComponents();
	}
	std::vector<EveSpaceObjectChildPtr> finished;
	for( auto& object : m_objects )
	{
		if( object != m_localExplosionShared && object != m_globalExplosionContainer )
		{
			finished.emplace_back( object );
		}
	}
	m_objects.Clear();
	if( m_globalExplosionContainer )
	{
		// A pooled instance must not stay a child of the container, which scripts may still hold.
		m_globalExplosionContainer->m_objects.Clear();
	}
	for( auto& instance : m_globalExplosionInstances )
	{
		finished.emplace_back( instance );
	}
	m_isPlaying = false;
	m_globalExplosionInstances.Clear();
	m_globalExplosionContainer.Unlock();
	ReleaseInstances( finished );

	// Particles the shared systems still hold would otherwise show at the start of the next playback.
	for( auto& particleSystem : m_sharedParticleSystems )
	{
		particleSystem->ClearParticles();
	}
}

// --------------------------------------------------------------------------------------
// Description:
//   Calculates the local explosion and global explosion start times
// --------------------------------------------------------------------------------------
void EveChildExplosion::CalculateExplosionTimes( uint32_t localExplosionCount )
{
	m_localExplosionTimes.clear();
	float timeUntilLastLocalExplosion = 0.f;
	m_globalExplosionTime = 0.f;
	m_totalDuration = 0.f;

	if( localExplosionCount != 0 )
	{
		timeUntilLastLocalExplosion += m_localExplosionDelay;
		m_globalExplosionTime += m_globalExplosionDelay;
	}

	for( uint32_t i = 0; i < localExplosionCount; i++ )
	{
		auto explosionTime = std::pow( m_localExplosionIntervalFactor, float( i ) ) *
			m_localExplosionInterval * float( rand() ) / float( RAND_MAX );

		m_localExplosionTimes.push_back( explosionTime );
		timeUntilLastLocalExplosion += explosionTime;
	}
	float totalLocalDuration = m_localDuration + timeUntilLastLocalExplosion;
	m_globalExplosionTime += timeUntilLastLocalExplosion;

	// max this because we might have explosions that do not have a global explosion
	m_totalDuration = max( totalLocalDuration, m_globalExplosionTime + m_globalDuration );

	m_wreckSwitchTime = m_globalExplosionTime + m_wreckSwitchOffsetFromGlobalStart;
}

// --------------------------------------------------------------------------------------
// Description:
//   Assigns transforms to be used for local explosions
// Arguments:
//   transforms - Transforms for local explosions
// --------------------------------------------------------------------------------------
void EveChildExplosion::SetLocalExplosionTransforms( const std::vector<Matrix>& transforms )
{

	m_localExplosionTransforms.clear();
	m_localExplosionTransforms.insert(
		m_localExplosionTransforms.begin(),
		transforms.begin(),
		transforms.end() );
}

void EveChildExplosion::AddLocalExplosionTransform( const Matrix& transform )
{
	m_localExplosionTransforms.push_back( transform );
}

void EveChildExplosion::ClearLocalExplosionTransforms()
{
	m_localExplosionTransforms.clear();
}

// --------------------------------------------------------------------------------------
// Description:
//   Assigns a offset to use as an offset for the global explosion
//   This offset will be scaled by the inverse of the parent scale, so it is positioned
//	 correctly
// Arguments:
//   offset - The offset to use
// --------------------------------------------------------------------------------------
void EveChildExplosion::SetGlobalExplosionOffset( const Vector3& offset )
{
	m_globalExplosionOffset = offset;
	m_globalExplosionOffset.x /= this->m_scaling.x;
	m_globalExplosionOffset.y /= this->m_scaling.y;
	m_globalExplosionOffset.z /= this->m_scaling.z;
}

// --------------------------------------------------------------------------------------
// Description:
//   Implements EveSpaceObjectChild interface. If the effect is playing this function
//   spawns explosions.
// --------------------------------------------------------------------------------------
void EveChildExplosion::UpdateSyncronous( const EveUpdateContext& updateContext, const EveChildUpdateParams& params )
{
	if( m_isPlaying )
	{
		auto dt = updateContext.GetDeltaT();
		m_playTime += dt;
		if( m_localExplosion || !m_localExplosions.empty() )
		{
			// we only want to remove the small explosions if there is a big explosion
			if( m_wreckSwitchTime > 0 && m_playTime > m_wreckSwitchTime && m_globalDuration > 0 )
			{
				m_nextLocalExplosion = m_localExplosionTransforms.size();
				std::vector<EveSpaceObjectChildPtr> finished;
				for( size_t i = 0; i < m_objects.size(); )
				{
					if( m_objects[i] != m_globalExplosionContainer && m_objects[i] != m_localExplosionShared )
					{
						finished.emplace_back( m_objects[i] );
						m_objects.Remove( i );
					}
					else
					{
						++i;
					}
				}
				ReleaseInstances( finished );
			}

			while( m_nextLocalExplosionTime < dt && m_nextLocalExplosion < m_localExplosionTransforms.size() )
			{
				XMVECTOR det;
				Matrix transform = m_localExplosionTransforms[m_nextLocalExplosion];
				transform.GetTranslation() = XMVector3TransformCoord( transform.GetTranslation(), XMMatrixInverse( &det, m_localTransform ) );
				SpawnLocalExplosion( transform );
				m_nextLocalExplosion++;
				if( m_nextLocalExplosion < m_localExplosionTransforms.size() )
				{
					m_nextLocalExplosionTime = m_localExplosionTimes[m_nextLocalExplosion];
				}
			}

			m_nextLocalExplosionTime -= dt;
		}
		if( m_globalExplosion || !m_globalExplosions.empty() )
		{
			m_countdownToGlobalExplosionStart -= dt;
		}
		if( m_globalExplosion )
		{
			if( m_countdownToGlobalExplosionStart < 0 )
			{
				if( m_globalExplosionInstances.empty() )
				{
					if( EveSpaceObjectChildPtr instance = AcquireInstance( { true, 0 }, nullptr ) )
					{
						Quaternion rotation = Quaternion( 0.0, 0.0, 0.0, 1.0 );

						m_globalExplosionContainer.CreateInstance();
						m_globalExplosionContainer->SetupWithStaticRotation( &m_globalExplosionScaling, &rotation, &m_globalExplosionOffset, TR2_LOD_LOW );

						m_globalExplosionContainer->m_objects.Append( instance );

						m_objects.Append( m_globalExplosionContainer->GetRawRoot() );
						m_globalExplosionInstances.Append( instance );
					}

					// manually register the container, since it has now been created
					if( this->IsInRegistry() && !m_globalExplosionContainer->IsInRegistry() )
					{
						if( EveEntityPtr entity = BlueCastPtr( m_globalExplosionContainer ) )
						{
							entity->Register( this->GetComponentRegistry() );
						}
					}
				}
			}
		}
		if( !m_globalExplosions.empty() )
		{
			if( m_countdownToGlobalExplosionStart < 0 )
			{
				if( m_globalExplosionInstances.empty() )
				{
					m_globalExplosionContainer.CreateInstance();

					for( uint32_t i = 0; i < m_globalExplosions.size(); ++i )
					{
						if( EveSpaceObjectChildPtr instance = AcquireInstance( { true, i + 1 }, nullptr ) )
						{
							m_globalExplosionContainer->m_objects.Append( instance );
							m_globalExplosionInstances.Append( instance );
						}
					}

					// manually register the container, since it has now been created
					if( this->IsInRegistry() && !m_globalExplosionContainer->IsInRegistry() )
					{
						if( EveEntityPtr entity = BlueCastPtr( m_globalExplosionContainer ) )
						{
							entity->Register( this->GetComponentRegistry() );
						}
					}

					m_objects.Append( m_globalExplosionContainer->GetRawRoot() );
				}
			}
		}

		if( m_playTime > m_totalDuration )
		{
			Stop();
		}
	}
	EveChildContainer::UpdateSyncronous( updateContext, params );
}

void EveChildExplosion::RegisterWithQuadRenderer( Tr2QuadRenderer& quadRenderer )
{
	for( auto it = m_localExplosions.begin(); it != m_localExplosions.end(); ++it )
	{
		( *it )->RegisterWithQuadRenderer( quadRenderer );
	}
	if( m_localExplosionShared )
	{
		m_localExplosionShared->RegisterWithQuadRenderer( quadRenderer );
	}
	if( m_globalExplosion )
	{
		m_globalExplosion->RegisterWithQuadRenderer( quadRenderer );
	}
	for( auto it = m_globalExplosions.begin(); it != m_globalExplosions.end(); ++it )
	{
		( *it )->RegisterWithQuadRenderer( quadRenderer );
	}
}

// --------------------------------------------------------------------------------------
// Description:
//   Computes m_sharedObjects and m_shareableEffects when the explosion has none yet or one of
//   its template objects was replaced. Edits inside a template after its first playback are
//   not seen.
// --------------------------------------------------------------------------------------
void EveChildExplosion::EnsureTemplateCache()
{
	std::vector<IRootPtr> signature{ RootOf( m_localExplosionShared ), RootOf( m_localExplosion ), RootOf( m_globalExplosion ) };
	for( auto& child : m_localExplosions )
	{
		signature.emplace_back( RootOf( child ) );
	}
	for( auto& child : m_globalExplosions )
	{
		signature.emplace_back( RootOf( child ) );
	}
	if( signature == m_templateSignature )
	{
		return;
	}
	m_templateSignature = std::move( signature );
	FindSharedObjects();
	m_shareableEffects.clear();
	for( auto slot : GetTemplateSlots() )
	{
		FindShareableEffects( GetTemplate( slot ) );
	}
}

// --------------------------------------------------------------------------------------
// Description:
//   Puts every object under m_localExplosionShared into m_sharedObjects, and its particle
//   systems into m_sharedParticleSystems.
// --------------------------------------------------------------------------------------
void EveChildExplosion::FindSharedObjects()
{
	m_sharedObjects.clear();
	m_sharedParticleSystems.clear();
	if( !m_localExplosionShared )
	{
		return;
	}
	ForEachObject(
		RootOf( m_localExplosionShared ),
		[]( IRoot* ) { return false; },
		[this]( IRoot* object ) {
			m_sharedObjects.insert( object );
			if( Tr2ParticleSystemPtr particleSystem = BlueCastPtr( object ) )
			{
				m_sharedParticleSystems.emplace_back( particleSystem );
			}
		} );
}

// --------------------------------------------------------------------------------------
// Description:
//   Adds to m_shareableEffects the effects of `templateRoot` that no instance changes, so
//   that instances can share them. An effect qualifies when:
//   - the template has no controller, since controller actions reach objects by path;
//   - every parameter and resource of the effect is a plain value or texture parameter;
//   - only mesh areas and quads hold the effect, and nothing outside the effect holds
//     its parameters, which rules out curve bindings and other writers.
// --------------------------------------------------------------------------------------
void EveChildExplosion::FindShareableEffects( IRoot* templateRoot )
{
	if( !templateRoot )
	{
		return;
	}
	auto isShared = [this]( IRoot* object ) { return m_sharedObjects.count( object ) != 0; };
	std::unordered_map<IRoot*, std::vector<IRoot*>> holders;
	std::vector<IRoot*> effects;
	bool hasController = false;
	ForEachObject( RootOf( templateRoot ), isShared, [&]( IRoot* object ) {
		if( ITr2ControllerPtr controller = BlueCastPtr( object ) )
		{
			hasController = true;
		}
		if( Tr2EffectPtr effect = BlueCastPtr( object ) )
		{
			effects.push_back( object );
		}
		ForEachPersistedChild( object, [&]( IRoot* child, bool embedded ) {
			if( child && !embedded )
			{
				holders[child].push_back( object );
			}
		} );
	} );
	if( hasController )
	{
		return;
	}
	for( IRoot* effect : effects )
	{
		std::unordered_set<IRoot*> parts;
		bool plain = true;
		ForEachObject( effect, isShared, [&]( IRoot* object ) {
			parts.insert( object );
			if( object != effect && !IsStaticParameter( object ) && !IListPtr( BlueCastPtr( object ) ) && !IBlueStructureListPtr( BlueCastPtr( object ) ) )
			{
				plain = false;
			}
		} );
		if( !plain )
		{
			continue;
		}
		for( IRoot* holder : holders[effect] )
		{
			if( !IsPlainEffectHolder( holder ) )
			{
				plain = false;
			}
		}
		for( IRoot* part : parts )
		{
			if( part == effect )
			{
				continue;
			}
			for( IRoot* holder : holders[part] )
			{
				if( !parts.count( holder ) )
				{
					plain = false;
				}
			}
		}
		if( plain )
		{
			m_shareableEffects.insert( effect );
		}
	}
}

bool EveChildExplosion::IsShared( IRoot* object ) const
{
	return m_sharedObjects.count( object ) != 0 || m_shareableEffects.count( object ) != 0;
}

// --------------------------------------------------------------------------------------
// Description:
//   Callback for BeClasses->CopyTo. A local explosion instance keeps the references to the
//   shared part of the local explosion, and every instance keeps the references to the
//   template's shareable effects (with setting explosionShareEffects).
// Arguments:
//   source - Source object to copy
//   dest - Pointer to the destination object
//   copier - ICopier instance (unused)
//   context - Callback context (CopyContext pointer)
// --------------------------------------------------------------------------------------
ICopier::OverrideResult EveChildExplosion::CopyElement( IRoot* source, IRoot** dest, ICopier* copier, void* context )
{
	source = RootOf( source );
	auto& copy = *static_cast<CopyContext*>( context );
	bool shared = ( copy.shareLocalShared && copy.self->m_sharedObjects.count( source ) ) ||
		( g_explosionShareEffects && copy.self->m_shareableEffects.count( source ) );
	if( !shared )
	{
		// if not a shared object, let the ICopier handle it
		return ICopier::FALLBACK;
	}
	// otherwise leave it untouched
	if( *dest )
	{
		( *dest )->Unlock();
	}
	*dest = source;
	if( source )
	{
		source->Lock();
	}
	return ICopier::SUCCESS;
}

// --------------------------------------------------------------------------------------
// Description:
//   Post-copy callback for BeClasses->CopyTo. Moves each newly copied
//   Tr2SphereShapeAttributeGenerator by the local explosion transform, so that particle
//   emitters can still work with shared particle systems.
// Arguments:
//   source - Source object to copy (unused)
//   dest - Pointer to the destination object
//   copier - ICopier instance (unused)
//   context - Callback context (EveExplosion::Transform pointer)
// --------------------------------------------------------------------------------------
void EveChildExplosion::UpdateEmitter( IRoot* source, IRoot** dest, ICopier* copier, void* context )
{
	MoveEmitter( *dest, *static_cast<Transform*>( context ) );
}

void EveChildExplosion::MoveEmitter( IRoot* object, const Transform& transform )
{
	if( Tr2SphereShapeAttributeGeneratorPtr generator = BlueCastPtr( object ) )
	{
		Vector3 position;
		Quaternion rotation;
		generator->GetTransform( position, rotation );
		position = XMQuaternionMultiply( transform.rotation,
										 XMQuaternionMultiply( position, XMQuaternionConjugate( transform.rotation ) ) );
		rotation = XMQuaternionMultiply( transform.rotation, rotation );
		generator->SetTransform( position + transform.position, rotation );
	}
}

// --------------------------------------------------------------------------------------
// Description:
//   Moves the emitters of a reused instance, which ResetInstance put back at their template
//   positions, the way UpdateEmitter moves those of a fresh copy.
// --------------------------------------------------------------------------------------
void EveChildExplosion::MoveEmitters( IRoot* instance, const Transform& transform )
{
	ForEachObject(
		RootOf( instance ),
		[this]( IRoot* object ) { return IsShared( object ); },
		[&]( IRoot* object ) { MoveEmitter( object, transform ); } );
}

// --------------------------------------------------------------------------------------
// Description:
//   Creates a new local explosion.
// Arguments:
//   transform - Local explosion transform
// --------------------------------------------------------------------------------------
void EveChildExplosion::SpawnLocalExplosion( const Matrix& transform )
{
	if( !m_localExplosion && m_localExplosions.empty() )
	{
		return;
	}
	Transform t;
	Vector3 scale;
	Decompose( scale, t.rotation, t.position, transform );

	TemplateSlot slot{ false, 0 };
	if( !m_localExplosions.empty() )
	{
		slot.index = uint32_t( rand() % m_localExplosions.size() ) + 1;
	}
	EveSpaceObjectChildPtr instance = AcquireInstance( slot, &t );
	if( !instance )
	{
		return;
	}
	instance->Setup( &scale, &t.rotation, &t.position, TR2_LOD_LOW );
	m_objects.Append( instance );
}

IRoot* EveChildExplosion::GetTemplate( TemplateSlot slot ) const
{
	auto& single = slot.global ? m_globalExplosion : m_localExplosion;
	auto& list = slot.global ? m_globalExplosions : m_localExplosions;
	if( slot.index == 0 )
	{
		return single;
	}
	if( slot.index > list.size() )
	{
		return nullptr;
	}
	return const_cast<EveSpaceObjectChild*>( list[slot.index - 1] );
}

std::string EveChildExplosion::GetSlotName( TemplateSlot slot ) const
{
	return ( slot.global ? "global/" : "local/" ) + std::to_string( slot.index );
}

std::vector<EveChildExplosion::TemplateSlot> EveChildExplosion::GetTemplateSlots() const
{
	std::vector<TemplateSlot> slots;
	for( bool global : { false, true } )
	{
		auto& list = global ? m_globalExplosions : m_localExplosions;
		if( global ? bool( m_globalExplosion ) : bool( m_localExplosion ) )
		{
			slots.push_back( { global, 0 } );
		}
		for( uint32_t i = 0; i < list.size(); ++i )
		{
			slots.push_back( { global, i + 1 } );
		}
	}
	return slots;
}

EveExplosionInstancePool* EveChildExplosion::GetPool()
{
	if( m_templateKey.empty() )
	{
		if( !m_ownPool )
		{
			m_ownPool = std::make_shared<EveExplosionInstancePool>();
		}
		return m_ownPool.get();
	}
	if( !m_pool || m_poolKey != m_templateKey )
	{
		m_pool = EveExplosionInstancePool::ForKey( m_templateKey );
		m_poolKey = m_templateKey;
	}
	return m_pool.get();
}

// --------------------------------------------------------------------------------------
// Description:
//   Copies the template of `slot`. A local instance is moved by `transform` when it is given.
// --------------------------------------------------------------------------------------
EveSpaceObjectChildPtr EveChildExplosion::CopyTemplate( TemplateSlot slot, Transform* transform )
{
	IRoot* source = GetTemplate( slot );
	if( !source )
	{
		return nullptr;
	}
	CopyContext context{ this, !slot.global };
	EveSpaceObjectChildPtr instance;
	if( !BeClasses->CopyTo( source, (IRoot**)&instance.p, &CopyElement, &context, transform ? &UpdateEmitter : nullptr, transform ) )
	{
		return nullptr;
	}
	++EveExplosionInstancePool::GetStats().copied;
	return instance;
}

// --------------------------------------------------------------------------------------
// Description:
//   Returns an instance of the template of `slot` for playback: a pooled one when the pool
//   of the templateKey has one, a fresh copy otherwise. A local instance is moved by
//   `transform`.
// --------------------------------------------------------------------------------------
EveSpaceObjectChildPtr EveChildExplosion::AcquireInstance( TemplateSlot slot, Transform* transform )
{
	EnsureTemplateCache();
	EveSpaceObjectChildPtr instance;
	if( g_explosionPoolSize > 0 )
	{
		auto pool = GetPool();
		auto name = GetSlotName( slot );
		EveExplosionInstancePool::Entry entry;
		while( !instance && pool->Take( name, entry ) )
		{
			if( !slot.global && !AdoptLocalInstance( entry.instance, entry.sharedRoot ) )
			{
				++EveExplosionInstancePool::GetStats().discarded;
				continue;
			}
			// After the adoption, so the walk skips this explosion's shared objects.
			if( entry.modified && !ResetInstance( entry.instance, GetTemplate( slot ) ) )
			{
				++EveExplosionInstancePool::GetStats().discarded;
				continue;
			}
			instance = entry.instance;
			++EveExplosionInstancePool::GetStats().reused;
			if( transform )
			{
				MoveEmitters( instance, *transform );
			}
		}
	}
	if( !instance )
	{
		instance = CopyTemplate( slot, transform );
	}
	if( instance )
	{
		m_liveInstances.push_back( { RootOf( instance ), slot } );
	}
	return instance;
}

// --------------------------------------------------------------------------------------
// Description:
//   Makes a local instance made by an explosion with another localExplosionShared reference
//   this explosion's shared objects instead. Both shared trees are copies of the same
//   template, so their objects pair up by position. False when they do not.
// --------------------------------------------------------------------------------------
bool EveChildExplosion::AdoptLocalInstance( IRoot* instance, IRoot* sharedRoot )
{
	IRoot* ownShared = RootOf( m_localExplosionShared );
	if( sharedRoot == ownShared )
	{
		return true;
	}
	if( !sharedRoot || !ownShared )
	{
		return false;
	}
	std::unordered_map<IRoot*, IRoot*> replacements;
	ParallelWalk pairs( false, nullptr, [&]( IRoot* ours, IRoot* theirs ) { replacements[theirs] = ours; } );
	if( !pairs.Run( ownShared, sharedRoot ) )
	{
		return false;
	}
	ReplaceReferences( instance, replacements, [this]( IRoot* object ) { return IsShared( object ); } );
	return true;
}

// --------------------------------------------------------------------------------------
// Description:
//   Returns `instance` to the state a fresh copy of `templateRoot` has: persisted values
//   from the template, and playback state from the start. False when the instance no
//   longer has the template's shape.
// --------------------------------------------------------------------------------------
bool EveChildExplosion::ResetInstance( IRoot* instance, IRoot* templateRoot )
{
	ParallelWalk restore(
		true,
		[this]( IRoot* object ) { return IsShared( object ); },
		[]( IRoot*, IRoot* copy ) { ResetRuntimeState( copy ); } );
	return restore.Run( templateRoot, instance );
}

// --------------------------------------------------------------------------------------
// Description:
//   Takes a finished instance, which is no longer anyone's child, back: it is reset and
//   pooled while the pool has room, and dropped otherwise.
// --------------------------------------------------------------------------------------
void EveChildExplosion::ReleaseInstance( IRoot* instance )
{
	instance = RootOf( instance );
	auto live = std::find_if( m_liveInstances.begin(), m_liveInstances.end(), [&]( const LiveInstance& l ) { return l.instance == instance; } );
	if( live == m_liveInstances.end() )
	{
		return;
	}
	TemplateSlot slot = live->slot;
	m_liveInstances.erase( live );
	auto& stats = EveExplosionInstancePool::GetStats();
	IRoot* templateRoot = GetTemplate( slot );
	if( g_explosionPoolSize == 0 || !templateRoot || !ResetInstance( instance, templateRoot ) )
	{
		++stats.discarded;
		return;
	}
	EveExplosionInstancePool::Entry entry;
	entry.instance = BlueCastPtr( instance );
	if( !slot.global )
	{
		entry.sharedRoot = RootOf( m_localExplosionShared );
	}
	if( GetPool()->Put( GetSlotName( slot ), std::move( entry ), g_explosionPoolSize ) )
	{
		++stats.returned;
	}
	else
	{
		++stats.discarded;
	}
}

void EveChildExplosion::ReleaseInstances( const std::vector<EveSpaceObjectChildPtr>& instances )
{
	for( auto& instance : instances )
	{
		ReleaseInstance( instance );
	}
}

uint32_t EveChildExplosion::Prime( uint32_t count )
{
	if( g_explosionPoolSize == 0 )
	{
		return 0;
	}
	EnsureTemplateCache();
	auto pool = GetPool();
	size_t target = std::min<size_t>( count, g_explosionPoolSize );
	for( auto slot : GetTemplateSlots() )
	{
		auto name = GetSlotName( slot );
		while( pool->Count( name ) < target )
		{
			EveExplosionInstancePool::Entry entry;
			entry.instance = CopyTemplate( slot, nullptr );
			if( !entry.instance )
			{
				break;
			}
			if( !slot.global )
			{
				entry.sharedRoot = RootOf( m_localExplosionShared );
			}
			pool->Put( name, std::move( entry ), target );
		}
	}
	return uint32_t( pool->Count() );
}

std::vector<EveSpaceObjectChildPtr> EveChildExplosion::GetPooledInstances()
{
	return GetPool()->GetInstances();
}

void EveChildExplosion::ClearPool()
{
	GetPool()->Clear();
}

void EveChildExplosion::ClearAllPools()
{
	EveExplosionInstancePool::ClearAll();
	if( m_ownPool )
	{
		m_ownPool->Clear();
	}
}

std::map<std::string, uint64_t> EveChildExplosion::GetPoolStats()
{
	auto& stats = EveExplosionInstancePool::GetStats();
	return {
		{ "copied", stats.copied },
		{ "reused", stats.reused },
		{ "returned", stats.returned },
		{ "discarded", stats.discarded },
	};
}

uint64_t EveChildExplosion::GetPoolStat( const std::string& name )
{
	auto stats = GetPoolStats();
	auto found = stats.find( name );
	return found == stats.end() ? 0 : found->second;
}

void EveChildExplosion::ResetPoolStats()
{
	EveExplosionInstancePool::ResetStats();
}

std::vector<IRootPtr> EveChildExplosion::GetSharedEffects()
{
	EnsureTemplateCache();
	return std::vector<IRootPtr>( m_shareableEffects.begin(), m_shareableEffects.end() );
}
