// Copyright © 2023 CCP ehf.

#include "StdAfx.h"

#include <cstdlib>
#include <cstring>

#include "TriDevice.h"
#include "Tr2Renderer.h"
#include "Resources/TriGeometryRes.h"
#include "Resources/TriTextureRes.h"

#include "TriPythonContext.h"
#include "RenderJob/Tr2RenderJobs.h"
#include "Curves/TriCurveSet.h"
#include "include/TriMath.h"
#include "Tr2SyncToGpu.h"
#include "TriSettingsRegistrar.h"
#include <Tr2FramePacingAL.h>
#include "Tr2GpuResourcePool.h"
#include <IBlueCallbackMan.h>
#include "ContinueOnMainThread.h"

#ifdef _WIN32
#include "winuser.h"
#endif



#if TBB_ENABLED
#include <oneapi/tbb.h>


size_t g_currentThreadCount = tbb::info::default_concurrency();
tbb::global_control* g_threadCountControl = new tbb::global_control( tbb::global_control::max_allowed_parallelism, g_currentThreadCount );


void SetThreadCount( size_t newThreadCount )
{
	if( g_currentThreadCount != newThreadCount )
	{
		CCP_LOGNOTICE( "Thread count changed from %zu to %zu.", g_currentThreadCount, newThreadCount );
		g_currentThreadCount = newThreadCount;
		delete g_threadCountControl;
		g_threadCountControl = new tbb::global_control( tbb::global_control::max_allowed_parallelism, newThreadCount );
	}
}

#endif

using namespace Tr2RenderContextEnum;

#ifdef _WIN32
extern std::vector<HANDLE> g_D3DCreatedHeaps;
#endif

#if defined( __ANDROID__ )
extern int g_windowResized;
#endif

namespace
{

HRESULT CreateDeviceInt(
	uint32_t Adapter,
	Tr2WindowHandle hFocusWindow,
	const Tr2PresentParametersAL& pPresentationParameters )
{
	USE_MAIN_THREAD_RENDER_CONTEXT();

#ifdef _WIN32
	HANDLE heapsBefore[256];
	const uint32_t countBefore = ::GetProcessHeaps( 256, heapsBefore );
#endif

	const HRESULT hr = renderContext.CreateDevice( Adapter, hFocusWindow, pPresentationParameters );

#if defined( __ANDROID__ )
	while( !g_windowResized )
	{
	}
#endif

#ifdef _WIN32
	HANDLE heapsAfter[256];
	const uint32_t countAfter = ::GetProcessHeaps( 256, heapsAfter );

	if( countAfter > countBefore )
	{
		const int count = countAfter - countBefore;
		CCP_LOG( "Direct3D::CreateDevice created %d heaps", count );

		for( uint32_t i = countBefore; i != countAfter; ++i )
		{
			g_D3DCreatedHeaps.push_back( heapsAfter[i] );
		}
	}
#endif

	Tr2Renderer::InitializeSystemShaderOptions();

	// The one place the device's ASTC answer becomes a resource-loading policy (spec O3, D7).
	// Here rather than in TriTextureRes because this is where a render context first exists and
	// where the main thread still owns it -- the loader threads that read the flag cannot ask.
	const bool astc = SUCCEEDED( hr ) && renderContext.GetCaps().SupportsAstcTextures();
#if TRINITY_TEXTURES_KTX2_ONLY
	// The mobile packages carry no .dds: every texture is an ASTC or uncompressed .ktx2. A device
	// that cannot sample ASTC could draw almost none of them, so it gets no device rather than a
	// scene with its textures missing. The caller destroys the render context.
	if( SUCCEEDED( hr ) && !astc )
	{
		CCP_LOGERR( "This GPU cannot sample ASTC textures. The mobile packages carry textures as ASTC "
					"KTX2 only, so no device is created on it (unsupported device)." );
		return E_FAIL;
	}
	CCP_LOG( "Texture loading: .ktx2 only (mobile build; device samples ASTC: %s)", astc ? "yes" : "no" );
#elif defined( __APPLE__ ) && TARGET_OS_OSX
	// Native macOS takes its textures as .dds (BC), like Windows, although Apple-silicon GPUs
	// can sample ASTC: the Mac build is the desktop reference the phones are compared against,
	// and its package carries no .ktx2 (prototype-macos-build). So the substitution stays off
	// whatever the device answers, and the line below says so for the run's log.
	TriTextureRes::SetSubstituteKtx2ForDds( false );
	CCP_LOG( "Texture loading: .ktx2 for .dds substitution off on macOS (device samples ASTC: %s)",
		astc ? "yes" : "no" );
#else
	TriTextureRes::SetSubstituteKtx2ForDds( astc );
	CCP_LOG( "Texture loading: .ktx2 for .dds substitution %s (device samples ASTC: %s)",
		TriTextureRes::GetSubstituteKtx2ForDds() ? "on" : "off", astc ? "yes" : "no" );
#endif

	// The startup arg textureContainer=auto|dds|ktx2 overrides the policy above on desktop:
	// - auto (the default, also an absent or unknown value): the policy above.
	// - dds: never substitute.
	// - ktx2: substitute when the device samples ASTC; on one that does not, stay on .dds (an ASTC
	//   upload there would fail) and say so.
	// The mobile builds load .ktx2 only, whatever it says. The outcome is logged at warn level, so
	// it reaches the log at a default echo level.
	const std::wstring container = BeOS->GetStartupArgValue( L"textureContainer" );
	if( !container.empty() && container != L"auto" && container != L"dds" && container != L"ktx2" )
	{
		CCP_LOGWARN( "textureContainer=%ls is not auto, dds or ktx2; using auto", container.c_str() );
	}
#if TRINITY_TEXTURES_KTX2_ONLY
	if( container == L"dds" )
	{
		CCP_LOGWARN( "textureContainer=dds has no effect: the mobile builds load .ktx2 only" );
	}
#else
	if( container == L"dds" )
	{
		TriTextureRes::SetSubstituteKtx2ForDds( false );
	}
	else if( container == L"ktx2" )
	{
		TriTextureRes::SetSubstituteKtx2ForDds( astc );
	}
#endif
	CCP_LOGWARN( "Texture container: %s (textureContainer=%ls, device %s ASTC)",
		TriTextureRes::GetSubstituteKtx2ForDds() ? "ktx2" : "dds",
		container.empty() ? L"auto" : container.c_str(),
		astc ? "samples" : "does not sample" );

	return hr;
}

BlueStructureDefinition Tr2UpscalingTechniqueInfoDefinition[] = {
	{ "technique", Be::UINT32_1, 0, Tr2UpsclaingAL_UpscalingTechnique_Chooser },
	{ "supportedSettings", Be::UINT32_1, 4, Tr2UpsclaingAL_UpscalingSetting_Chooser },
	{ "framegeneration", Be::BOOL8_1, 8 },
	{ 0 }
};

const Tr2UpscalingTechniqueInfo s_defaultUpscalingTechniqueInfo = { Tr2UpscalingAL::Technique::NONE, 0, false };

}


CCP_STATS_DECLARE( deviceOnTick, "Trinity/device/OnTick", true, CST_TIME, "Time spent in TriDevice::OnTick" );

CCP_STATS_DECLARE( fpsRaw, "FPSRaw", false, CST_COUNTER_LOW, "Raw frames per second" );
CCP_STATS_DECLARE( fps, "FPS", false, CST_COUNTER_LOW, "Frames per second" );
CCP_STATS_DECLARE( smoothedFrameTime, "Trinity/SmoothedFrameTime", false, CST_TIME, "Frame time smoothed over a number of frames" );
CCP_STATS_DECLARE( frameTime, "Trinity/FrameTime", false, CST_TIME, "Frame time" );
CCP_STATS_DECLARE( frameTimeMin, "Trinity/FrameTime/Min", false, CST_TIME, "Frame time (min)" );
CCP_STATS_DECLARE( frameTimeMax, "Trinity/FrameTime/Max", false, CST_TIME, "Frame time (max)" );
CCP_STATS_DECLARE( frameTimeAbove100ms, "Trinity/FrameTimeAbove100ms", false, CST_COUNTER_LOW, "Number of frames where the frame time was above 100ms (but below 200)" );
CCP_STATS_DECLARE( frameTimeAbove200ms, "Trinity/FrameTimeAbove200ms", false, CST_COUNTER_LOW, "Number of frames where the frame time was above 200ms (but below 300)" );
CCP_STATS_DECLARE( frameTimeAbove300ms, "Trinity/FrameTimeAbove300ms", false, CST_COUNTER_LOW, "Number of frames where the frame time was above 300ms (but below 400)" );
CCP_STATS_DECLARE( frameTimeAbove400ms, "Trinity/FrameTimeAbove400ms", false, CST_COUNTER_LOW, "Number of frames where the frame time was above 400ms (but below 500)" );
CCP_STATS_DECLARE( frameTimeAbove500ms, "Trinity/FrameTimeAbove500ms", false, CST_COUNTER_LOW, "Number of frames where the frame time was above 500ms" );
CCP_STATS_DECLARE( presentTime, "Trinity/PresentTime", true, CST_TIME, "Time spent in Present call" );
CCP_STATS_DECLARE( activeFrameTime, "Trinity/ActiveFrameTime", true, CST_TIME, "Frame time not counting persent or throttle time" );
CCP_STATS_DECLARE( throttleTime, "Trinity/ThrottleTime", true, CST_TIME, "Time spent throttling" );
CCP_STATS_DECLARED_ELSEWHERE( generatedFrames );
CCP_STATS_DECLARE( smoothedGeneratedFrames, "Trinity/smoothedGeneratedFrames", false, CST_COUNTER_LOW, "Smoothed fps (+ generated) over a number of frames" );


