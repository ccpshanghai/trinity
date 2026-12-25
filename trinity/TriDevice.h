// Copyright © 2000 CCP ehf.

#pragma once

#ifndef _TRIDEVICE_H_
#define _TRIDEVICE_H_

#include "include/ITriDevice.h"
#include "TriViewport.h"
#include <upscaling/Tr2UpscalingAL.h>
#include <map>
#include <memory>

// Invoke canonical names of AL enums in hooked signatures (trinityal cannot include Blue).
BLUE_INVOKE_CANONICAL_NAME( Tr2UpscalingAL::Technique, "Tr2UpscalingAL::Technique" );
BLUE_INVOKE_CANONICAL_NAME( Tr2UpscalingAL::Setting, "Tr2UpscalingAL::Setting" );

BLUE_DECLARE_INTERFACE( ITr2Scene );
BLUE_DECLARE_INTERFACE( ITr2Updateable );

BLUE_DECLARE( TriCurveSet );
BLUE_DECLARE_VECTOR( TriCurveSet );
BLUE_DECLARE( Tr2RenderJobs );
BLUE_DECLARE( Tr2RenderTargetGrabber );
struct TriDeviceBufferRingProbe;

struct Tr2UpscalingTechniqueInfo
{
	uint32_t technique;
	uint32_t supportedSettings;
	bool framegen;
};

BLUE_DECLARE_STRUCTURE_LIST( Tr2UpscalingTechniqueInfo );

extern Be::VarChooser Tr2UpsclaingAL_UpscalingTechnique_Chooser[];
extern Be::VarChooser Tr2UpsclaingAL_UpscalingSetting_Chooser[];
extern const Be::VarChooser TriDeviceTypeChooser[];

