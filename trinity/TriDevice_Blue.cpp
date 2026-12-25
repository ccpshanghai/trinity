// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
#include "TriDevice.h"
#include "RenderJob/Tr2RenderJobs.h"

BLUE_DEFINE( TriDevice );

#define TRIDEVICE_Description \
	"TriDevice has been a bit of a trash can through the development of Trinity. Now \r\n\
it only handles the assosiation of scenes and the actual D3D Device. Methods \r\n\
such as picking into the scene etc. will probably be added here."

#if BLUE_WITH_PYTHON
void TriDevice::RefreshDeviceResources()
{
	ReleaseDeviceResources( TRISTORAGE_ALL );
	SetPresentParameters( mAdapter, mPresentParam );
	PrepareDeviceResources();
}

PyObject* BuildTuple( const Vector3& v )
{
	PyObject* tuple = PyTuple_New( 3 );
	PyTuple_SET_ITEM( tuple, 0, PyFloat_FromDouble( v.x ) );
	PyTuple_SET_ITEM( tuple, 1, PyFloat_FromDouble( v.y ) );
	PyTuple_SET_ITEM( tuple, 2, PyFloat_FromDouble( v.z ) );

	return tuple;
}

PyObject* TriDevice::PyGetPickRayFromViewport( PyObject* args )
{
	// Check the arguments
	int x, y;
	PyObject* viewportObj;
	PyObject* viewObj;
	PyObject* projObj;
	if( !PyArg_ParseTuple( args, "iiOOO", &x, &y, &viewportObj, &viewObj, &projObj ) )
	{
		return NULL;
	}

	TriViewport* viewport = BluePythonCast<TriViewport*>( viewportObj );
	if( !viewport )
	{
		return NULL;
	}

	Matrix view;
	if( !BlueExtractArgument( viewObj, view, 3 ) )
	{
		return NULL;
	}

	Matrix proj;
	if( !BlueExtractArgument( projObj, proj, 4 ) )
	{
		return NULL;
	}

	// Call the C++ counterpart
	Vector3 pRay;
	Vector3 pStart;
	GetPickRayFromViewport( x, y, viewport, view, proj, pRay, pStart );

	// Wrap the results a tuple


	PyObject* r = PyTuple_New( 2 );
	PyTuple_SET_ITEM( r, 0, BuildTuple( pRay ) );
	PyTuple_SET_ITEM( r, 1, BuildTuple( pStart ) );

	return r;
}


PyObject* GetVideoMemoryInfo( PyObject* self, PyObject* args )
{
	if( !PyArg_ParseTuple( args, "" ) )
	{
		return NULL;
	}
	if( !gTriDev )
	{
		PyErr_SetString( PyExc_ValueError, "device is not available yet" );
		return nullptr;
	}

#if TRINITY_PLATFORM == TRINITY_DIRECTX12
	CComPtr<IDXGIAdapter1> dxgiAdapter;
	CComPtr<IDXGIOutput> output;

	if( FAILED( TrinityALImpl::GetVideoAdapter( gTriDev->GetAdapter(), &dxgiAdapter, &output ) ) )
	{
		PyErr_SetString( PyExc_OSError, "failed to query the GPU adapter" );
		return nullptr;
	}

	CComQIPtr<IDXGIAdapter3> adapter( dxgiAdapter );
	if( !adapter )
	{
		PyErr_SetString( PyExc_OSError, "no OS support: old Windows version?" );
		return nullptr;
	}

	auto result = PyDict_New();

	auto ExtractInfo = [&]( auto group, const char* groupName ) {
		DXGI_QUERY_VIDEO_MEMORY_INFO info;
		if( FAILED( adapter->QueryVideoMemoryInfo( 0, group, &info ) ) )
		{
			return;
		}

		auto dict = PyDict_New();
		auto value = PyLong_FromSize_t( info.AvailableForReservation );
		PyDict_SetItemString( dict, "AvailableForReservation", value );
		Py_DecRef( value );
		value = PyLong_FromSize_t( info.Budget );
		PyDict_SetItemString( dict, "Budget", value );
		Py_DecRef( value );
		value = PyLong_FromSize_t( info.CurrentReservation );
		PyDict_SetItemString( dict, "CurrentReservation", value );
		Py_DecRef( value );
		value = PyLong_FromSize_t( info.CurrentUsage );
		PyDict_SetItemString( dict, "CurrentUsage", value );
		Py_DecRef( value );
		PyDict_SetItemString( result, groupName, dict );
		Py_DecRef( dict );
	};

	ExtractInfo( DXGI_MEMORY_SEGMENT_GROUP_LOCAL, "Local" );
	ExtractInfo( DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, "NonLocal" );

	return result;
#else
	PyErr_SetString( PyExc_NotImplementedError, "function is not available for this platform" );
	return nullptr;
#endif
}