bool g_newUpscalersEnabled = true;
TRI_REGISTER_SETTING( "newUpscalersEnabled", g_newUpscalersEnabled );

// Frame pacing (prototype-frame-pacing; Tr2FramePacingAL.h says who reads them). The macro pastes
// the variable name into an identifier, so the names are brought in bare.
using Tr2FramePacingAL::g_androidJavaVM;
using Tr2FramePacingAL::g_androidActivity;
using Tr2FramePacingAL::g_swappy;
using Tr2FramePacingAL::g_intervalNs;
using Tr2FramePacingAL::g_logPresented;
using Tr2FramePacingAL::g_gpuFrameMs;
using Tr2FramePacingAL::g_gpuFrameSerial;
using Tr2FramePacingAL::g_upscaleGpuMs;
using Tr2FramePacingAL::g_upscaleGpuSerial;
using Tr2UpscalingAL::g_renderScale;
TRI_REGISTER_SETTING( "renderScale", g_renderScale );
TRI_REGISTER_SETTING( "androidJavaVM", g_androidJavaVM );
TRI_REGISTER_SETTING( "androidActivity", g_androidActivity );
TRI_REGISTER_SETTING( "framePacingSwappy", g_swappy );
TRI_REGISTER_SETTING( "framePacingIntervalNs", g_intervalNs );
TRI_REGISTER_SETTING( "framePacingLogPresented", g_logPresented );
TRI_REGISTER_SETTING( "framePacingGpuFrameMs", g_gpuFrameMs );
TRI_REGISTER_SETTING( "framePacingGpuFrameSerial", g_gpuFrameSerial );
TRI_REGISTER_SETTING( "framePacingUpscaleGpuMs", g_upscaleGpuMs );
TRI_REGISTER_SETTING( "framePacingUpscaleGpuSerial", g_upscaleGpuSerial );

// False restores the unchecked TriDevice.SetUpscaling (no refusal, sanitising or change-only
// filter) and a device reset on every applied request, for A/B runs.
bool g_upscalingRequestChecks = true;
TRI_REGISTER_SETTING( "upscalingRequestChecks", g_upscalingRequestChecks );

// True resets the Vulkan device after an upscaler switch, as dx12 does, for A/B runs. The default
// switches the technique in place (TriDeviceVulkan.cpp), without the reset's swap chain rebuild and
// empty frame. Registered on every backend (below); only Vulkan reads it.
bool g_upscalerSwitchResetVulkan = false;
TRI_REGISTER_SETTING( "vulkanUpscalerSwitchReset", g_upscalerSwitchResetVulkan );

extern uint32_t g_streamlineAppID;
TRI_REGISTER_SETTING( "streamlineAppID", g_streamlineAppID );

bool g_raytracingEnabled = true;
TRI_REGISTER_SETTING( "raytracingEnabled", g_raytracingEnabled );

#if TRINITY_PLATFORM != TRINITY_VULKAN
// The vulkan* settings exist on every backend so that a game can apply one settings table everywhere:
// off Vulkan, SetValue stores the value and GetValue reads it back, and nothing reads it. The defaults
// are the Vulkan AL's.
namespace
{
uint32_t g_bufferRingSlotCapVulkan = 4096;
bool g_bufferRingNoOverwriteVulkan = true;
bool g_subAllocationVulkan = true;
bool g_bindingCacheVulkan = true;
bool g_dynamicConstantsVulkan = true;
}
#endif
// The Vulkan AL's vertex- and index-buffer ring switches (Tr2PrimaryRenderContextVulkan.h), read at
// every map for writing.
TRI_REGISTER_SETTING( "vulkanRenameSlotCap", g_bufferRingSlotCapVulkan );
TRI_REGISTER_SETTING( "vulkanBufferRingNoOverwrite", g_bufferRingNoOverwriteVulkan );
// The Vulkan AL's buffer memory switch (Tr2MemoryBlocksVulkan.h), read at every buffer creation.
TRI_REGISTER_SETTING( "vulkanSubAllocation", g_subAllocationVulkan );
// The Vulkan AL's draw-path caches (Tr2RenderContextVulkan.h), read at every draw.
TRI_REGISTER_SETTING( "vulkanBindingCache", g_bindingCacheVulkan );
// Set 0 as UNIFORM_BUFFER_DYNAMIC (Tr2RenderContextVulkan.h), read once at device creation.
TRI_REGISTER_SETTING( "vulkanDynamicConstants", g_dynamicConstantsVulkan );

// False turns EveSpaceSceneRenderDriver.Prewarm and TriDevice.ReserveBufferRings into no-ops, for A/B runs.
bool g_renderWarmup = true;
TRI_REGISTER_SETTING( "renderWarmup", g_renderWarmup );

// NOTE: This is a global pointer to a ROT object, initialized by it
// We never want this rot object to die, so we hold a reference here.
BlueBasicPtr<TriDevice> gTriDev;

unsigned long long g_currentFrameCounter = 0;

TriDevice::ResourceSet TriDevice::s_resourcesToBeRemoved;
bool TriDevice::s_iteratingForRelease = false;

const char* TRINITY = "Trinity"; //cookie for the tick

TriDevice::TriDevice( IRoot* lockobj ) :
	PARENTLOCK( m_supportedUpscalingTechniques ),
	mHwnd( 0 ),
	mHeight( 0 ),
	mWidth( 0 ),

	// default render states
	mBackBufferCount( 1 ),
	mSwapEffect( SWAP_EFFECT_DISCARD ),
	mDeviceLost( true ),
	m_deviceType( TriDevice::DEVICE_TYPE_HARDWARE ),

	mAdapter( 0 ),
	mTickInterval( 0 ),
	PARENTLOCK( mViewport ),
	m_animationTime( 0.0f ),
	m_animationTimeScale( 1.0f ),
	m_mipLevelSkipCount( 0U ),
	PARENTLOCK( m_curveSets ),
	m_throttlingState( 0 ),
	m_allowThrottling( true ),
	m_upscalingChanged( false ),
	m_upscalingTechnique( Tr2UpscalingAL::Technique::NONE ),
	m_upscalingSetting( Tr2UpscalingAL::Setting::NATIVE ),
	m_upscalingWithFrameGeneration( false ),

	m_minimumModelLOD( 0 )
{

	m_supportedUpscalingTechniques.SetStructureDefinition( Tr2UpscalingTechniqueInfoDefinition );
	m_supportedUpscalingTechniques.SetDefaultValue( &s_defaultUpscalingTechniqueInfo );

	Tr2DisplayModeInfo empty = { 0 };
	mDisplayMode = empty;
	// At this point, in the constructor, we are just setting defaults.  We really
	// don't know if the device will require an adapter or not (in the case of
	// software rendering an adapter is not necessary).
	ALResult ignoreThisResult =
		Tr2VideoAdapterInfo::GetAdapterDisplayMode( mAdapter, mDisplayMode );
	// In the case where an adapter wouldn't be required (we don't know yet) it
	// is fine for the method above to fail so we must explicitly ignore the result
	// of calling the method (otherwise the results checking, when enabled, would
	// complain).
	ignoreThisResult.GetResult();

	// Set default presentation parameters
	mPresentParam.mode.width = 0;
	mPresentParam.mode.height = 0;
	mPresentParam.mode.refreshRateNumerator = 0;
	mPresentParam.mode.refreshRateDenominator = 1;
	mPresentParam.mode.format = PIXEL_FORMAT_UNKNOWN;
	mPresentParam.mode.scaling = DISPLAY_SCALING_UNSPECIFIED;
	mPresentParam.mode.scanlineOrdering = SCANLINE_ORDER_UNSPECIFIED;
	mPresentParam.backBufferCount = mBackBufferCount;

	mPresentParam.msaaType = 0;
	mPresentParam.msaaQuality = 0;

	mPresentParam.swapEffect = mSwapEffect;
	mPresentParam.outputWindow = 0;
	mPresentParam.windowed = true;

	mPresentParam.presentInterval = PRESENT_INTERVAL_ONE;

	BeOS->RegisterForSimTimeRebase( this );

#ifdef _WIN32
	SetProcessDPIAware();
#endif

	BeClasses->CreateInstanceFromName( "BlueCallbackMan", BlueInterfaceIID<IBlueCallbackMan>(), (void**)&m_postUpdateCallbacks );
}


