// Copyright © 2026 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "../../include/upscaling/Tr2UpscalingAL.h"
#include "../../include/Tr2ConstantBufferAL.h"
#include "../../include/Tr2SamplerStateAL.h"
#include "../../include/Tr2ShaderProgramAL.h"
#include "../../include/Tr2TextureAL.h"
#include "../../include/Tr2VertexLayoutAL.h"

// Snapdragon Game Super Resolution 2 (sgsr2/README.md): temporal upscaling from the jittered colour,
// depth and velocity, in one of two variants.
// - SGSR2_FS: two fragment passes, convert and upscale, drawn as full-screen triangles.
// - SGSR2_CS: three compute passes, convert, activate and upscale, which also read the opaque-only
//   colour to find what transparency changed. Needs shaderStorageImageWriteWithoutFormat, as the
//   output's format is the caller's.
// Each offers Quality (1.5x), Balanced (1.7x) and Performance (2.0x).
class Tr2Sgsr2UpscalingTechnique : public Tr2UpscalingTechniqueAL
{
public:
	Tr2Sgsr2UpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter );

	std::vector<Tr2UpscalingAL::Setting> GetAvailableSettings() const override;
	bool IsTemporal() const override;
	bool IsAvailable() const override;

private:
	Tr2UpscalingContextAL* CreateContextInstance( Tr2UpscalingAL::UpscalingContextParams params ) override;
};

class Tr2Sgsr2UpscalingContext : public Tr2UpscalingContextAL
{
public:
	Tr2Sgsr2UpscalingContext( bool compute, Tr2UpscalingAL::Setting setting, Tr2UpscalingAL::UpscalingContextParams params );

	bool HasSharpening() const override;
	void UpdateJitter() override;
	uint32_t GetDispatchRequirements() const override;
	Tr2UpscalingAL::Result Dispatch( Tr2UpscalingAL::DispatchParameters& dispatchParameters ) override;

private:
	void UpdateConstants( const Tr2UpscalingAL::DispatchParameters& dispatchParameters, bool reset );
	void DispatchFragment( const Tr2UpscalingAL::DispatchParameters& dispatchParameters );
	void DispatchCompute( const Tr2UpscalingAL::DispatchParameters& dispatchParameters );
	bool IsCameraStill( const Tr2UpscalingAL::DispatchParameters& dispatchParameters ) const;

	const bool m_compute;
	Tr2UpscalingAL::JitterSequence m_jitterSequence;

	Tr2ConstantBufferAL m_constants;
	Tr2SamplerStateAL m_pointClamp;
	Tr2SamplerStateAL m_linearClamp;

	// The fragment variant's programs and its full-screen triangle's layout.
	Tr2ShaderProgramAL m_fsConvert;
	Tr2ShaderProgramAL m_fsUpscale;
	Tr2VertexLayoutAL m_triangleLayout;

	// The compute variant's programs.
	Tr2ShaderProgramAL m_csConvert;
	Tr2ShaderProgramAL m_csActivate;
	Tr2ShaderProgramAL m_csUpscale;

	// At render size. The fragment variant uses m_motionDepthClip alone.
	Tr2TextureAL m_motionDepthClip;
	Tr2TextureAL m_motionDepthAlpha;
	Tr2TextureAL m_yCoCg;
	Tr2TextureAL m_lumaHistory[2];
	// At display size, read as the previous frame's and written as this frame's in turn.
	Tr2TextureAL m_history[2];
	uint32_t m_historyIndex;

	bool m_hasHistory;
	uint32_t m_cameraStillFrames;
	float m_previousPreExposure;
	float m_previousCamera[13];
};

#endif