MAP_FUNCTION(
	"GetVideoMemoryInfo",
	GetVideoMemoryInfo,
	"Returns an API-specific video memory information. Implemented for dx12 only.\n"
	":rtype: dict[str, Dict[str, long]]" );

#endif

const Be::VarChooser TriDeviceTypeChooser[] = {
	// Name		   Value		    Docstring
	{ "HARDWARE", BeCast( TriDevice::DEVICE_TYPE_HARDWARE ), "Hardware device" },
	{ "SOFTWARE", BeCast( TriDevice::DEVICE_TYPE_SOFTWARE ), "Software device" },
	{ 0 }
};

const Be::VarChooser TriDeviceThrottlingReasonChooser[] = {
	{ "WINDOW_OUT_OF_FOCUS", BeCast( TriDevice::WINDOW_OUT_OF_FOCUS ), "" },
	{ "WINDOW_HIDDEN", BeCast( TriDevice::WINDOW_HIDDEN ), "" },
	{ 0 }
};

BLUE_REGISTER_ENUM_EX( "TriDeviceType",
					   TriDevice::DeviceType,
					   TriDeviceTypeChooser,
					   ENUM_REG_ENUM_OBJECT_ON_MODULE );


Be::VarChooser Tr2UpsclaingAL_UpscalingTechnique_Chooser[] = {
	{ "NONE", BeCast( Tr2UpscalingAL::Technique::NONE ), "" },
	{ "FSR1", BeCast( Tr2UpscalingAL::Technique::FSR1 ), "" },
	{ "FSR2", BeCast( Tr2UpscalingAL::Technique::FSR2 ), "" },
	{ "FSR3", BeCast( Tr2UpscalingAL::Technique::FSR3 ), "" },
	{ "DLSS", BeCast( Tr2UpscalingAL::Technique::DLSS ), "" },
	{ "XESS", BeCast( Tr2UpscalingAL::Technique::XESS ), "" },
	{ "METALFX", BeCast( Tr2UpscalingAL::Technique::METALFX ), "" },
	{ "SGSR2_FS", BeCast( Tr2UpscalingAL::Technique::SGSR2_FS ), "Snapdragon Game Super Resolution 2, 2-pass fragment variant" },
	{ "SGSR2_CS", BeCast( Tr2UpscalingAL::Technique::SGSR2_CS ), "Snapdragon Game Super Resolution 2, 3-pass compute variant" },
	{ "ARM_ASR", BeCast( Tr2UpscalingAL::Technique::ARM_ASR ), "Arm Accuracy Super Resolution" },
	{ "BILINEAR", BeCast( Tr2UpscalingAL::Technique::BILINEAR ), "" },
	{ "GSR1", BeCast( Tr2UpscalingAL::Technique::GSR1 ), "" },
	{ 0 }
};