TriDevice::~TriDevice()
{
	m_scene = (ITr2Scene*)NULL;
	BeOS->UnregisterForSimTimeRebase( this );
}

bool TriDevice::CreateSimpleDevice(
	Tr2WindowHandle hwnd,
	unsigned int width,
	unsigned int height,
	DeviceScreenType type,
	Tr2RenderContextEnum::PresentInterval presentInterval,
	unsigned int adapter )
{
	// Clean out old resources and the old device (if exists)
	DestroyRenderContext();

	// Build a windowd device:
	Tr2PresentParametersAL pp = mPresentParam;

	//Create the device, using those creation parameters present in the device.
	pp.mode.width = width;
	pp.mode.height = height;
	pp.outputWindow = hwnd;
	pp.software = ( m_deviceType == TriDevice::DEVICE_TYPE_SOFTWARE );

	pp.windowed = false;
	if( type == FULLSCREEN )
	{
		Tr2DisplayModeInfo mode;
		if( FAILED( Tr2VideoAdapterInfo::GetAdapterDisplayMode( Tr2VideoAdapterInfo::DEFAULT_ADAPTER, mode ) ) )
		{
			CCP_LOGERR( "Failed to get adapter display mode!" );
			return false;
		}
		pp.mode.format = mode.format;
		pp.mode.refreshRateNumerator = mode.refreshRateNumerator;
		pp.mode.refreshRateDenominator = mode.refreshRateDenominator;
	}
	else if( type == WINDOWED )
	{
		pp.windowed = true;
	}
	pp.presentInterval = presentInterval;
	pp.variableRefreshRateSupported = IsVariableRefreshRateSupported();

	//take nvperfhud into account!
	// Set default settings
	uint32_t adapterToUse = adapter;

	CreateUpscalingTechnique( adapter );
#if TRINITY_TEXTURES_KTX2_ONLY
	if( FAILED( CreateDeviceInt( adapterToUse, hwnd, pp ) ) )
	{
		// A device CreateDeviceInt refused after creating it (a GPU without ASTC) must not stay
		// behind; for a device that was never created this does nothing.
		DestroyRenderContext();
	}
#else
	CreateDeviceInt( adapterToUse, hwnd, pp );
#endif
	ReadUpscalingSetup();

	if( !DeviceExists() )
	{
		// failed to create a device, forced to give up.
		CCP_LOGERR( "Failed to create compatible device!" );
		return false;
	}

	mPresentParam = pp;

	mWidth = width;
	mHeight = height;
	mHwnd = hwnd;
	mDeviceLost = false;
	bool adapterChanged = Tr2VideoAdapterInfo::AreAdaptersDifferent( adapter, mAdapter );
	mAdapter = adapter;

	if( type != NO_ADAPTER && !SetPresentParameters( mAdapter, mPresentParam ) )
	{
		return false;
	}


	if( !InitD3DDevice() )
	{
		return false;
	}

	if( adapterChanged || !m_supportedUpscalingTechniquesKnown )
	{
		UpdateAvailableUpscalingTechniques();
	}
	ValidateUpscalingRequest();
	PrepareDeviceResources();

	BeOS->RegisterForTicks( this, (void*)TRINITY );

	return true;
}

bool TriDevice::InitD3DDevice()
{
	// Get the default viewport
	// fill out local structures
	if( !DeviceExists() )
	{
		return false;
	}

	if( ( mPresentParam.outputWindow || !mPresentParam.software ) && FAILED( Tr2VideoAdapterInfo::GetAdapterDisplayMode( Tr2VideoAdapterInfo::DEFAULT_ADAPTER, mDisplayMode ) ) )
	{
		return false;
	}


	mViewport.x = 0;
	mViewport.y = 0;
	mViewport.width = int( mWidth );
	mViewport.height = int( mHeight );
	mViewport.minZ = 0;
	mViewport.maxZ = 1.0f;

	mDeviceLost = false;
	return true;
}

bool TriDevice::ChangeDevice(
	uint32_t adapter,
	Tr2WindowHandle hWnd,
	const Tr2PresentParametersAL* pp )
{
	bool resetOnly = true;
	bool adaptersChanged = Tr2VideoAdapterInfo::AreAdaptersDifferent( adapter, mAdapter );
	if( !DeviceExists() || hWnd != mHwnd || adaptersChanged )
	{
		resetOnly = false; // reset is not enough, we need to recreate the device.
	}

	if( !pp )
	{
		pp = &mPresentParam;
	}

	if( resetOnly && ResetDevice( adapter, pp ) )
	{
		return true; // reset was enough.
	}

	// Okay, we are creating a new device.
	// release all resources etc.
	// We can handle video memory exhaustion gracefully by releasing the device first.
	if( DeviceExists() )
	{
		ReleaseDeviceResources( TRISTORAGE_ALL );
		Tr2RenderContext::DestroyMainThreadRenderContext();
	}

	Tr2SyncToGpu::GetInstance().Flush();

	CreateUpscalingTechnique( adapter );

	if( FAILED( CreateDeviceInt( adapter, hWnd, *pp ) ) )
	{
#if TRINITY_TEXTURES_KTX2_ONLY
		DestroyRenderContext();   // a device refused for having no ASTC (CreateDeviceInt)
#endif
		return false;
	}
	ReadUpscalingSetup();

	Tr2Renderer::SetResourceCreationAllowed( true );

	mAdapter = adapter;
	mHwnd = hWnd;
	mWidth = pp->mode.width;
	mHeight = pp->mode.height;
	mPresentParam = *pp;
	// find out the mode we are in now
	if( ( mPresentParam.outputWindow || !mPresentParam.software ) &&
		FAILED( Tr2VideoAdapterInfo::GetAdapterDisplayMode( mAdapter, mDisplayMode ) ) )
	{
		return false;
	}

	if( !SetPresentParameters( mAdapter, mPresentParam ) )
	{
		return false;
	}

	InitD3DDevice();
	if( adaptersChanged || !m_supportedUpscalingTechniquesKnown )
	{
		UpdateAvailableUpscalingTechniques();
	}
	ValidateUpscalingRequest();
	PrepareDeviceResources(); //call python to recreate its stuff.

	return true;
}

void TriDevice::SetGeometryLoadDisabled( bool value )
{
	Tr2Renderer::m_disableGeometryLoad = value;
}
void TriDevice::SetTextureLoadDisabled( bool value )
{
	Tr2Renderer::m_disableTextureLoad = value;
}
void TriDevice::SetEffectLoadDisabled( bool value )
{
	Tr2Renderer::m_disableEffectLoad = value;
}
void TriDevice::SetAsyncLoadDisabled( bool value )
{
	Tr2Renderer::m_disableAsyncLoad = value;
}
bool TriDevice::GetGeometryLoadDisabled()
{
	return Tr2Renderer::m_disableGeometryLoad;
}
bool TriDevice::GetTextureLoadDisabled()
{
	return Tr2Renderer::m_disableTextureLoad;
}
bool TriDevice::GetEffectLoadDisabled()
{
	return Tr2Renderer::m_disableEffectLoad;
}
bool TriDevice::GetAsyncLoadDisabled()
{
	return Tr2Renderer::m_disableAsyncLoad;
}


void TriDevice::Update( Be::Time realTime, Be::Time simTime )
{
#if BLUE_WITH_PYTHON
	AutoTasklet _at( PyOS->GetTaskletTimer(), "TriDevice::Update" );
#endif

	TriSrand( simTime );

	// Callbacks to Python when curve sets finish may add curve sets to the device curve sets
	// list. This will mess up the iterator unless we iterate over a copy.
	CTriCurveSetVector curveSets;
	for( auto it = m_curveSets.cbegin(); it != m_curveSets.cend(); ++it )
	{
		curveSets.Insert( -1, ( *it )->GetRawRoot() );
	}
	for( auto it = curveSets.cbegin(); it != curveSets.cend(); ++it )
	{
		( *it )->Update( realTime, simTime );
	}
	curveSets.Remove( -1 );

	// Remember, m_curveSets is a BlueList, must use Remove to get ref-count right.
	for( ssize_t i = 0; i < m_curveSets.GetSize(); )
	{
		TriCurveSet* cs = m_curveSets[i];
		if( !cs->IsPlaying() )
		{
			m_curveSets.Remove( i );
		}
		else
		{
			++i;
		}
	}
}

void TriDevice::DestroyRenderContext()
{
	if( DeviceExists() )
	{
		ReleaseDeviceResources( TRISTORAGE_ALL ); //we are about to release device.
		Tr2RenderContext::DestroyMainThreadRenderContext();
	}
}


