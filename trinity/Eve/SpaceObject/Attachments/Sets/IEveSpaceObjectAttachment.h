// Copyright © 2018 CCP ehf.

#pragma once

#include "ITr2Renderable.h"
#include "Tr2DebugRenderer.h"
#include "Tr2LightManager.h"
#include "Lights/Tr2Light.h"
#include "Eve/EveUpdateContext.h"
#include "EveSpaceObjectAttachmentUtils.h"

class Tr2QuadRenderer;
class TriFrustum;


BLUE_INTERFACE( IEveSpaceObjectAttachment ) :
	public IRoot{
		virtual bool UpdateVisibility( const EveUpdateContext& updateContext, const Matrix& parentTransform, const Float4x3* bones, size_t boneCount ){ return false;
}

virtual void GetBatches( ITriRenderBatchAccumulator* batches, TriBatchType batchType, const Tr2PerObjectData* perObjectData, Tr2RenderReason reason = Tr2RenderReason::TR2RENDERREASON_NORMAL )
{
}

virtual void RegisterWithQuadRenderer( Tr2QuadRenderer& quadRenderer )
{
}
virtual void AddToQuadRenderer( Tr2QuadRenderer& quadRenderer, const Matrix& parentTransform, float activation, float boosterGain, const Float4x3* bones, size_t boneCount )
{
}

virtual void GetDebugOptions( Tr2DebugRendererOptions& options )
{
}
virtual void RenderDebugInfo( ITr2DebugRenderer2& renderer, const Matrix& parentTransform, const Float4x3* bones, size_t boneCount )
{
}

virtual void SetShaderOption( const BlueSharedString& name, const BlueSharedString& value )
{
}

virtual void UpdateLights( const Matrix& parentTransform, const Float4x3* bones, size_t boneCount, float parentStrength, float boosterGain )
{
}

// The kind whose minimum pixel diameter (EveUpdateContext::IsAttachmentCulled) applies to this
// attachment. OTHER is never culled by size.
virtual EveAttachmentKind GetAttachmentKind() const
{
	return EveAttachmentKind::OTHER;
}

// The owner sets this each time it updates its visibility: true while the owner is drawn smaller
// than the kind's minimum pixel diameter. A culled attachment adds no lights; the owner leaves out
// its quads.
virtual void SetSizeCulled( bool culled )
{
}
}
;

// Sets the size culling of each attachment of an owner drawn pixelDiameter pixels across (negative
// when the size is unknown, which culls nothing) and returns the mask of the culled kinds
// (EveAttachmentKindBit).
template <typename AttachmentList>
uint32_t UpdateAttachmentSizeCulling( const AttachmentList& attachments, const EveUpdateContext& updateContext, float pixelDiameter )
{
	uint32_t culledKinds = 0;
	for( auto& attachment : attachments )
	{
		auto kind = attachment->GetAttachmentKind();
		bool culled = updateContext.IsAttachmentCulled( kind, pixelDiameter );
		attachment->SetSizeCulled( culled );
		if( culled )
		{
			culledKinds |= EveAttachmentKindBit( kind );
		}
	}
	return culledKinds;
}
