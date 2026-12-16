// Copyright © 2021 CCP ehf.

#include "StdAfx.h"
#include "Tr2LoadPrepareFence.h"

#include <cstdlib>
#include <cstring>

CCP_STATS_DECLARE( statLoadPrepareFenceCallbacksQueued, "Trinity/loadPrepareFenceCallbacksQueued", false, CST_COUNTER_HIGH, "Callbacks Tr2LoadPrepareFence instances added to the resource manager's background and main queues, since start" );
CCP_STATS_DECLARE( statLoadPrepareFencesReached, "Trinity/loadPrepareFencesReached", false, CST_COUNTER_HIGH, "Tr2LoadPrepareFence passes through both queues that reached the fence and ran its onPrepared, since start" );

namespace
{
	// With TRINITY_LOAD_FENCE_QUEUE_ON_CONSTRUCTION=1 every new fence also passes through both queues once, as a fence
	// put with no onPrepared. A caller sees no difference: the fence is reached throughout. It exists so that a check
	// can compare the queued callbacks and their results against fences that queue only on Put, in another process.
	bool QueueOnConstruction()
	{
		static const bool queue = []
		{
			const char* value = getenv( "TRINITY_LOAD_FENCE_QUEUE_ON_CONSTRUCTION" );
			return value && strcmp( value, "1" ) == 0;
		}();
		return queue;
	}
}

Tr2LoadPrepareFence::Tr2LoadPrepareFence() :
	m_resourceLoadCbId( 0 ),
	m_resourcePrepCbId( 0 ),
	m_reached( true )
{
	// A new fence is reached and has no onPrepared, so passing it through the queues would change nothing but their
	// load; it queues on Put only.
	if( QueueOnConstruction() )
	{
		QueueLoadFinished();
	}
}

Tr2LoadPrepareFence::~Tr2LoadPrepareFence()
{
	Cancel();
}

void Tr2LoadPrepareFence::Put( const std::function<void()>& onPrepared )
{
	Cancel();
	m_reached = false;
	m_onPrepared = onPrepared;
	QueueLoadFinished();
}

bool Tr2LoadPrepareFence::IsReached() const
{
	return m_reached;
}

void Tr2LoadPrepareFence::Cancel()
{
	if( m_resourceLoadCbId )
	{
		BeResMan->CancelFromQueue( BRMQ_BACKGROUND, m_resourceLoadCbId );
		m_resourceLoadCbId = 0;
	}

	if( m_resourcePrepCbId )
	{
		BeResMan->CancelFromQueue( BRMQ_MAIN, m_resourcePrepCbId );
		m_resourcePrepCbId = 0;
	}
	m_reached = true;
	m_onPrepared = {};
}

void Tr2LoadPrepareFence::QueueLoadFinished()
{
	CCP_STATS_INC( statLoadPrepareFenceCallbacksQueued );
	BeResMan->AddToQueue( BRMQ_BACKGROUND, StaticResourceLoadFinished, this, IBlueCallbackMan::BCBF_FENCE, &m_resourceLoadCbId );
}

void Tr2LoadPrepareFence::StaticResourceLoadFinished( void* pContext )
{
	auto self = static_cast<Tr2LoadPrepareFence*>( pContext );
	CCP_STATS_INC( statLoadPrepareFenceCallbacksQueued );
	BeResMan->AddToQueue( BRMQ_MAIN, StaticResourcePrepFinished, pContext, 0, &self->m_resourcePrepCbId );
	self->m_resourceLoadCbId = 0;
}

void Tr2LoadPrepareFence::StaticResourcePrepFinished( void* pContext )
{
	auto self = static_cast<Tr2LoadPrepareFence*>( pContext );
	self->m_resourcePrepCbId = 0;
	self->m_reached = true;
	CCP_STATS_INC( statLoadPrepareFencesReached );
	if( self->m_onPrepared )
	{
		self->m_onPrepared();
	}
}