//This function attempts to release all device resources that have been allocated
//using the D3DPOOL_DEFAULT  pool (level == TRIRO_DEFAULT) or all device resources (level == TRIRO_ALL).
//This is necessary prior to resetting the device.
void TriDevice::ReleaseDeviceResources( TriStorage s )
{
	// Call those objects that registered with us.  This is the preferred modus operandi in future.
	//The new resource registry.  Objects put themselves here.
	auto& rs = GetResourcesRegistered();

	s_iteratingForRelease = true;
	for( auto it = rs.begin(); it != rs.end(); ++it )
	{
		if( !*it )
		{
			CCP_LOGWARN( "NULL TriDeviceResource found in resource set during TriDevice::ReleaseDeviceResources!" );
		}
		else if( s_resourcesToBeRemoved.find( *it ) != s_resourcesToBeRemoved.end() )
		{
			// ignore, was Unregistered while iterating. We could erase() right here and now,
			// but then we could leave an object dangling until the next reset: happens if we already
			// saw that object earlier in this loop, but gets unregistered due to a ReleaseResources
			// call that comes next.
		}
		else
		{
			( *it )->ReleaseResources( s );
		}
	}
	s_iteratingForRelease = false;
	for( auto it = s_resourcesToBeRemoved.cbegin(); it != s_resourcesToBeRemoved.cend(); ++it )
	{
		rs.erase( *it );
	}
	s_resourcesToBeRemoved.clear();

	USE_MAIN_THREAD_RENDER_CONTEXT();

	// Same goes for the effect state manager
	renderContext.m_esm.ReleaseDeviceResources( s );
	Tr2Renderer::ReleaseDeviceResources( s );

#if BLUE_WITH_PYTHON
	//And the python objects too:
	if( m_pyResourceSet )
	{
		auto gil = PyGILState_Ensure();
		ON_BLOCK_EXIT( [&gil] { PyGILState_Release( gil ); } );

#if PY_MAJOR_VERSION == 2
		BluePySeq keys = BluePy( PyObject_CallMethod( m_pyResourceSet, const_cast<char*>( "keys" ), 0 ) );
		if( !keys )
		{
			CCP_LOGERR( "TriDev: Python callback failed in \"ReleaseDeviceResources\"" );
			PyOS->PyError();
		}
		Py_ssize_t n = keys.Size();
		for( Py_ssize_t i = 0; i < n; i++ )
		{
			BluePy item( keys.Get( i ) );
			if( !PyObject_HasAttrString( item.o, "OnInvalidate" ) )
			{
				// OnInvalidate method is optional, often not needed
				continue;
			}
			BluePy result( PyOS->CallMethodWithTrap( item, "OnInvalidate", "OnInvalidate", "(i)", (int)s ) );
			if( !result )
			{
				PyOS->PyError();
			}
		}
#else
		BluePy keys( PyObject_CallMethod( m_pyResourceSet, "keys", 0 ) );
		if( !keys )
		{
			CCP_LOGERR( "keys() method failed on resource set in \"ReleaseDeviceResources\"" );
			PyOS->PyError();
			return;
		}
		if( !PyIter_Check( keys.o ) )
		{
			CCP_LOGERR( "Could not iterate through resource set keys in \"ReleaseDeviceResources\"" );
			return;
		}

		while( PyObject* next = PyIter_Next( keys ) )
		{
			BluePy item( next );
			if( !PyObject_HasAttrString( next, "OnInvalidate" ) )
			{
				// OnInvalidate method is optional, often not needed
				continue;
			}
			BluePy result( PyOS->CallMethodWithTrap( item, "OnInvalidate", "OnInvalidate", "(i)", (int)s ) );
			if( !result )
			{
				PyOS->PyError();
			}
		}
#endif
	}
#endif

	DestroyDeviceResources( s );

	renderContext.ReleaseDeviceResources();
}

void TriDevice::RebuildDeviceResourcesInPython()
{
	//Call the OnCreate handler on python objects.  This allows them to recreate stuff that they
	//had to release because device became invalid.
#if BLUE_WITH_PYTHON
	if( m_pyResourceSet )
	{
		auto gil = PyGILState_Ensure();
		ON_BLOCK_EXIT( [&gil] { PyGILState_Release( gil ); } );

#if PY_MAJOR_VERSION == 2
		BluePySeq keys = BluePy( PyObject_CallMethod( m_pyResourceSet, const_cast<char*>( "keys" ), 0 ) );
		if( !keys )
		{
			CCP_LOGERR( "TriDev: Python callback failed in \"RebuildDeviceResourcesInPython\"" );
			PyOS->PyError();
		}
		Py_ssize_t n = keys.Size();
		for( Py_ssize_t i = 0; i < n; i++ )
		{
			BluePy item( keys.Get( i ) );
			BluePy result( PyOS->CallMethodWithTrap( item, "OnCreate", "OnCreate", "(N)", PyOS->WrapBlueObject( GetRawRoot() ) ) );
			if( !result )
			{
				PyOS->PyError();
			}
		}
#else
		BluePy keys( PyObject_CallMethod( m_pyResourceSet, "keys", 0 ) );

		if( !keys )
		{
			CCP_LOGERR( "keys() method failed on resource set in \"RebuildDeviceResourcesInPython\"." );
			PyOS->PyError();
			return;
		}
		if( !PyIter_Check( keys.o ) )
		{
			CCP_LOGERR( "Could not iterate through resource set keys in \"RebuildDeviceResourcesInPython\"." );
			return;
		}

		while( PyObject* next = PyIter_Next( keys ) )
		{
			BluePy item( next );
			BluePy result( PyOS->CallMethodWithTrap( item, "OnCreate", "OnCreate", "(N)", PyOS->WrapBlueObject( GetRawRoot() ) ) );
			if( !result )
			{
				PyOS->PyError();
			}
		}
#endif
	}
#endif
}


float TriDevice::AspectRatio()
{
	if( mViewport.height == 0 )
	{
		CCP_ASSERT( 0 ); // should never get here, programmer or usage error it ir happens
		return 0.0f;
	}

	return (float)mViewport.width / (float)mViewport.height;
}

/////////////////////////////////////////////////////////////////////////////////////////
// ITriDevice::SetPresentation
// Called from the App to set some attributes
/////////////////////////////////////////////////////////////////////////////////////////
bool TriDevice::SetPresentation( int adapter, const Tr2PresentParametersAL* d3dpp )
{
	if( d3dpp )
	{
		mAdapter = adapter;
		mPresentParam = *d3dpp;
		mHwnd = d3dpp->outputWindow;
		mWidth = d3dpp->mode.width;
		mHeight = d3dpp->mode.height;
		BeOS->RegisterForTicks( this, (void*)TRINITY );
	}
	else
	{
		InvalidateAndUnregisterForTicks();
	}
	return true;
}

void TriDevice::InvalidateAndUnregisterForTicks()
{
	DestroyRenderContext();
	BeOS->UnregisterForTicks( this, (void*)TRINITY );
	mHwnd = 0;
	mWidth = mHeight = 0;
}

static const float ANIMATION_TIME_MAX = 3600.0f; // One hour