BLUE_CLASS( TriDevice ) :
	public ITriDevice,
	public IBlueEvents,
	public ISimTimeRebaseNotify
{
public:
	using ITriDevice::Lock;
	using ITriDevice::Unlock;

	enum ThrottlingReason
	{
		WINDOW_OUT_OF_FOCUS = 1,
		WINDOW_HIDDEN = 1 << 1,
		THERMAL_STATE = 1 << 2,
	};

	ITr2ScenePtr m_scene;

	Tr2WindowHandle mHwnd;

	int32_t mWidth;
	int32_t mHeight;

	//device creation parameters
	Tr2RenderContextEnum::SwapEffect mSwapEffect;
	int mBackBufferCount;

	// device information parameters
	Tr2DisplayModeInfo mDisplayMode;

	PTriViewport mViewport;

	int mTickInterval;

	void Update( Be::Time realTime, Be::Time simTime );

	bool Render();

	/////////////////////////////////////////////////////////////////////////////////////
	// ITriDevice
	/////////////////////////////////////////////////////////////////////////////////////

	float AspectRatio();

	void SetThrottling( ThrottlingReason reason, bool on );
	bool GetThrottling( ThrottlingReason reason ) const;

	// Window handling
	bool SetPresentation( int adapter, const Tr2PresentParametersAL* d3dpp );

	//Transform screen (viewport) coordinates into projection coordinates (clip).
	void ScreenToProjection( int x, int y, float* fx, float* fy );

	void ScreenToProjection( int x, int y, float* fx, float* fy, const TriViewport* viewport );

	void GetPickRayFromViewport(
		int x, // screen coordinates
		int y,
		TriViewport* viewport, // Viewport
		const Matrix& view, // View matrix
		const Matrix& proj, // Projection matrix
		Vector3& rayWorld, // Out: The ray in world coordinates
		Vector3& startWorld // Out: Starting point in world coordinates
	);

	bool ChangeDevice(
		uint32_t adapter,
		Tr2WindowHandle Tr2WindowHandle,
		const Tr2PresentParametersAL* pp );

	enum DeviceScreenType
	{
		WINDOWED,
		FULLSCREEN,
		NO_ADAPTER,
	};

	enum DeviceType
	{
		DEVICE_TYPE_HARDWARE,
		DEVICE_TYPE_SOFTWARE,
	};

	bool CreateSimpleDevice(
		Tr2WindowHandle hwnd,
		unsigned int width,
		unsigned int height,
		DeviceScreenType type,
		Tr2RenderContextEnum::PresentInterval presentInterval,
		unsigned int adapter = Tr2VideoAdapterInfo::DEFAULT_ADAPTER );

	// Parameter values for ApplicationActivated method
	enum ApplicationActivation
	{
		// Aplication is being activated
		APP_ACTIVATED,
		// Aplication is moved to background
		APP_DEACTIVATED,
	};

	void ApplicationActivated( ApplicationActivation activated );

	static void RegisterResource( Tr2DeviceResource * resource );
	static void UnregisterResource( Tr2DeviceResource * resource );

	// Temporary function created during re-factoring. This method contains common code
	// that is now re-used in a couple of places through this method. Yay! Now, the difference
	// between this method and 'Shutdown' is subtle and until we determine exactly what is
	// needed I'm going to refrain from combining those into one (even though this makes
	// sense architecturally and should be possible). <halldor 2007-07-03>
	void InvalidateAndUnregisterForTicks();

	// Time in seconds, recentered regularly (once per hour)
	float GetAnimationTime()
	{
		return m_animationTime;
	}
	float GetAnimationTimeElapsed( float startTime );


	/////////////////////////////////////////////////////////////////////////////////////
	// IBlueEvents
	/////////////////////////////////////////////////////////////////////////////////////
	void OnTick(
		Be::Time realTime,
		Be::Time simTime,
		void* cookie );


	TriDevice( IRoot* lockobj = NULL );
	~TriDevice();

	Be::Time m_realTime;
	Be::Time m_simTime;

	void SetRenderJobs( Tr2RenderJobs * renderJobs );

	// Textures and methods for HDR rendering (we use surface level 0 as draw buffer). In order
	// to use the hardware to perform image processing on these buffers we must be able to texture
	// from them. This is why we create them as textures (textures can be used as surfaces but not
	// vice versa in D3D).


	void SetGeometryLoadDisabled( bool value );
	void SetTextureLoadDisabled( bool value );
	void SetEffectLoadDisabled( bool value );
	void SetAsyncLoadDisabled( bool value );
	bool GetGeometryLoadDisabled();
	bool GetTextureLoadDisabled();
	bool GetEffectLoadDisabled();
	bool GetAsyncLoadDisabled();

	// Set the number of mip levels that are chopped of the front of the mip
	// chain.  I.e. the number of high detail mip levels that are skipped
	// while loading the file.  Default is 0.
	unsigned int GetMipLevelSkipCount() const
	{
		return m_mipLevelSkipCount;
	}

	bool IsDeviceLost() const
	{
		return mDeviceLost;
	}

	/////////////////////////////////////////////////////////////////////////////////////
	// ISimTimeRebaseNotify
	/////////////////////////////////////////////////////////////////////////////////////
	void OnSimClockRebase( Be::Time oldTime, Be::Time newTime );

	bool ResetDevice();

	int GetAdapter()
	{
		return mAdapter;
	}
	bool DeviceExists();

	// Add a callback to be processed after update render jobs are processed. This
	// can for example be used for routing callbacks from worker threads into
	// Python at some well defined point.
	void AddPostUpdateCallback( IBlueCallbackMan::CallbackFunc cb, void* context );

	bool SupportsRenderTargetFormat( Tr2RenderContextEnum::PixelFormat format ) const;

	bool IsVariableRefreshRateSupported() const;

	int GetMinimumModelLOD();

private:
	bool InitD3DDevice(); //call when a new device has been set
	void DestroyRenderContext();

	void DoReleaseDevice();

	bool ResetDevice( unsigned adapter, const Tr2PresentParametersAL* pp );

	void HandleRenderTick( Be::Time realTime, Be::Time simTime );

	// The technique, setting and frame generation flag of an upscaling request or of what the
	// render context applied.
	struct UpscalingState
	{
		Tr2UpscalingAL::Technique technique = Tr2UpscalingAL::Technique::NONE;
		Tr2UpscalingAL::Setting setting = Tr2UpscalingAL::Setting::NATIVE;
		bool frameGeneration = false;

		bool operator==( const UpscalingState& other ) const
		{
			return technique == other.technique && setting == other.setting && frameGeneration == other.frameGeneration;
		}
		bool operator!=( const UpscalingState& other ) const
		{
			return !( *this == other );
		}
	};

	void UpdateAvailableUpscalingTechniques();
	// Hands the requested state to the render context, which builds it at once on a live device and
	// at device creation otherwise, and reads back what it applied.
	void CreateUpscalingTechnique( uint32_t adapter );
	// Copies the technique, setting and frame generation flag the render context applied.
	void ReadUpscalingSetup();
	UpscalingState GetAppliedUpscaling() const;
	// Requests an upscaler; the render tick applies it. With the setting upscalingRequestChecks on
	// (the default):
	// - once the supported techniques are known, a technique they do not list (other than NONE)
	//   is refused and logged, and the current upscaler keeps running;
	// - the setting and frame generation are sanitised for the technique as the render context would;
	// - a request equal to the last one does nothing.
	// Off, every request differing from the applied state is passed on, as the render context's
	// refusals read back as NONE.
	void SetUpscaling( Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration );
	// The request sanitised for the supported techniques; false when they are known and do not list
	// the technique. Before they are known the request comes back as it is.
	bool SanitiseUpscalingRequest( UpscalingState& request ) const;
	// At device creation, after the supported techniques are listed: a kept request the device
	// cannot run is dropped (logged), otherwise it is sanitised, and the next tick applies a
	// difference.
	void ValidateUpscalingRequest();

	uint32_t CreateUpscalingContext( uint32_t displayWidth, uint32_t displayHeight, Tr2RenderContextEnum::PixelFormat sourceFormat, Tr2RenderContextEnum::DepthStencilFormat depthFormat, bool allowFramegen, Be::Optional<uint32_t> existingContext );
	void DeleteUpscalingContext( uint32_t contextID );
#if BLUE_WITH_PYTHON
	PyObject* PyGetUpscalingInfo( PyObject * args );
#endif

	Vector2 GetRenderResolution( uint32_t upscalingContextId );
	PTr2UpscalingTechniqueInfoStructureList m_supportedUpscalingTechniques;

	// ProbeBufferRing's buffers and readbacks; null while no probe runs. Defined only on Vulkan.
	std::shared_ptr<TriDeviceBufferRingProbe> m_bufferRingProbe;

	bool SetPresentParameters( unsigned adapter, const Tr2PresentParametersAL& pp );

	// Hand the device a new native window and rebuild presentation on it. Android hands the
	// process a NEW ANativeWindow after backgrounding, and the Vulkan AL's SetPresentParameters
	// recreates the VkSurfaceKHR when outputWindow changes (Tr2PrimaryRenderContextVulkan.cpp,
	// `windowChanged`); Python owns the device, so Python makes this call from its foreground
	// callback (M6 second-half spec §6.1). Elsewhere the handle never changes and this is a
	// same-handle rebuild -- a resize's cost, and no more.
	bool SetOutputWindow( Tr2WindowHandle window );

	// Rebuild presentation at a new back buffer size on the same window. A Wayland surface
	// dictates no extent (currentExtent 0xFFFFFFFF), so the Vulkan AL takes the swapchain's size
	// from the present parameters (Tr2PrimaryRenderContextVulkan.cpp, ChooseSwapChainExtent) and
	// only this call makes the back buffer follow the window. Where the surface dictates the
	// extent (Win32, Android) it keeps width/height and size-derived resources in step. The
	// sequence is RefreshDeviceResources' (release, SetPresentParameters, prepare); the record
	// (present parameters, width, height, viewport) changes only on success.
	bool SetBackBufferSize( int32_t width, int32_t height );

	// The swapchain's present mode as the AL chose it for presentationInterval among the modes the
	// surface offers: "IMMEDIATE", "MAILBOX", "FIFO" or "FIFO_RELAXED" (Vulkan); "" while there is no
	// swapchain and on the other backends. presentationInterval is what was asked for, this what was
	// got (a surface may offer FIFO only). A change of presentationInterval takes effect at the next
	// rebuild of presentation (RefreshDeviceResources, SetBackBufferSize, SetOutputWindow).
	std::string GetPresentMode();

	// What the vertex/index-buffer rings did at their slot cap (the setting vulkanRenameSlotCap)
	// since the device was created or ResetBufferRingOverflows, by key: vertexWaits, vertexSpills
	// and vertexOverwrites. A wait blocked on the frame that last took the slot; a spill gave the
	// ring a fresh allocation because the slot belongs to the frame being recorded; an overwrite
	// reused a busy slot, which happens only with the setting vulkanBufferRingNoOverwrite off.
	// constantWaits, constantSpills and constantOverwrites are always 0: constant buffers have no
	// ring. Empty on backends other than Vulkan.
	std::map<std::string, uint64_t> GetBufferRingOverflows();
	// One entry of GetBufferRingOverflows by key, for callers that cannot take a dictionary;
	// 0 for an unknown key.
	uint64_t GetBufferRingOverflowCount( const std::string& key );
	void ResetBufferRingOverflows();

	// A check that the GPU reads what a buffer held when the command was recorded, whatever is
	// written to it later. Each call writes one probe buffer of `kind` `locks` times ("constant": a
	// constant buffer, committed to the frame's constant memory as a draw does; "vertex": a renaming
	// vertex buffer's MapForWriting), each time with a stamp no other lock wrote, and records a GPU
	// copy of the contents right after each write. The probe's buffers live until
	// CheckBufferRingProbe, so calls in several frames share them. Returns the blocks of constant
	// memory the frame holds after the call ("constant") or the ring's slot count ("vertex"), or -1
	// (logged) for an unknown kind, no recording frame, a failed lock or a backend other than
	// Vulkan. Main thread, from Python between frames.
	int32_t ProbeBufferRing( const std::string& kind, uint32_t locks );
	// Waits for every copy ProbeBufferRing recorded (a FlushAndSyncVulkan) and returns how many
	// copies read another stamp than their lock wrote; 0 means nothing was overwritten. Ends the
	// probe. -1 (logged) when nothing was probed or a readback failed.
	int32_t CheckBufferRingProbe();

	// The Vulkan buffer memory the device holds now (Tr2MemoryBlocksVulkan), by key:
	// - blocks, blockBytes: the shared blocks and their size;
	// - subAllocations, subAllocatedBytes: buffers whose memory is a range of a block;
	// - dedicatedAllocations, dedicatedBytes: buffers with an allocation of their own (setting
	//   vulkanSubAllocation off when they were created, or no block could be had);
	// - the same four buffer counts per usage, prefixed vertex, index, constant or other, for
	//   example vertexSubAllocations and constantDedicatedBytes. constant counts the blocks of
	//   constant memory the frames share; constant buffers themselves are CPU memory and not counted.
	// Buffers only: images and the device's own upload and scratch memory are not counted. Empty
	// on backends other than Vulkan.
	std::map<std::string, uint64_t> GetVulkanMemoryStats();
	// One entry of GetVulkanMemoryStats by key, for callers that cannot take a dictionary; 0 for an
	// unknown key.
	uint64_t GetVulkanMemoryStat( const std::string& key );

	// The pipelines the device created lazily, at their first draw or dispatch, since it was created
	// or ResetPipelineStats, by key:
	// - graphics, compute: every pipeline created;
	// - preparedGraphics, preparedCompute: those created in prepare-only mode
	//   (EveSpaceSceneRenderDriver.Prewarm);
	// - graphicsCached: the graphics pipelines the device holds now, whoever created them (not reset).
	// Empty on backends other than Vulkan.
	std::map<std::string, uint64_t> GetPipelineStats();
	// One entry of GetPipelineStats by key, for callers that cannot take a dictionary; 0 for an
	// unknown key.
	uint64_t GetPipelineStat( const std::string& key );
	void ResetPipelineStats();

	// Sizes the Vulkan buffer rings ahead of a load, so its first frames do not grow them. Each
	// argument 0 leaves its part alone:
	// - constantSlots: accepted and does nothing, because constant buffers have no ring;
	// - vertexSlots: the slots a renaming vertex or index buffer starts with, for buffers created
	//   from then on (default 4; at least 2, at most the setting vulkanRenameSlotCap);
	// - uploadBytes: each frame slot's upload memory grows to at least this many bytes now and
	//   never shrinks below it;
	// - descriptorPools: each frame slot gets at least this many constant descriptor pools now.
	// Holds until the device is destroyed. Returns false (logged) when the device cannot grow the
	// memory or pools, and on backends other than Vulkan; true and nothing done with the setting
	// renderWarmup off. Main thread, from Python while a frame is recording.
	bool ReserveBufferRings( uint32_t constantSlots, uint32_t vertexSlots, uint64_t uploadBytes, uint32_t descriptorPools );

	static void LogAllLiveResources( Tr2ALMemoryTypes flags = AL_MEMORY_VIDEO | AL_MEMORY_MANAGED );

	bool ShouldSkipFrame() const;
	void Throttle() const;

	bool SupportsRaytracing();


private:
	BlueScriptCallback m_onDeviceRemoved;

	DeviceType m_deviceType;

	int mAdapter;
	Tr2PresentParametersAL mPresentParam;

	// We must use a container class that can survive insertions during iteration without invalidating
	// the iterator.  std::set is such a container and offers fast insertion/removal.
	typedef std::set<Tr2DeviceResource*> ResourceSet;
	static ResourceSet& GetResourcesRegistered();
	static ResourceSet s_resourcesToBeRemoved;
	static bool s_iteratingForRelease;

	//A dict of blue devices, that will get
#if BLUE_WITH_PYTHON
	BluePy m_pyResourceSet; //weakkeydict
#endif

	//Free memory on adapter, as required before a device can be Reset.
	void ReleaseDeviceResources( TriStorage s );
	void PrepareDeviceResources();
	void RebuildDeviceResourcesInPython();

	bool mDeviceLost;

	// A request is waiting for the render tick.
	bool m_upscalingChanged;
	// What the render context applied (the Blue attributes upscalingTechnique, upscalingSetting
	// and frameGeneration).
	Tr2UpscalingAL::Technique m_upscalingTechnique;
	Tr2UpscalingAL::Setting m_upscalingSetting;
	bool m_upscalingWithFrameGeneration;
	// The last request SetUpscaling accepted, sanitised; what the next build asks for.
	UpscalingState m_upscalingRequest;
	// m_supportedUpscalingTechniques was listed for a live device (or for the FSR1-only setting),
	// so an empty list means that nothing is supported.
	bool m_supportedUpscalingTechniquesKnown = false;
	// ResetDevice calls that ran, since the process started (Blue attribute deviceResetCount).
	uint32_t m_deviceResetCount = 0;

	int m_minimumModelLOD;


	void SetMinimumModelLOD( int minimumModelLOD );


	float m_animationTime;
	float m_animationTimeScale;

	unsigned int m_mipLevelSkipCount;

	uint32_t m_throttlingState;
	bool m_allowThrottling;

	//////////////////////////////////////////////////////////////////////////
	// Curve sets
	PTriCurveSetVector m_curveSets;

	/////////////////////////////////////
	// Render Jobs
	// Moved to a separate object as a first part in disconnecting this from trinity.device.
	// For python code it already looks like Tr2RenderJobs is on the trinity module, but on
	// the C++ side we keep it in TriDevice for now to make sure its lifetime is still tied
	// to the lifetime of g_d3dDev, until we figure out what to do with this.
	Tr2RenderJobsPtr m_renderJobs;

	IBlueCallbackManPtr m_postUpdateCallbacks;


public:
	EXPOSE_TO_BLUE();

	/////////////////////////////////////////
	// Python thunkers
#if BLUE_WITH_PYTHON
	PyObject* PyCreateWindowedDevice( PyObject * args );
	PyObject* PyCreateFullScreenDevice( PyObject * args );
	PyObject* PyCreateWindowlessDevice( PyObject * args );
	PyObject* PySetOutputWindow( PyObject * args );
	PyObject* PyWaitForGpu( PyObject * args );

	void PyRender();

	PyObject* PyRegisterResource( PyObject * args );
	PyObject* PyGetPickRayFromViewport( PyObject * args );

	void RefreshDeviceResources();

	PyObject* PythonCreateDeviceHelper( PyObject * args, DeviceScreenType screenType );
#endif

	//--bpe stupid hack until I can figure out how to export trinity.renderContext similar to trinity.device
	Tr2RenderContext* GetRenderContext();

	unsigned GetRenderingPlatformID();
};


///////////////////////////////////////////////////////////////////////
// Global pointer so that all nodes don't have to
// be passed a TriDevice pointer
///////////////////////////////////////////////////////////////////////
extern BlueBasicPtr<TriDevice> gTriDev;

//Here we do some magic.  We want to initialize a global variable with a handle
//to the first class created, and also holding a reference.  But this can only
//be done with the final implementation, when the Lock() / Unlock() virtual functions
//have been created.  It's not possible to do so in the virtual class TriDevice
//So, we do it here.
#pragma warning( disable : 4624 ) //disable warning about destructor
class TriDeviceLock : public RootRefLock<TriDevice>
{
public:
	TriDeviceLock()
	{
		if( !gTriDev )
		{
			Lock();
			gTriDev = this;
		}
	}
};

//TYPEDEF_BLUECLASS(TriDevice);
typedef TriDeviceLock OTriDevice;



#endif