Be::VarChooser Tr2UpsclaingAL_UpscalingSetting_Chooser[] = {
	{ "NATIVE", BeCast( Tr2UpscalingAL::Setting::NATIVE ), "" },
	{ "ULTRA_QUALITY", BeCast( Tr2UpscalingAL::Setting::ULTRA_QUALITY ), "" },
	{ "QUALITY", BeCast( Tr2UpscalingAL::Setting::QUALITY ), "" },
	{ "BALANCED", BeCast( Tr2UpscalingAL::Setting::BALANCED ), "" },
	{ "PERFORMANCE", BeCast( Tr2UpscalingAL::Setting::PERFORMANCE ), "" },
	{ "ULTRA_PERFORMANCE", BeCast( Tr2UpscalingAL::Setting::ULTRA_PERFORMANCE ), "" },
	{ 0 }
};

BLUE_REGISTER_ENUM_EX(
	"UPSCALING_TECHNIQUE",
	Tr2UpscalingAL::Technique,
	Tr2UpsclaingAL_UpscalingTechnique_Chooser,
	ENUM_REG_ENUM_OBJECT_ON_MODULE );

BLUE_REGISTER_ENUM_EX(
	"UPSCALING_SETTING",
	Tr2UpscalingAL::Setting,
	Tr2UpsclaingAL_UpscalingSetting_Chooser,
	ENUM_REG_ENUM_OBJECT_ON_MODULE );