void TriDevice::OnTick( Be::Time realTime, Be::Time simTime, void* cookie )
{
	TRINITY_STATS_SCOPED_TIME( deviceOnTick );

	// Start with statistics on frame time
	static BeTimer s_frameTimer;
	static const int s_fpsValuesCount = 64;
	static double s_frameTimeValues[s_fpsValuesCount] = { 0.0 };
	static double s_generatedFrames[s_fpsValuesCount] = { 0 };

	static double s_frameTimeSum = 0.0;
	static int s_currentFpsValue = 0;
	static double s_generatedFpsSum = 0;

	double frameTime = s_frameTimer.GetSeconds();
#if CCP_STATS_ENABLED
	//CCP_STATS_SET
	g_ccpStatistics_activeFrameTime.Set( frameTime - g_ccpStatistics_presentTime.GetValue() - g_ccpStatistics_throttleTime.GetValue() );
	g_ccpStatistics_frameTime.Set( frameTime );
	if( g_ccpStatistics_frameTimeMin.GetValue() > 0 )
	{
		g_ccpStatistics_frameTimeMin.Set( std::min( frameTime, g_ccpStatistics_frameTimeMin.GetValue() ) );
	}
	else
	{
		g_ccpStatistics_frameTimeMin.Set( frameTime );
	}
	g_ccpStatistics_frameTimeMax.Set( std::max( frameTime, g_ccpStatistics_frameTimeMax.GetValue() ) );
#endif

	if( frameTime > 0.5f )
	{
		CCP_STATS_INC( frameTimeAbove500ms );
	}
	else if( frameTime > 0.4f )
	{
		CCP_STATS_INC( frameTimeAbove400ms );
	}
	else if( frameTime > 0.3f )
	{
		CCP_STATS_INC( frameTimeAbove300ms );
	}
	else if( frameTime > 0.2f )
	{
		CCP_STATS_INC( frameTimeAbove200ms );
	}
	else if( frameTime > 0.1f )
	{
		CCP_STATS_INC( frameTimeAbove100ms );
	}

	double fps = 0.0;
	if( frameTime > 0.0 )
	{
		fps = 1.0 / frameTime;
	}

	CCP_STATS_SET( fpsRaw, fps );

	if( frameTime > 0.5f )
	{
		// If frame time is very high, clear out the values to better show stalls
		// on fps graphs.
		s_frameTimeSum = frameTime * s_fpsValuesCount;
		for( int i = 0; i < s_fpsValuesCount; ++i )
		{
			s_frameTimeValues[i] = frameTime;
		}
	}

	if( m_upscalingWithFrameGeneration )
	{
		s_generatedFpsSum -= s_generatedFrames[s_currentFpsValue];
		double generatedSinceLastPresent = CCP_STATS_GET( generatedFrames );
		s_generatedFrames[s_currentFpsValue] = generatedSinceLastPresent;
		s_generatedFpsSum += generatedSinceLastPresent;

		CCP_STATS_SET( generatedFrames, 0 );
	}
	else
	{
		s_generatedFrames[s_currentFpsValue] = 0;
		s_generatedFpsSum = 0;
	}

	s_frameTimeSum -= s_frameTimeValues[s_currentFpsValue];
	s_frameTimeValues[s_currentFpsValue] = frameTime;
	s_frameTimeSum += frameTime;
	++s_currentFpsValue;
	s_currentFpsValue %= s_fpsValuesCount;

	double avgFps = 0.0;
	// cppcheck-suppress variableScope
	double avgFrametime = 0.0;
	if( frameTime > 0.0 )
	{
		avgFrametime = s_frameTimeSum / (double)s_fpsValuesCount;
		avgFps = 1.0 / avgFrametime;
	}

	CCP_STATS_SET( fps, 100.0 * avgFps );
#if CCP_STATS_ENABLED
	g_ccpStatistics_smoothedFrameTime.Set( avgFrametime );
	CCP_STATS_SET( smoothedGeneratedFrames, 100.0 * ( s_generatedFpsSum / (double)s_fpsValuesCount ) * avgFps );
#endif

	s_frameTimer.Reset();

	++g_currentFrameCounter;

	if( BeCrashes )
	{
		std::string str = std::to_string( g_currentFrameCounter );
		BeCrashes->SetCrashKeyValue( "frameCounter", str.c_str() );
	}

	Be::Time delta = simTime - m_simTime;
	if( delta < 0L )
	{
		delta = 0L;
	}
	float fDelta = (float)( (double)delta / 10000000.0 );
	if( fDelta > 1.0f )
	{
		fDelta = 1.0f;
	}
	m_animationTime += fDelta * m_animationTimeScale;

	if( m_animationTime > ANIMATION_TIME_MAX )
	{
		m_animationTime -= ANIMATION_TIME_MAX;

		cmf::RebaseAllAnimationPlayerClocks( -ANIMATION_TIME_MAX );
#if WITH_GRANNY
		GrannyRecenterAllControlClocks( -ANIMATION_TIME_MAX );
#endif
	}

#if PY_MAJOR_VERSION == 2
	BeOS->NextScheduledEvent( mTickInterval );
#endif
	m_simTime = simTime;
	m_realTime = realTime;

	Update( realTime, simTime );
	HandleRenderTick( realTime, simTime );

	ExecuteMainThreadActions();
	Tr2GpuResourcePool::ClearAllUnusedResources();
}

void TriDevice::OnSimClockRebase( Be::Time oldTime, Be::Time newTime )
{
	m_simTime += newTime - oldTime;
}

float TriDevice::GetAnimationTimeElapsed( float startTime )
{
	// This is temporary until we make an animation clock class that can be recentered globally
	// from TriDevice::Update (like granny does it)
	float elapsed = m_animationTime - startTime;
	if( elapsed < 0.0f )
	{
		elapsed += ANIMATION_TIME_MAX;
	}
	return elapsed;
}

// Convenience function.
bool TriDevice::ResetDevice()
{
	return ResetDevice( mAdapter, &mPresentParam );
}

// Reset the device.  Much required.  Note, the device should be NOTRESET here.
bool TriDevice::ResetDevice( unsigned adapter, const Tr2PresentParametersAL* pp )
{
	CCP_LOGNOTICE( "Starting Device Reset Resource Release" );

	// Prevent a second device reset from being triggered by python code within this context
	static bool inReset = false;

	if( inReset )
	{
		return true;
	}
	inReset = true;
	ON_BLOCK_EXIT( [&] { inReset = false; } );
	++m_deviceResetCount;

	Tr2Renderer::SetResourceCreationAllowed( false );

	ReleaseDeviceResources( TRISTORAGE_VIDEOMEMORY );

	if( !DeviceExists() )
	{
		CCP_LOGERR( "Device Reset: No device available" );
		return false;
	}

	if( !pp )
	{
		pp = &mPresentParam;
	}

	if( !SetPresentParameters( adapter, *pp ) )
	{
		return false;
	}

	// success!
	mWidth = pp->mode.width;
	mHeight = pp->mode.height;
	mPresentParam = *pp;

	// We may have changed display modes
	if( ( mPresentParam.outputWindow || !mPresentParam.software ) && FAILED( Tr2VideoAdapterInfo::GetAdapterDisplayMode( mAdapter, mDisplayMode ) ) )
	{
		CCP_LOGNOTICE( "Device Reset: Adapter Display Mode Changed" );
		Tr2Renderer::SetResourceCreationAllowed( true );
		return false;
	}

	if( !InitD3DDevice() )
	{
		CCP_LOGERR( "Device Reset: Failed to initialize device" );
		return false;
	}

	mAdapter = adapter;

	Tr2Renderer::SetResourceCreationAllowed( true );

	CCP_LOGNOTICE( "Device Reset: Re-Preparing Resources" );
	PrepareDeviceResources();

	CCP_LOGNOTICE( "Device Reset: Completed Successfully" );
	return true;
}

#if BLUE_WITH_PYTHON
PyObject* TriDevice::PythonCreateDeviceHelper( PyObject* args, DeviceScreenType screenType )
{
	TriPythonContext pythonCtx;

	unsigned PY_LONG_LONG hwnd = 0;
	int width = 0;
	int height = 0;
	int presentInterval = Tr2RenderContextEnum::PRESENT_INTERVAL_IMMEDIATE;
	int adapter = Tr2VideoAdapterInfo::DEFAULT_ADAPTER;

	if( screenType != NO_ADAPTER && !PyArg_ParseTuple( args, "K|iiii", &hwnd, &width, &height, &presentInterval, &adapter ) )
	{
		return nullptr;
	}

	width = std::max( 0, width );
	height = std::max( 0, height );

#if __APPLE__
	void* hwndAsPtr = (void*)hwnd;
	bool OK = CreateSimpleDevice( ( __bridge Tr2WindowHandle )( hwndAsPtr ), width, height, screenType, Tr2RenderContextEnum::PresentInterval( presentInterval ), adapter );
#elif defined( _WIN32 )
	bool OK = CreateSimpleDevice( reinterpret_cast<Tr2WindowHandle>( hwnd ), width, height, screenType, Tr2RenderContextEnum::PresentInterval( presentInterval ), adapter );
#else
	// Tr2WindowHandle is uintptr_t off Windows and Apple (trinityal/StdAfx.h), so this is
	// an integer-to-integer conversion: reinterpret_cast is not allowed between those.
	bool OK = CreateSimpleDevice( static_cast<Tr2WindowHandle>( hwnd ), width, height, screenType, Tr2RenderContextEnum::PresentInterval( presentInterval ), adapter );
#endif

	if( !OK )
	{
		return nullptr;
	}

	Py_RETURN_NONE;
}

PyObject* TriDevice::PyCreateWindowedDevice( PyObject* args )
{
	return PythonCreateDeviceHelper( args, WINDOWED );
}

PyObject* TriDevice::PyCreateFullScreenDevice( PyObject* args )
{
	return PythonCreateDeviceHelper( args, FULLSCREEN );
}

PyObject* TriDevice::PyCreateWindowlessDevice( PyObject* args )
{
	return PythonCreateDeviceHelper( args, NO_ADAPTER );
}

PyObject* TriDevice::PyRegisterResource( PyObject* args )
{
	PyObject* obj;
	if( !PyArg_ParseTuple( args, "O:RegisterResource", &obj ) )
	{
		return nullptr;
	}

	if( !m_pyResourceSet )
	{
		//Initialize a weakref.WeakKeyDictionary object
		BluePy module( PyImport_Import( BluePyStr( "weakref" ) ) );
		if( !module )
		{
			return nullptr;
		}
		m_pyResourceSet = BluePy( PyObject_CallMethod( module, const_cast<char*>( "WeakKeyDictionary" ), 0 ) );
		if( !m_pyResourceSet )
		{
			return nullptr;
		}
	}

	if( !PyObject_HasAttrString( obj, "OnCreate" ) )
	{
		PyErr_SetString( PyExc_TypeError, "Object has no OnCreate method" );
		return nullptr;
	}

	//Add the object as a key in the dictionary
	return PyObject_CallMethod( m_pyResourceSet, const_cast<char*>( "__setitem__" ), const_cast<char*>( "OO" ), obj, Py_None );
}
#endif

