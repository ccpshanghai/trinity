// Copyright © 2026 CCP ehf.

#pragma once

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "../../include/upscaling/Tr2UpscalingAL.h"

#include <memory>

struct ArmAsrBackend;
struct ArmAsrFsr2Context;

// Arm Accuracy Super Resolution (the arm-asr port, built in with TRINITY_WITH_ARM_ASR): temporal
// upscaling from the jittered colour, depth (D32_FLOAT), velocity and reactive mask, with the
// exposure texture when the scene has dynamic exposure. Offers Quality (1.5x), Balanced (1.7x),
// Performance (2.0x) and Ultra Performance (3.0x), each with the shader quality mode of its name.
// Available on devices with shaderFloat16 and shaderStorageImageExtendedFormats; without the port
// it is never available.
//
// The library records into the primary context's command buffer and owns one backend per device,
// which this technique creates with its first context and destroys with itself (the primary
// context deletes the technique before the device).
class Tr2ArmAsrUpscalingTechnique : public Tr2UpscalingTechniqueAL
{
public:
	Tr2ArmAsrUpscalingTechnique( Tr2RenderContextAL& renderContext, Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration, uint32_t adapter );
	~Tr2ArmAsrUpscalingTechnique() override;

	std::vector<Tr2UpscalingAL::Setting> GetAvailableSettings() const override;
	bool IsTemporal() const override;
	bool IsAvailable() const override;

private:
	Tr2UpscalingContextAL* CreateContextInstance( Tr2UpscalingAL::UpscalingContextParams params ) override;

	std::unique_ptr<ArmAsrBackend> m_backend;
};

class Tr2ArmAsrUpscalingContext : public Tr2UpscalingContextAL
{
public:
	Tr2ArmAsrUpscalingContext( ArmAsrBackend& backend, Tr2UpscalingAL::Setting setting, Tr2UpscalingAL::UpscalingContextParams params );
	// Waits for the device to go idle: the library's resources may still be in flight.
	~Tr2ArmAsrUpscalingContext() override;

	bool HasSharpening() const override;
	void UpdateJitter() override;
	uint32_t GetDispatchRequirements() const override;
	Tr2UpscalingAL::Result Dispatch( Tr2UpscalingAL::DispatchParameters& dispatchParameters ) override;

private:
	// The library's context is created at the first dispatch, and again when the exposure input
	// appears or disappears: automatic exposure is fixed at creation.
	bool EnsureFsr2Context( bool withExposure );
	void DestroyFsr2Context();

	ArmAsrBackend& m_backend;
	std::unique_ptr<ArmAsrFsr2Context> m_fsr2;
	int32_t m_jitterPhaseCount;
	bool m_needsReset;
	bool m_creationFailed;
};

#endif