const Be::ClassInfo* TriDevice::ExposeToBlue()
{
	/////////////////////////////////////////
	// Blue class info
	EXPOSURE_BEGIN( TriDevice, "" )

		MAP_INTERFACE( ITriDevice )

		MAP_ATTRIBUTE_WITH_CHOOSER( "swapEffect", mSwapEffect, "na", Be::READWRITE | Be::NOTIFY | Be::PERSIST | Be::ENUM, Tr2RenderContextEnum_SwapEffect_Chooser )
		MAP_ATTRIBUTE( "multiSampleType", mPresentParam.msaaType, "na", Be::READWRITE | Be::NOTIFY | Be::PERSIST )
		MAP_ATTRIBUTE_WITH_CHOOSER( "presentationInterval", mPresentParam.presentInterval, "na", Be::READWRITE | Be::NOTIFY | Be::PERSIST | Be::ENUM, Tr2RenderContextEnum_PresentInterval_Chooser )
		MAP_PROPERTY_READONLY( "presentMode", GetPresentMode, "The swapchain's present mode as chosen for presentationInterval among the surface's: IMMEDIATE, MAILBOX, FIFO or FIFO_RELAXED (Vulkan); empty with no swapchain and on other backends. A presentationInterval change applies at the next RefreshDeviceResources" )
		MAP_METHOD_AND_WRAP(
			"GetBufferRingOverflows",
			GetBufferRingOverflows,
			"What the Vulkan vertex/index-buffer rings did at their slot cap (setting vulkanRenameSlotCap) since the device was\n"
			"created or ResetBufferRingOverflows. A wait blocked on the frame that last took the slot; a spill gave the ring a\n"
			"fresh allocation because the slot belongs to the frame being recorded; an overwrite reused a slot the GPU may still\n"
			"read (only with setting vulkanBufferRingNoOverwrite off). The constant counts are always 0: constant buffers have no\n"
			"ring. Empty on other backends.\n"
			":rtype: dict[str, int] -- constantWaits, constantSpills, constantOverwrites, vertexWaits, vertexSpills, vertexOverwrites" )
		MAP_METHOD_AND_WRAP(
			"GetBufferRingOverflowCount",
			GetBufferRingOverflowCount,
			"One count of GetBufferRingOverflows by its key, for callers that cannot take a dict; 0 for an unknown key.\n"
			":param key: constantWaits, constantSpills, constantOverwrites, vertexWaits, vertexSpills or vertexOverwrites\n"
			":type key: str\n"
			":rtype: int" )
		MAP_METHOD_AND_WRAP(
			"ResetBufferRingOverflows",
			ResetBufferRingOverflows,
			"Sets every count of GetBufferRingOverflows to 0." )
		MAP_METHOD_AND_WRAP(
			"ProbeBufferRing",
			ProbeBufferRing,
			"Checks that the GPU reads what a buffer held when the command was recorded, whatever is written to it later (Vulkan).\n"
			"Writes the probe's buffer of `kind` `locks` times, each time with a unique stamp, and records a GPU copy of the\n"
			"contents right after each write. The buffers live until CheckBufferRingProbe, so calls in several frames share them.\n"
			"Call while a frame is recording (from Python).\n"
			":param kind: 'constant' (a constant buffer, copied into the frame's constant memory as a draw does) or 'vertex' (a\n"
			"    renaming vertex buffer's MapForWriting)\n"
			":type kind: str\n"
			":param locks: how many times to write, at least 1\n"
			":type locks: int\n"
			":rtype: int -- after the call, the blocks of constant memory the frame holds ('constant') or the ring's slot count\n"
			"        ('vertex'); -1 on failure (logged) and on other backends" )
		MAP_METHOD_AND_WRAP(
			"GetVulkanMemoryStats",
			GetVulkanMemoryStats,
			"The Vulkan buffer memory the device holds now. blocks and blockBytes are the shared memory blocks;\n"
			"subAllocations/subAllocatedBytes count buffers whose memory is a range of a block, dedicatedAllocations/\n"
			"dedicatedBytes buffers with an allocation of their own (setting vulkanSubAllocation off when they were created).\n"
			"The same four counts per usage are prefixed vertex, index, constant or other, e.g. vertexSubAllocations. constant\n"
			"counts the blocks of constant memory the frames share; constant buffers themselves are CPU memory and not counted.\n"
			"Buffers only: images and the device's upload memory are not counted. Empty on other backends.\n"
			":rtype: dict[str, int]" )
		MAP_METHOD_AND_WRAP(
			"GetVulkanMemoryStat",
			GetVulkanMemoryStat,
			"One count of GetVulkanMemoryStats by its key, for callers that cannot take a dict; 0 for an unknown key.\n"
			":param key: a key of GetVulkanMemoryStats, e.g. vertexSubAllocations\n"
			":type key: str\n"
			":rtype: int" )
		MAP_METHOD_AND_WRAP(
			"GetPipelineStats",
			GetPipelineStats,
			"The pipelines the Vulkan device created lazily, at their first draw or dispatch, since it was created or\n"
			"ResetPipelineStats. graphics and compute count every pipeline created; preparedGraphics and preparedCompute\n"
			"those created in prepare-only mode (EveSpaceSceneRenderDriver.Prewarm); graphicsCached is the graphics\n"
			"pipelines the device holds now (not reset). Empty on other backends.\n"
			":rtype: dict[str, int]" )
		MAP_METHOD_AND_WRAP(
			"GetPipelineStat",
			GetPipelineStat,
			"One count of GetPipelineStats by its key, for callers that cannot take a dict; 0 for an unknown key.\n"
			":param key: graphics, compute, preparedGraphics, preparedCompute or graphicsCached\n"
			":type key: str\n"
			":rtype: int" )
		MAP_METHOD_AND_WRAP(
			"ResetPipelineStats",
			ResetPipelineStats,
			"Sets the created and prepared counts of GetPipelineStats to 0." )
		MAP_METHOD_AND_WRAP(
			"ReserveBufferRings",
			ReserveBufferRings,
			"Sizes the Vulkan buffer rings ahead of a load, so its first frames do not grow them. An argument of 0 leaves its\n"
			"part alone. Holds until the device is destroyed. Does nothing with the setting renderWarmup off. Call while a\n"
			"frame is recording (from Python).\n"
			":param constantSlots: accepted and does nothing: constant buffers have no ring\n"
			":type constantSlots: int\n"
			":param vertexSlots: slots a renaming (CPU-written) vertex or index buffer created from then on starts with\n"
			"    (default 4; at least 2, at most the setting vulkanRenameSlotCap)\n"
			":type vertexSlots: int\n"
			":param uploadBytes: each frame slot's upload memory grows to at least this many bytes now and stays at least\n"
			"    that large\n"
			":type uploadBytes: int\n"
			":param descriptorPools: each frame slot gets at least this many constant descriptor pools now\n"
			":type descriptorPools: int\n"
			":rtype: bool -- false (logged) when the memory or pools could not be had, and on other backends" )
		MAP_METHOD_AND_WRAP(
			"CheckBufferRingProbe",
			CheckBufferRingProbe,
			"Waits for the copies ProbeBufferRing recorded (a GPU flush) and ends the probe.\n"
			":rtype: int -- how many copies read another stamp than their lock wrote (0: nothing was overwritten); -1 when nothing\n"
			"        was probed or a readback failed (logged)" )

		MAP_ATTRIBUTE( "adapterWidth", mDisplayMode.width, "na", Be::READ )
		MAP_ATTRIBUTE( "adapterHeight", mDisplayMode.height, "na", Be::READ )
		MAP_ATTRIBUTE( "adapterRefreshRate", mDisplayMode.refreshRateDenominator, "na", Be::READ )
		MAP_ATTRIBUTE( "adapter", mAdapter, "na", Be::READ )

		MAP_ATTRIBUTE( "multiSampleQuality", mPresentParam.msaaQuality, "na", Be::READWRITE | Be::NOTIFY | Be::PERSIST )

		MAP_ATTRIBUTE( "scene", m_scene, "na", Be::READWRITE | Be::NOTIFY )

		//MAP_ATTRIBUTE( "ui", mUi, "na", Be::READ )
		MAP_ATTRIBUTE( "width", mWidth, "na", Be::READ )
		MAP_ATTRIBUTE( "height", mHeight, "na", Be::READ )
		MAP_ATTRIBUTE( "viewport", mViewport, "na", Be::READ | Be::PERSIST )
		MAP_ATTRIBUTE_WITH_CHOOSER( "deviceType", m_deviceType, "Hardware/Software device", Be::READWRITE | Be::ENUM, TriDeviceTypeChooser )

		MAP_ATTRIBUTE( "backBufferCount", mBackBufferCount, "na", Be::READWRITE | Be::NOTIFY )
		MAP_ATTRIBUTE( "tickInterval", mTickInterval, "na", Be::READWRITE )

		MAP_ATTRIBUTE_WITH_CHOOSER( "throttlingState", m_throttlingState, "", Be::READ, TriDeviceThrottlingReasonChooser )
		MAP_ATTRIBUTE( "allowThrottling", m_allowThrottling, "", Be::READWRITE )

		MAP_PROPERTY(
			"disableGeometryLoad",
			GetGeometryLoadDisabled,
			SetGeometryLoadDisabled,
			"Set to true to disable loading of external geometry - useful for batch processing of blue files" )
		MAP_PROPERTY(
			"disableTextureLoad",
			GetTextureLoadDisabled,
			SetTextureLoadDisabled,
			"Set to true to disable loading of external textures - useful for batch processing of blue files" )
		MAP_PROPERTY(
			"disableAsyncLoad",
			GetAsyncLoadDisabled,
			SetAsyncLoadDisabled,
			"Set to true to make resource loads synchronous" )
		MAP_ATTRIBUTE(
			"mipLevelSkipCount",
			m_mipLevelSkipCount,
			"Number of high detail mip levels we skip, i.e. chop of the front of the mip chain.",
			Be::READWRITE )

		MAP_ATTRIBUTE(
			"upscalingTechnique",
			m_upscalingTechnique,
			"Upscaling technique.\n"
			":jessica-group: Upscaling\n",
			Be::READ )

		MAP_ATTRIBUTE(
			"upscalingSetting",
			m_upscalingSetting,
			"Upscaling setting.\n"
			":jessica-group: Upscaling\n",
			Be::READ )

		MAP_ATTRIBUTE(
			"frameGeneration",
			m_upscalingWithFrameGeneration,
			"upscaling With Frame Generation.\n"
			":jessica-group: Upscaling\n",
			Be::READ )

		MAP_ATTRIBUTE(
			"supportedUpscalingTechniques",
			m_supportedUpscalingTechniques,
			"List of the supported upscaling techniques. Once the device exists, SetUpscaling refuses a technique it does not\n"
			"list (with the setting upscalingRequestChecks on).\n",
			Be::READ )

		MAP_ATTRIBUTE(
			"deviceResetCount",
			m_deviceResetCount,
			"Device resets since the process started, whatever caused them. An upscaling request resets the device only\n"
			"when it changes the applied technique, setting or frame generation.\n"
			":jessica-group: Upscaling\n",
			Be::READ )

		MAP_PROPERTY(
			"minimumModelLOD",
			GetMinimumModelLOD,
			SetMinimumModelLOD,
			"Prevents the first <minimumModelLOD> model LOD levels from being loaded in, reducing VRAM usage. Does nothing if set to 0 (default)." )



		MAP_ATTRIBUTE( "curveSets", m_curveSets, "Curve sets that are update each frame. Finished curve sets are removed automatically.", Be::READ | Be::PERSIST )

		MAP_ATTRIBUTE( "animationTime", m_animationTime, "Time (in seconds) used for animations", Be::READWRITE )
		MAP_ATTRIBUTE( "animationTimeScale", m_animationTimeScale, "Scale on animation time. Set to 0 to freeze all animations", Be::READWRITE )

		MAP_ATTRIBUTE(
			"onDeviceRemoved",
			m_onDeviceRemoved,
			"Callback function that is called when a GPU device is removed (driver crash, etc.).\n"
			"The function is called with arguments (hr, hrMessage, removedCount, marker) where:\n"
			"hr - HRESULT code for removal reason\n"
			"hrMessage - HRESULT message string\n"
			"lostCount - number of device removed events since the process started\n"
			"maker - GPU marker name last seen before device removal (may not always be available)",
			Be::READWRITE )

		MAP_METHOD_AS_METHOD(
			"CreateWindowedDevice",
			PyCreateWindowedDevice,
			"Create a simple windowed device.\n"
			":param hwnd: A window handle\n"
			":type hwnd: int\n"
			":param width: window area width\n"
			":type width: Optional[int]\n"
			":param height: [0,widht]x[0,height] is the area within the window\n"
			"       that the device will render to. If omitted or either set to 0 the\n"
			"       device will render to the entire window area.\n"
			":type height: Optional[int]\n"
			":param presentInterval: presentation interval\n"
			":type presentInterval: Optional[int]\n"
			":param adapter: video adapter index\n"
			":type adapter: Optional[int]\n"
			":rtype: None" )
		MAP_METHOD_AS_METHOD(
			"CreateFullScreenDevice",
			PyCreateFullScreenDevice,
			"Create a simple full screen device.\n"
			":param hwnd: A window handle\n"
			":type hwnd: int\n"
			":param width: window area width\n"
			":type width: Optional[int]\n"
			":param height: [0,widht]x[0,height] is the area within the window\n"
			"       that the device will render to. If omitted or either set to 0 the\n"
			"       device will render to the entire window area.\n"
			":type height: Optional[int]\n"
			":param presentInterval: presentation interval"
			":type presentInterval: Optional[int]\n"
			":rtype: None" )
		MAP_METHOD_AS_METHOD(
			"CreateWindowlessDevice",
			PyCreateWindowlessDevice,
			"Create a simple device with no swap chain.\n"
			":rtype: None" )
		MAP_METHOD_AS_METHOD(
			"SetOutputWindow",
			PySetOutputWindow,
			"Hand the device a new native window handle and rebuild presentation on it.\n"
			"For Android's surface loss: the process gets a NEW ANativeWindow after\n"
			"backgrounding, and the Vulkan AL recreates its surface when the handle changes.\n"
			"Elsewhere the handle never changes and this is a same-handle rebuild.\n"
			":param handle: the native window handle, as _carbonshell.native_handle() returns it\n"
			":type handle: int\n"
			":rtype: bool -- True on success; the device keeps its previous window on failure" )
		MAP_METHOD_AS_METHOD(
			"WaitForGpu",
			PyWaitForGpu,
			"Block until the GPU has finished the work submitted so far.\n"
			"For an app going to the background: iOS faults GPU work still running after the\n"
			"app is backgrounded, and the device's resources must outlive what the GPU reads.\n"
			"Metal waits on the last committed command buffer; Vulkan waits for the device to\n"
			"go idle; the desktop backends do nothing.\n"
			":rtype: (float, str) -- milliseconds waited, and 'completed', 'error', 'none'\n"
			"   (no device, or nothing submitted yet) or 'not implemented'" )
		MAP_METHOD_AND_WRAP(
			"SetBackBufferSize",
			SetBackBufferSize,
			"Rebuild presentation at a new back buffer size on the same window: releases the\n"
			"device resources, sets the present parameters' mode to the size, prepares them again\n"
			"(the sequence RefreshDeviceResources runs). For a resizable window: a Wayland surface\n"
			"dictates no size, so the swapchain follows the present parameters and only this call\n"
			"makes the back buffer follow the window; where the surface dictates the size (Win32,\n"
			"Android) it keeps width, height and size-derived resources in step.\n"
			"On success width, height and viewport are the new size. A size of 0 (a minimised\n"
			"window), no device, or a failed rebuild returns False and leaves the device at its\n"
			"previous size.\n"
			":param width: back buffer width in pixels, > 0\n"
			":type width: int\n"
			":param height: back buffer height in pixels, > 0\n"
			":type height: int\n"
			":rtype: bool -- True when the device presents at that size" )
#if BLUE_WITH_PYTHON
		MAP_METHOD_AND_WRAP(
			"Render",
			PyRender,
			"Renders the device." )

		MAP_METHOD_AS_METHOD(
			"RegisterResource",
			PyRegisterResource,
			"Register a Python device resource which will get"
			"\n 1. OnInvalidate() call when device is lost or destroyed"
			"\n 2. OnCreate( device ) call for device reset or newly created device"
			"\nNOTE: Only implement the methods you need. Neither of these methods are"
			"\nrequired. Normally only OnCreate is needed. Also note that there is"
			"\nno unregister call because the object will automatically unregister"
			"\nitself when it is destroyed in Python.\n"
			":param resource: resource object\n"
			":rtype: None" )
		MAP_METHOD_AS_METHOD(
			"GetPickRayFromViewport",
			PyGetPickRayFromViewport,
			"Get a ray for picking in world coordinates from screen space, using the given viewport\n"
			"and view/projection transforms.\n"
			":param x: mouse X position\n"
			":type x: int\n"
			":param y: mouse Y position\n"
			":type y: int\n"
			":param viewport: viewport\n"
			":type viewport: TriViewport\n"
			":param view: view transform\n"
			":type view: tuple[tuple[float]]\n"
			":param proj: projection transform\n"
			":type proj: tuple[tuple[float]]\n"
			":rtype: ((float, float, float), (float, float, float))" )
#endif

		MAP_METHOD_AND_WRAP(
			"DoesD3DDeviceExist",
			DeviceExists,
			"Returns true if TriDevice currently has a valid D3D Device." )
#if BLUE_WITH_PYTHON
		MAP_METHOD_AND_WRAP(
			"RefreshDeviceResources",
			RefreshDeviceResources,
			"Releases all D3D resources from memory and recreates them from source." )

		MAP_METHOD_AND_WRAP(
			"DestroyRenderContext",
			DestroyRenderContext,
			"Releases every device resource and destroys the main-thread render context.\n"
			"\n"
			"The teardown half of device creation, which the engine has always done for\n"
			"itself when a device is replaced (ChangeDevice) and never exposed. An app that\n"
			"ends deliberately needs it, because things the backend only does on the way out\n"
			"do not otherwise happen at all: the Vulkan backend persists its VkPipelineCache\n"
			"in the render context's destructor, so a run that just returns from main leaves\n"
			"no cache behind and every launch stays cold.\n"
			"\n"
			"Nothing survives this. Call it once, after the last frame, and touch neither the\n"
			"device nor anything it handed out afterwards." )
#endif

		MAP_METHOD_AND_WRAP( "GetRenderContext", GetRenderContext, "TODO DEBUG" )

		MAP_METHOD_AND_WRAP(
			"GetRenderingPlatformID",
			GetRenderingPlatformID,
			"Returns an ID identifying the current rendering backend." )

		MAP_METHOD_AND_WRAP(
			"SetRenderJobs",
			SetRenderJobs,
			"Set the Tr2RenderJobs objects on the device -- debug helper until we sort this out.\n"
			":param renderJobs: render jobs object" )

		MAP_METHOD_AND_WRAP(
			"SupportsRenderTargetFormat",
			SupportsRenderTargetFormat,
			"Returns True if the device support render targets with the given pixel format\n"
			":param format: render target pixel format" )

		MAP_METHOD_AND_WRAP(
			"IsVariableRefreshRateSupported",
			IsVariableRefreshRateSupported,
			"Returns True if the device support variable refresh rate (gsync, freesync)" )
		MAP_METHOD_AND_WRAP(
			"SetUpscaling",
			SetUpscaling,
			"Requests an upscaling technique with a setting and frame generation; the next render tick applies it and resets\n"
			"the device when the applied state changes (upscalingTechnique, upscalingSetting and frameGeneration read what\n"
			"is applied). With the setting upscalingRequestChecks on (the default): a technique supportedUpscalingTechniques\n"
			"does not list is refused and logged once the device exists, and the current upscaler keeps running; the setting\n"
			"and frame generation are sanitised for the technique; a request equal to the last one does nothing.\n"
			":param technique: the technique to use (type Tr2UpscalingAL::Technique)\n"
			":param setting: the setting to use (type Tr2UpscalingAL::Setting)\n"
			":param frameGeneration: framegeneration on/off (type bool)" )
		MAP_METHOD_AND_WRAP_OPTIONAL_ARGS(
			"CreateUpscalingContext",
			CreateUpscalingContext,
			1,
			"Creates an upscaling context for the display resolution, if there is upscaling enabled\n"
			":param displayWidth: the width of the display\n"
			":param displayHeight: the height of the display\n"
			":param pixelFormat: pixel format for the render target\n"
			":param depthFormat: pixel format for the depth buffer\n"
			":param existingContext: ID of the existing context to try to reuse for the new one. If it is not possible to\n"
			"  reuse the existing context it will be deleted before the new context is created\n" )
		MAP_METHOD_AND_WRAP(
			"DeleteUpscalingContext",
			DeleteUpscalingContext,
			"Deletes an upscaling context \n"
			":param upscalingContextID: the id of the context to delete\n" )

		MAP_METHOD_AND_WRAP(
			"UpdateAvailableUpscalingTechniques",
			UpdateAvailableUpscalingTechniques,
			"Updates the available upscaling techniques" )

#if BLUE_WITH_PYTHON
		MAP_METHOD_AS_METHOD(
			"GetUpscalingInfo",
			PyGetUpscalingInfo,
			"Gets the upscaling context info for an upscaling id\n"
			":param upscalingContextID: the id of the context" )
#endif

		MAP_METHOD_AND_WRAP(
			"GetRenderResolution",
			GetRenderResolution,
			"Gets the render resolution for the provided display resolution\n"
			":param displayWidth: the width of the display\n"
			":param displayHeight: the height of the display\n" )
		MAP_METHOD_AND_WRAP(
			"SupportsRaytracing",
			SupportsRaytracing,
			"Returns True if the device supports raytracing" )

	EXPOSURE_END()
}