bool TriDevice::SetPresentParameters( unsigned adapter, const Tr2PresentParametersAL& pp )
{
	if( mHwnd == 0 && pp.software )
	{
		return true;
	}

	USE_MAIN_THREAD_RENDER_CONTEXT();

	auto hr = renderContext.SetPresentParameters( adapter, pp );
	if( FAILED( hr ) )
	{
		LogAllLiveResources( TRISTORAGE_VIDEOMEMORY );
		CCP_LOGERR( "Device Reset failed: 0x%X", unsigned( hr.GetResult() ) );
		return false;
	}
	return true;
}

bool TriDevice::SetOutputWindow( Tr2WindowHandle window )
{
	// The record is updated only on success: a failed rebuild leaves the device describing
	// the surface it still has, so a later same-handle SetPresentParameters (a resize) does
	// not silently retarget it. mHwnd is what SetPresentParameters' software early-return and
	// the device-creation path read, so it follows the present parameters, as SetupDevice does.
	Tr2PresentParametersAL pp = mPresentParam;
	pp.outputWindow = window;
	if( !SetPresentParameters( mAdapter, pp ) )
	{
		return false;
	}
	mPresentParam.outputWindow = window;
	mHwnd = window;
	return true;
}

#if TRINITY_PLATFORM != TRINITY_VULKAN
// The buffer rings that wait and spill at their cap are the Vulkan AL's; ProbeBufferRing and the
// overflow counts are in TriDeviceVulkan.cpp.
std::map<std::string, uint64_t> TriDevice::GetBufferRingOverflows()
{
	return {};
}

uint64_t TriDevice::GetBufferRingOverflowCount( const std::string& )
{
	return 0;
}

void TriDevice::ResetBufferRingOverflows()
{
}

int32_t TriDevice::ProbeBufferRing( const std::string&, uint32_t )
{
	CCP_LOGERR( "ProbeBufferRing: Vulkan only" );
	return -1;
}

int32_t TriDevice::CheckBufferRingProbe()
{
	CCP_LOGERR( "CheckBufferRingProbe: Vulkan only" );
	return -1;
}

std::map<std::string, uint64_t> TriDevice::GetVulkanMemoryStats()
{
	return {};
}

uint64_t TriDevice::GetVulkanMemoryStat( const std::string& )
{
	return 0;
}

std::map<std::string, uint64_t> TriDevice::GetPipelineStats()
{
	return {};
}

uint64_t TriDevice::GetPipelineStat( const std::string& )
{
	return 0;
}

void TriDevice::ResetPipelineStats()
{
}

bool TriDevice::ReserveBufferRings( uint32_t, uint32_t, uint64_t, uint32_t )
{
	return false;
}
#endif

std::string TriDevice::GetPresentMode()
{
#if TRINITY_PLATFORM == TRINITY_VULKAN
	USE_MAIN_THREAD_RENDER_CONTEXT();
	switch( renderContext.GetPresentModeVulkan() )
	{
	case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
	case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
	case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
	case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
	default: break;
	}
#endif
	return "";
}

bool TriDevice::SetBackBufferSize( int32_t width, int32_t height )
{
	if( width <= 0 || height <= 0 )
	{
		CCP_LOGERR( "SetBackBufferSize: %dx%d is not a size", int( width ), int( height ) );
		return false;
	}
	if( !DeviceExists() )
	{
		CCP_LOGERR( "SetBackBufferSize: no device" );
		return false;
	}
	if( uint32_t( width ) == mPresentParam.mode.width && uint32_t( height ) == mPresentParam.mode.height &&
		width == mWidth && height == mHeight )
	{
		return true;
	}

	Tr2PresentParametersAL pp = mPresentParam;
	pp.mode.width = uint32_t( width );
	pp.mode.height = uint32_t( height );

	ReleaseDeviceResources( TRISTORAGE_ALL );
	if( !SetPresentParameters( mAdapter, pp ) )
	{
		// Back to the size the record still describes, so the device keeps presenting.
		SetPresentParameters( mAdapter, mPresentParam );
		PrepareDeviceResources();
		return false;
	}
	mPresentParam = pp;
	mWidth = width;
	mHeight = height;
	mViewport.width = int( mWidth );
	mViewport.height = int( mHeight );
	PrepareDeviceResources();
	return true;
}

#if BLUE_WITH_PYTHON
PyObject* TriDevice::PySetOutputWindow( PyObject* args )
{
	// The same three-way cast PythonCreateDeviceHelper uses for hwnd, for the same reason:
	// Tr2WindowHandle is HWND on Windows, an ObjC id on Apple, and uintptr_t everywhere else,
	// and only one of the three casts is legal for each.
	unsigned PY_LONG_LONG handle = 0;
	if( !PyArg_ParseTuple( args, "K:SetOutputWindow", &handle ) )
	{
		return nullptr;
	}
#if __APPLE__
	void* handleAsPtr = (void*)handle;
	const bool ok = SetOutputWindow( ( __bridge Tr2WindowHandle )( handleAsPtr ) );
#elif defined( _WIN32 )
	const bool ok = SetOutputWindow( reinterpret_cast<Tr2WindowHandle>( handle ) );
#else
	const bool ok = SetOutputWindow( static_cast<Tr2WindowHandle>( handle ) );
#endif
	return PyBool_FromLong( ok );
}

PyObject* TriDevice::PyWaitForGpu( PyObject* args )
{
	if( !PyArg_ParseTuple( args, ":WaitForGpu" ) )
	{
		return nullptr;
	}
	double waitedMs = 0.0;
	const char* status = "none";
	if( DeviceExists() )
	{
		USE_MAIN_THREAD_RENDER_CONTEXT();
		// The GIL stays held: the wait is a frame or two at most, and the render context is the
		// main thread's.
		renderContext.WaitForSubmittedWork( waitedMs, status );
	}
	return Py_BuildValue( "(ds)", waitedMs, status );
}
#endif

void TriDevice::PrepareDeviceResources()
{
	// Rebuild C++ device resources
	const ResourceSet& rs = GetResourcesRegistered();
	for( auto i = rs.cbegin(); i != rs.cend(); ++i )
	{
		Tr2DeviceResource* resource = *i;
		if( resource )
		{
			resource->PrepareResources();
		}
		else
		{
			CCP_LOGWARN( "NULL ITriDeviceResource found in resource set during TriDevice::PrepareDeviceResources!" );
		}
	}

	Tr2Renderer::PrepareDeviceResources();

	// Rebuild Python device resources
	RebuildDeviceResourcesInPython();
}

TriDevice::ResourceSet& TriDevice::GetResourcesRegistered()
{
	static NeverEndingSingleton<TriDevice::ResourceSet> registered;
	return registered.GetInstance();
}

#if BLUE_WITH_PYTHON
void TriDevice::PyRender()
{
	TriPythonContext pythonCtx;
	Render();
}
#endif

// We need to guard access to the resource set. As an example, the EveShip2Builder
// copies sprite sets on a background thread - these sprite sets are registered
// here, and the builder might happen to do that just as something is being
// created on the main thread.
//
// Never destroyed, like the set it guards (GetResourcesRegistered). Resources still unregister
// during static destruction: blue's MotherLode releases cached effects from its own destructor,
// and on Linux blue.so's destructors run after this module's, so a function-local static mutex
// was already destroyed and locking it hung the process at exit.
CcpMutex& GetResourcesRegisteredMutex()
{
	static CcpMutex* s_resourcesRegisteredMutex = new CcpMutex( "TriDevice", "s_resourcesRegisteredMutex" );
	return *s_resourcesRegisteredMutex;
}

// We manage a set of weak references to objects that have registered themselves
// to be notified for an Invalidate call.  To release device resources when required.
void TriDevice::RegisterResource( Tr2DeviceResource* resource )
{
	CcpAutoMutex guard( GetResourcesRegisteredMutex() );
	GetResourcesRegistered().insert( resource );
}

void TriDevice::UnregisterResource( Tr2DeviceResource* resource )
{
	CcpAutoMutex guard( GetResourcesRegisteredMutex() );
	auto& reg = GetResourcesRegistered();

	if( !s_iteratingForRelease )
	{
		reg.erase( resource );
	}
	else
	{
		s_resourcesToBeRemoved.insert( resource );
	}
}

Tr2RenderContext* TriDevice::GetRenderContext()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	return &static_cast<Tr2RenderContext&>( renderContext );
}

unsigned TriDevice::GetRenderingPlatformID()
{
	return TRINITY_PLATFORM;
}

void TriDevice::SetRenderJobs( Tr2RenderJobs* renderJobs )
{
	m_renderJobs = renderJobs;
}

void TriDevice::GetPickRayFromViewport( int x, int y, TriViewport* viewport, const Matrix& view, const Matrix& proj, Vector3& rayWorld, Vector3& startWorld )
{
	float xp, yp;
	ScreenToProjection( x, y, &xp, &yp, viewport );

	ConvertProjectionCoordToWorldPickRay( xp, yp, &proj, &view, &startWorld, &rayWorld );
}

void TriDevice::ScreenToProjection( int x, int y, float* fx, float* fy )
{
	ScreenToProjection( x, y, fx, fy, &mViewport );
}

void TriDevice::ScreenToProjection( int x, int y, float* fx, float* fy, const TriViewport* viewport )
{
	x = x - viewport->x;
	y = y - viewport->y;
	const int w = viewport->width;
	const int h = viewport->height;

	//DX maps viewport pixel _centres_ to the view space.  So, for four pixels, pixel no 3 maps to 1 and no 0 to -1
	//(some other implementations map pixel _edges_ to the screen, this would give different results.
	*fx = (float)( 2 * x ) / ( w - 1 ) - 1.0f;
	*fy = (float)( 2 * y ) / ( h - 1 ) - 1.0f;
	*fy = -*fy;
}

bool TriDevice::Render()
{
	D3DPERF_EVENT( L"TriDevice::Render" );

	// We need to throttle the client right after Present call, so that GPU can have a break
	Throttle();




	USE_MAIN_THREAD_RENDER_CONTEXT();

	Tr2SyncToGpu::GetInstance().Tick();

	Tr2Viewport vp;
	mViewport.ConvertToTr2Viewport( vp );
	renderContext.SetViewport( vp );

	Tr2GpuProfiler::GetProfiler().BeginFrame( Tr2Renderer::GetCurrentFrameCounter() );

	// start rendering
	Tr2Renderer::BeginFrame();

	Tr2Renderer::BeginRenderContext();

	Tr2Renderer::ReserveQuadListIndexBuffer( 0 );

	if( m_renderJobs )
	{
		m_renderJobs->Run( m_realTime, m_simTime );
	}

	Tr2GpuProfiler::GetProfiler().EndFrame();
	Tr2Renderer::EndRenderContext();
	Tr2Renderer::EndFrame();

	return true;
}

void TriDevice::AddPostUpdateCallback( IBlueCallbackMan::CallbackFunc cb, void* context )
{
	m_postUpdateCallbacks->Add( cb, context, IBlueCallbackMan::BCBF_NONE, nullptr );
}

namespace
{
void LogObject( Tr2ALMemoryType memoryType, const Tr2DeviceResourceDescriptionAL& description )
{
	std::string message;
	for( auto it = description.begin(); it != description.end(); ++it )
	{
		message += it->first;
		message += ": ";
		message += it->second;
		message += ", ";
	}

	CCP_LOGERR( "%s", message.c_str() );
};
}

void TriDevice::LogAllLiveResources( Tr2ALMemoryTypes flags )
{
	DescribeDeviceResources( &LogObject );
}

bool TriDevice::SupportsRenderTargetFormat( Tr2RenderContextEnum::PixelFormat format ) const
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	if( renderContext.IsValid() )
	{
		return Tr2VideoAdapterInfo::SupportsRenderTargetFormat( unsigned( mAdapter ), format );
	}
	return Tr2VideoAdapterInfo::SupportsRenderTargetFormat( Tr2VideoAdapterInfo::DEFAULT_ADAPTER, format );
}

void TriDevice::Throttle() const
{
	uint32_t sleepTime = 0;
	uint32_t numThreads = std::max( tbb::info::default_concurrency(), 1 );

	if( m_allowThrottling )
	{
		if( GetThrottling( WINDOW_OUT_OF_FOCUS ) )
		{
			sleepTime = std::max( sleepTime, 10u );
			numThreads = std::max( numThreads / 4, 1u ); //Reduce thread count to 1/4th, clamped to at least 1.
		}
		if( GetThrottling( THERMAL_STATE ) )
		{
			sleepTime = std::max( sleepTime, 20u );
			numThreads = 1;
		}
		if( GetThrottling( WINDOW_HIDDEN ) )
		{
			sleepTime = std::max( sleepTime, 20u );
			numThreads = 1;
		}
	}

	if( sleepTime > 0 )
	{
		TRINITY_STATS_SCOPED_TIME( throttleTime );
		CcpThreadSleep( sleepTime );
	}

#if TBB_ENABLED
	SetThreadCount( numThreads );
#endif
}

bool TriDevice::ShouldSkipFrame() const
{
	static unsigned s_tickCounter = 0;
	if( m_allowThrottling && GetThrottling( WINDOW_HIDDEN ) )
	{
		//Update the game very occasionally, as things like missiles need to be handled
		// even if we're not actually rendering anything.
		++s_tickCounter %= 50;
		if( s_tickCounter != 0 )
		{
			return true;
		}
	}
	return false;
}

void TriDevice::SetThrottling( ThrottlingReason reason, bool on )
{
	if( on )
	{
		m_throttlingState |= reason;
	}
	else
	{
		m_throttlingState &= ~reason;
	}
}

bool TriDevice::GetThrottling( ThrottlingReason reason ) const
{
	return ( m_throttlingState & reason ) != 0;
}

bool TriDevice::IsVariableRefreshRateSupported() const
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	return renderContext.GetCaps().SupportsVariableRefreshRate();
}

void TriDevice::UpdateAvailableUpscalingTechniques()
{

	m_supportedUpscalingTechniques.clear();
	extern bool g_force_fsr1_availability;
	g_force_fsr1_availability = !g_newUpscalersEnabled;
	if( !g_newUpscalersEnabled )
	{
		// only allow FSR1
		Tr2UpscalingTechniqueInfo technique = {
			Tr2UpscalingAL::FSR1,
			Tr2UpscalingAL::Setting::PERFORMANCE | Tr2UpscalingAL::Setting::BALANCED | Tr2UpscalingAL::Setting::QUALITY | Tr2UpscalingAL::Setting::ULTRA_QUALITY,
			false
		};
		m_supportedUpscalingTechniques.Append( &technique );
		m_supportedUpscalingTechniquesKnown = true;
		return;
	}

	// this method needs to be called after a device has been called
	USE_MAIN_THREAD_RENDER_CONTEXT();

	for( auto& techInfo : renderContext.GetSupportedUpscalingTechniques( mAdapter ) )
	{
		Tr2UpscalingTechniqueInfo technique{};
		std::tie( technique.technique, technique.supportedSettings, technique.framegen ) = techInfo;
		m_supportedUpscalingTechniques.Append( &technique );
	}
	// Before the device exists the render context lists nothing, which says nothing about support.
	m_supportedUpscalingTechniquesKnown = DeviceExists();
}

void TriDevice::CreateUpscalingTechnique( uint32_t adapter )
{
	USE_MAIN_THREAD_RENDER_CONTEXT();

	auto upscalingResult = renderContext.EnableUpscaling( m_upscalingRequest.technique, m_upscalingRequest.setting, m_upscalingRequest.frameGeneration, adapter );
	if( upscalingResult != Tr2UpscalingAL::Result::OK )
	{
		CCP_LOGWARN( "Could not enable upscaling technique %s", Tr2UpscalingAL::GetTechniqueName( m_upscalingRequest.technique ) );
		Tr2UpscalingAL::LogResult( upscalingResult );
	}
	ReadUpscalingSetup();

	m_upscalingChanged = false;
}

void TriDevice::ReadUpscalingSetup()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();

	// What the render context applied: it may have refused the technique, or sanitised the
	// setting or the frame generation flag.
	bool temporal;
	renderContext.GetUpscalingSetup( m_upscalingTechnique, m_upscalingSetting, m_upscalingWithFrameGeneration, temporal );
}

TriDevice::UpscalingState TriDevice::GetAppliedUpscaling() const
{
	return { m_upscalingTechnique, m_upscalingSetting, m_upscalingWithFrameGeneration };
}

bool TriDevice::SanitiseUpscalingRequest( UpscalingState& request ) const
{
	if( request.technique == Tr2UpscalingAL::Technique::NONE )
	{
		request = UpscalingState();
		return true;
	}
	if( !m_supportedUpscalingTechniquesKnown )
	{
		return true;
	}
	const Tr2UpscalingTechniqueInfo* info = nullptr;
	for( const auto& candidate : m_supportedUpscalingTechniques )
	{
		if( candidate.technique == uint32_t( request.technique ) )
		{
			info = &candidate;
			break;
		}
	}
	if( info == nullptr )
	{
		return false;
	}
	request.frameGeneration = request.frameGeneration && info->framegen;
	if( info->supportedSettings != 0 && ( info->supportedSettings & uint32_t( request.setting ) ) == 0 )
	{
		// The nearest offered value, as Tr2UpscalingTechniqueAL::SanitizeState picks it, so the
		// request compares equal to what the technique will report.
		const int64_t asked = int64_t( request.setting );
		uint32_t bestDistance = std::numeric_limits<uint32_t>::max();
		for( uint32_t bit = 1; bit != 0 && bit <= info->supportedSettings; bit <<= 1 )
		{
			if( info->supportedSettings & bit )
			{
				const uint32_t distance = uint32_t( std::abs( asked - int64_t( bit ) ) );
				if( distance < bestDistance )
				{
					bestDistance = distance;
					request.setting = Tr2UpscalingAL::Setting( bit );
				}
			}
		}
	}
	return true;
}

static void LogRefusedUpscalingRequest( Tr2UpscalingAL::Technique refused, Tr2UpscalingAL::Technique kept )
{
	CCP_LOGWARN( "Could not enable upscaling technique %s: supportedUpscalingTechniques does not list it; %s stays", Tr2UpscalingAL::GetTechniqueName( refused ), Tr2UpscalingAL::GetTechniqueName( kept ) );
	// The supported list is what this device can run, so the refusal is the render context's
	// HARDWARE_NOT_SUPPORTED, logged in its words for log readers that look for it.
	Tr2UpscalingAL::LogResult( Tr2UpscalingAL::Result::HARDWARE_NOT_SUPPORTED );
}

void TriDevice::ValidateUpscalingRequest()
{
	if( !g_upscalingRequestChecks )
	{
		return;
	}
	UpscalingState request = m_upscalingRequest;
	if( !SanitiseUpscalingRequest( request ) )
	{
		LogRefusedUpscalingRequest( request.technique, m_upscalingTechnique );
		m_upscalingRequest = GetAppliedUpscaling();
		return;
	}
	m_upscalingRequest = request;
	if( m_upscalingRequest != GetAppliedUpscaling() )
	{
		m_upscalingChanged = true;
	}
}

void TriDevice::SetUpscaling( Tr2UpscalingAL::Technique technique, Tr2UpscalingAL::Setting setting, bool frameGeneration )
{
	UpscalingState request = { technique, setting, frameGeneration };
	if( !g_upscalingRequestChecks )
	{
		m_upscalingChanged = request != GetAppliedUpscaling();
		m_upscalingRequest = request;
		m_upscalingTechnique = technique;
		m_upscalingSetting = setting;
		m_upscalingWithFrameGeneration = frameGeneration;
		return;
	}
	if( !SanitiseUpscalingRequest( request ) )
	{
		LogRefusedUpscalingRequest( technique, m_upscalingTechnique );
		return;
	}
	if( request == m_upscalingRequest )
	{
		return;
	}
	m_upscalingRequest = request;
	m_upscalingChanged = true;
}

uint32_t TriDevice::CreateUpscalingContext( uint32_t displayWidth, uint32_t displayHeight, Tr2RenderContextEnum::PixelFormat sourceFormat, Tr2RenderContextEnum::DepthStencilFormat depthFormat, bool allowFramegen, Be::Optional<uint32_t> existingContext )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );

	USE_MAIN_THREAD_RENDER_CONTEXT();

	Tr2UpscalingAL::UpscalingContextParams params = Tr2UpscalingAL::UpscalingContextParams( renderContext );
	params.allowFramegen = allowFramegen;
	params.displayWidth = displayWidth;
	params.displayHeight = displayHeight;
	params.sourceFormat = sourceFormat;
	params.depthFormat = depthFormat;

	auto context = renderContext.CreateUpscalingContext( params, existingContext.IsAssigned() ? existingContext.GetValue() : Tr2UpscalingAL::INVALID_CONTEXT_ID );
	if( context )
	{
		return context->GetID();
	}
	return Tr2UpscalingAL::INVALID_CONTEXT_ID;
}

void TriDevice::DeleteUpscalingContext( uint32_t contextID )
{
	TRINITY_STATS_ZONE( __FUNCTION__ );
	USE_MAIN_THREAD_RENDER_CONTEXT();
	renderContext.DeleteUpscalingContext( contextID );
}

Vector2 TriDevice::GetRenderResolution( uint32_t upscalingContextId )
{
	if( m_upscalingTechnique != Tr2UpscalingAL::Technique::NONE )
	{
		USE_MAIN_THREAD_RENDER_CONTEXT();
		auto upscalingContext = renderContext.GetUpscalingContext( upscalingContextId );

		if( upscalingContext != nullptr )
		{
			uint32_t renderWidth, renderHeight;
			upscalingContext->GetRenderDimensions( renderWidth, renderHeight );
			return Vector2( float( renderWidth ), float( renderHeight ) );
		}
	}
	return Vector2( -1.0f, -1.0 );
}

bool TriDevice::SupportsRaytracing()
{
	USE_MAIN_THREAD_RENDER_CONTEXT();
	return g_raytracingEnabled && renderContext.GetCaps().SupportsRaytracing();
}

#if BLUE_WITH_PYTHON
PyObject* TriDevice::PyGetUpscalingInfo( PyObject* args )
{
	uint32_t contextId = Tr2UpscalingAL::INVALID_CONTEXT_ID;

	if( !PyArg_ParseTuple( args, "|I", &contextId ) )
	{
		return nullptr;
	}

	Tr2UpscalingAL::Technique technique;
	Tr2UpscalingAL::Setting setting;
	bool frameGeneration;
	bool temporal;

	USE_MAIN_THREAD_RENDER_CONTEXT();
	renderContext.GetUpscalingSetup( technique, setting, frameGeneration, temporal );

	auto result = PyDict_New();

	auto value = ToPython( Tr2UpscalingAL::GetTechniqueName( technique ) );
	PyDict_SetItemString( result, "techniqueName", value );
	Py_DecRef( value );

	value = ToPython( technique );
	PyDict_SetItemString( result, "technique", value );
	Py_DecRef( value );

	value = ToPython( Tr2UpscalingAL::GetSettingName( setting ) );
	PyDict_SetItemString( result, "settingName", value );
	Py_DecRef( value );

	value = ToPython( setting );
	PyDict_SetItemString( result, "setting", value );
	Py_DecRef( value );

	value = PyBool_FromLong( frameGeneration );
	PyDict_SetItemString( result, "frameGeneration", value );
	Py_DecRef( value );

	value = PyBool_FromLong( temporal );
	PyDict_SetItemString( result, "temporal", value );
	Py_DecRef( value );

	if( contextId != Tr2UpscalingAL::INVALID_CONTEXT_ID )
	{
		auto info = renderContext.GetUpscalingInfo( contextId );
		auto contextInfo = PyDict_New();

		value = PyLong_FromSize_t( contextId );
		PyDict_SetItemString( contextInfo, "id", value );
		Py_DecRef( value );

		value = PyLong_FromSize_t( info.displayWidth );
		PyDict_SetItemString( contextInfo, "displayWidth", value );
		Py_DecRef( value );

		value = PyLong_FromSize_t( info.displayHeight );
		PyDict_SetItemString( contextInfo, "displayHeight", value );
		Py_DecRef( value );

		value = PyLong_FromSize_t( info.renderWidth );
		PyDict_SetItemString( contextInfo, "renderWidth", value );
		Py_DecRef( value );

		value = PyLong_FromSize_t( info.renderHeight );
		PyDict_SetItemString( contextInfo, "renderHeight", value );
		Py_DecRef( value );

		value = PyBool_FromLong( info.hasSharpening );
		PyDict_SetItemString( contextInfo, "hasSharpening", value );
		Py_DecRef( value );

		value = PyFloat_FromDouble( info.jitterX );
		PyDict_SetItemString( contextInfo, "jitterX", value );
		Py_DecRef( value );

		value = PyFloat_FromDouble( info.jitterY );
		PyDict_SetItemString( contextInfo, "jitterY", value );
		Py_DecRef( value );

		value = PyFloat_FromDouble( info.mipLevelBias );
		PyDict_SetItemString( contextInfo, "mipLevelBias", value );
		Py_DecRef( value );

		value = PyFloat_FromDouble( info.upscalingAmount );
		PyDict_SetItemString( contextInfo, "upscalingAmount", value );
		Py_DecRef( value );

		// Tr2UpscalingAL::DispatchRequirements bits: the inputs the post-process renderer passes to
		// this context's dispatch.
		auto upscalingContext = renderContext.GetUpscalingContext( contextId );
		value = PyLong_FromUnsignedLong( upscalingContext ? upscalingContext->GetDispatchRequirements() : 0 );
		PyDict_SetItemString( contextInfo, "dispatchRequirements", value );
		Py_DecRef( value );

		PyDict_SetItemString( result, "upsclaingContext", contextInfo );
		Py_DecRef( contextInfo );
	}
	return result;
}
#endif

int TriDevice::GetMinimumModelLOD()
{
	return m_minimumModelLOD;
}

void TriDevice::SetMinimumModelLOD( int minimumModelLOD )
{
	if( m_minimumModelLOD == minimumModelLOD )
	{
		return;
	}

	m_minimumModelLOD = minimumModelLOD;

	CcpAutoMutex guard( GetResourcesRegisteredMutex() );

	auto& rs = GetResourcesRegistered();
	for( auto it = rs.begin(); it != rs.end(); ++it )
	{
		TriGeometryRes* geometry = dynamic_cast<TriGeometryRes*>( *it );
		if( !geometry )
		{
			continue;
		}

		geometry->Reload();
	}
}
