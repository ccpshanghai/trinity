// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include <cstdlib>

#if TRINITY_PLATFORM == TRINITY_VULKAN

#include "Tr2VideoAdapterInfoALVulkan.h"
#include "Tr2AdapterStructures.h"
#include "VkResult.h"
#include "ALLog.h"
#if defined( __ANDROID__ )
#include <android/log.h>
#endif
#include "UtilitiesVulkan.h"

// The Windows build enumerates adapters and display modes through DXGI and matches
// them to Vulkan physical devices by vendor/device id; everywhere else the Vulkan
// physical device list IS the adapter list, and "display modes" collapse to a single
// fallback entry because the surface dictates the extent (see GetSwapChainExtent).
#if defined(VK_USE_PLATFORM_WIN32_KHR)
#include <dxgi.h>
#endif
#if defined( __ANDROID__ )
#include "Tr2FramePacingAL.h"
#include <jni.h>
#endif

extern bool g_requestDeviceDebugLayer;

namespace
{
	static const char* s_requiredInstanceExtensions[] = {
		VK_KHR_SURFACE_EXTENSION_NAME,
#if defined(VK_USE_PLATFORM_WIN32_KHR)
		VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
#elif defined(VK_USE_PLATFORM_ANDROID_KHR)
		VK_KHR_ANDROID_SURFACE_EXTENSION_NAME,
#elif defined(VK_USE_PLATFORM_XCB_KHR)
		VK_KHR_XCB_SURFACE_EXTENSION_NAME,
#elif defined(VK_USE_PLATFORM_XLIB_KHR)
		VK_KHR_XLIB_SURFACE_EXTENSION_NAME,
#endif
		VK_EXT_DEBUG_REPORT_EXTENSION_NAME,
	};
	static const char* s_requiredDeviceExtensions[] = {
		VK_KHR_SWAPCHAIN_EXTENSION_NAME,
	};

	VkInstance s_instance = nullptr;

	template <size_t Size>
	const char* CheckExtensions( const std::vector<VkExtensionProperties>& available, const char* ( &required )[Size] )
	{
		for( auto name = std::begin( required ); name != std::end( required ); ++name )
		{
			bool found = false;
			for( auto ext = begin( available ); ext != end( available ); ++ext )
			{
				if( strcmp( *name, ext->extensionName ) == 0 )
				{
					found = true;
					break;
				}
			}
			if( !found )
			{
				return *name;
			}
		}
		return nullptr;
	}

	const char* s_validationLayers[] = {
		"VK_LAYER_KHRONOS_validation",
		"VK_LAYER_LUNARG_core_validation",
		"VK_LAYER_LUNARG_standard_validation",
		"VK_LAYER_LUNARG_parameter_validation",
	};

	void GetValidationLayers( std::vector<const char*>& validationLayers )
	{
		validationLayers.clear();

		if( !g_requestDeviceDebugLayer )
		{
			return;
		}

		uint32_t layerCount;
		vkEnumerateInstanceLayerProperties( &layerCount, nullptr );

		std::vector<VkLayerProperties> availableLayers( layerCount );
		vkEnumerateInstanceLayerProperties( &layerCount, availableLayers.data() );

		for( auto it = std::begin( s_validationLayers ); it != std::end( s_validationLayers ); ++it )
		{
			auto found = std::find_if( begin( availableLayers ), end( availableLayers ), [&]( const VkLayerProperties& prop ) { return strcmp( prop.layerName, *it ) == 0; } );
			if( found != end( availableLayers ) )
			{
				validationLayers.push_back( *it );
			}
		}
	}

	VKAPI_ATTR VkBool32 VKAPI_CALL ReportVulkanMessage(
		VkDebugReportFlagsEXT flags,
		VkDebugReportObjectTypeEXT objectType,
		uint64_t object,
		size_t location,
		int32_t messageCode,
		const char* pLayerPrefix,
		const char* pMessage,
		void* pUserData )
	{
#ifdef _WIN32
		OutputDebugString( pMessage );
		OutputDebugString( "\n" );
#elif defined( __ANDROID__ )
		// The full message stream, errors and warnings alike, under its own tag so a
		// device run can be graded by grepping logcat for TrinityALTest.vk -- the
		// CCP_AL_LOGERR below fires for errors only, through the generic channel tag.
		__android_log_print( ( flags & VK_DEBUG_REPORT_ERROR_BIT_EXT ) ? ANDROID_LOG_ERROR : ANDROID_LOG_WARN,
			"TrinityALTest.vk", "%s: %s", pLayerPrefix, pMessage );
#endif
		if( ( flags & VK_DEBUG_REPORT_ERROR_BIT_EXT ) != 0 )
		{
			CCP_AL_LOGERR( "Vulkan validation error: %s", pMessage );
		}
#if !defined( __ANDROID__ )
		// Warnings reach the log too, which on Android the line above does: a run is judged by
		// its log, and the debugger's output is not in it.
		else
		{
			CCP_AL_LOGWARN( "Vulkan validation warning: %s", pMessage );
		}
#endif
		return VK_FALSE;
	}

	ALResult PopulateDeviceInfo( std::vector<TrinityALImpl::VulkanDeviceInfo>& s_devices )
	{
		if( !s_instance )
		{
			std::vector<VkExtensionProperties> availableExtensions;
			FORWARD_HR( TrinityALImpl::QueryArray( &vkEnumerateInstanceExtensionProperties, nullptr, availableExtensions ) );

			if( auto failed = CheckExtensions( availableExtensions, s_requiredInstanceExtensions ) )
			{
				CCP_AL_LOGERR( "Vulkan required extension \"%s\" is not supported", failed );
				return E_FAIL;
			}

			// apiVersion is what the application declares it is written against, and it
			// governs which core version's behaviour and entry points are available.
			// vkEnumerateInstanceVersion is itself a 1.1 entry point, so on a 1.0 loader
			// vkGetInstanceProcAddr returns null for it -- which is exactly how 1.0 is
			// detected.
			//
			// Per-device version is a separate question: VkPhysicalDeviceProperties::
			// apiVersion can be lower than the instance's, so anything device-level has
			// to be gated on that instead.
			uint32_t instanceVersion = VK_API_VERSION_1_0;
			if( auto enumerateVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
					vkGetInstanceProcAddr( nullptr, "vkEnumerateInstanceVersion" ) ) )
			{
				if( enumerateVersion( &instanceVersion ) != VK_SUCCESS )
				{
					instanceVersion = VK_API_VERSION_1_0;
				}
			}
			// The backend requires Vulkan 1.3: dynamic rendering and synchronization2
			// are used everywhere, as core. (The shaders are SPIR-V 1.3 since
			// 2026-11-29 -- vulkan1.1 plus the demote extension -- so they no longer
			// set the floor themselves.) A loader older than 1.3 cannot run this
			// backend: fail here, loudly, instead of creating an instance that the
			// first render pass would invalidate.
			if( instanceVersion < VK_API_VERSION_1_3 )
			{
				CCP_AL_LOGERR( "Vulkan loader reports %u.%u; this backend requires 1.3",
					VK_VERSION_MAJOR( instanceVersion ), VK_VERSION_MINOR( instanceVersion ) );
				return E_FAIL;
			}
			const uint32_t desiredVersion = VK_API_VERSION_1_3;

			VkApplicationInfo applicationInfo = {
				VK_STRUCTURE_TYPE_APPLICATION_INFO,
				nullptr,
				nullptr,
				VK_MAKE_VERSION( 1, 0, 0 ),
				"Trinity",
				VK_MAKE_VERSION( 1, 0, 0 ),
				desiredVersion
			};

			std::vector<const char*> validationLayers;
			GetValidationLayers( validationLayers );

			// TRINITY_VULKAN_SYNCVAL=1 turns on the Khronos layer's synchronization validation
			// when the layer is on at all. Core validation says nothing about a missing barrier
			// between two render passes on one attachment -- that is a hazard, not an invalid
			// call -- and the Android debug.vulkan.khronos_validation.* properties did not
			// reach the layer this APK bundles, so the feature is asked for in the instance.
			// Costs an order of magnitude in frame time; never for a frame-rate number.
			std::vector<const char*> instanceExtensions( s_requiredInstanceExtensions, s_requiredInstanceExtensions + _countof( s_requiredInstanceExtensions ) );
			VkValidationFeatureEnableEXT syncValidation[] = { VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT };
			VkValidationFeaturesEXT validationFeatures = { VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT };
			validationFeatures.enabledValidationFeatureCount = 1;
			validationFeatures.pEnabledValidationFeatures = syncValidation;
			const char* syncval = getenv( "TRINITY_VULKAN_SYNCVAL" );
			const bool wantSyncValidation = syncval && syncval[0] == '1' && !validationLayers.empty();
			if( wantSyncValidation )
			{
				instanceExtensions.push_back( VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME );
			}
			CCP_AL_LOGERR( "syncval diag: want=%d layers=%zu exts=%zu", int( wantSyncValidation ),
				validationLayers.size(), instanceExtensions.size() );

			VkInstanceCreateInfo instanceCreateInfo = {
				VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
				wantSyncValidation ? &validationFeatures : nullptr,
				0,
				&applicationInfo,
				uint32_t( validationLayers.size() ),
				validationLayers.empty() ? nullptr : validationLayers.data(),
				uint32_t( instanceExtensions.size() ),
				instanceExtensions.data()
			};


			CR_RETURN_HR( Vk2Al( vkCreateInstance( &instanceCreateInfo, nullptr, &s_instance ) ) );

			if( g_requestDeviceDebugLayer )
			{
				PFN_vkCreateDebugReportCallbackEXT vkCreateDebugReportCallbackEXT =
					reinterpret_cast<PFN_vkCreateDebugReportCallbackEXT>( vkGetInstanceProcAddr( s_instance, "vkCreateDebugReportCallbackEXT" ) );

				VkDebugReportCallbackCreateInfoEXT callbackCreateInfo = {
					VK_STRUCTURE_TYPE_DEBUG_REPORT_CREATE_INFO_EXT,
					nullptr,
					VK_DEBUG_REPORT_ERROR_BIT_EXT | VK_DEBUG_REPORT_WARNING_BIT_EXT | VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT,
					&ReportVulkanMessage,
					nullptr
				};

				VkDebugReportCallbackEXT callback;
				Vk2Al( vkCreateDebugReportCallbackEXT( s_instance, &callbackCreateInfo, nullptr, &callback ) );
			}
		}

		std::vector<VkPhysicalDevice> physicalDevices;
		FORWARD_HR( TrinityALImpl::QueryArrayNotEmpty( &vkEnumeratePhysicalDevices, s_instance, physicalDevices ) );

		VkPhysicalDevice selected_physical_device = VK_NULL_HANDLE;
		uint32_t selected_queue_family_index = UINT32_MAX;
		for( uint32_t i = 0; i < uint32_t( physicalDevices.size() ); ++i )
		{
			TrinityALImpl::VulkanDeviceInfo info;
			info.device = physicalDevices[i];

			vkGetPhysicalDeviceProperties( physicalDevices[i], &info.properties );
			vkGetPhysicalDeviceFeatures( physicalDevices[i], &info.features );

			uint32_t version = VK_VERSION_MAJOR( info.properties.apiVersion );

			if( version < 1 || info.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU )
			{
				continue;
			}

			std::vector<VkQueueFamilyProperties> queue_family_properties;
			TrinityALImpl::QueryArrayNoFail( &vkGetPhysicalDeviceQueueFamilyProperties, physicalDevices[i], queue_family_properties );
			if( queue_family_properties.empty() )
			{
				continue;
			}

			bool foundGraphicsQueue = false;
			for( uint32_t j = 0; j < uint32_t( queue_family_properties.size() ); ++j )
			{
				if( ( queue_family_properties[j].queueCount > 0 ) && ( queue_family_properties[j].queueFlags & VK_QUEUE_GRAPHICS_BIT ) ) 
				{
					info.graphicsQueue = j;
					foundGraphicsQueue = true;
					break;
				}
			}
			if( !foundGraphicsQueue )
			{
				continue;
			}

			std::vector<VkExtensionProperties> availableExtensions;
			if( FAILED( TrinityALImpl::QueryArray( &vkEnumerateDeviceExtensionProperties, physicalDevices[i], nullptr, availableExtensions ) ) )
			{
				continue;
			}

			if( CheckExtensions( availableExtensions, s_requiredDeviceExtensions ) )
			{
				continue;
			}


			s_devices.push_back( info );
		}
		return S_OK;
	}
}



using namespace Tr2RenderContextEnum;

namespace
{

#if defined(VK_USE_PLATFORM_WIN32_KHR)

	//TODO does this survive a driver crash?

	CComPtr<IDXGIFactory1> s_factory;


	struct AdapterInfo
	{
		CComPtr<IDXGIAdapter1> m_adapter;
		CComPtr<IDXGIOutput> m_output;

		DXGI_OUTPUT_DESC m_outputDesc;
		DXGI_ADAPTER_DESC1 m_desc;

		std::map<DXGI_FORMAT, std::vector<DXGI_MODE_DESC>> m_displayModes;

		size_t m_deviceInfoIndex;
	};

#else

	bool s_adaptersInitialized = false;

	struct AdapterInfo
	{
		size_t m_deviceInfoIndex;
	};

#endif

	struct DeviceInfo
	{
		static const unsigned FORMAT_COUNT = 100;
		static const unsigned MAX_SAMPLE_COUNT = 8;

		TrinityALImpl::VulkanDeviceInfo vulkanDevice;

		uint32_t m_formatSupport[FORMAT_COUNT];
		uint8_t m_qualityLevels[FORMAT_COUNT][MAX_SAMPLE_COUNT];
	};

	std::vector<AdapterInfo> s_adapters;
	std::vector<DeviceInfo> s_deviceInfo;

#if defined(VK_USE_PLATFORM_WIN32_KHR)

	HRESULT GetFallbackMode( DXGI_MODE_DESC &desc )
	{
		DEVMODE devMode;
		memset( &devMode, 0, sizeof( devMode ) );
		devMode.dmSize = sizeof( devMode );
		if( !EnumDisplaySettings( 0, ENUM_CURRENT_SETTINGS, &devMode ) )
		{
			return E_FAIL;
		}

		desc.Width = devMode.dmPelsWidth;
		desc.Height = devMode.dmPelsHeight;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.RefreshRate.Numerator = 0;
		desc.RefreshRate.Denominator = 1;
		desc.ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED;
		desc.Scaling = DXGI_MODE_SCALING_UNSPECIFIED;
		return S_OK;
	}

	ALResult PopulateDisplayModes( AdapterInfo& output, DXGI_FORMAT backBufferFormat )
	{
		auto inserted = output.m_displayModes.insert( std::make_pair( backBufferFormat, std::vector<DXGI_MODE_DESC>() ) );
		auto& displayModes = inserted.first->second;
		if( !inserted.second )
		{
			return S_OK;
		}

		uint32_t count = 0;
		HRESULT hr = output.m_output->GetDisplayModeList(
			backBufferFormat,
			0,
			&count,
			nullptr );
		if( hr == E_FAIL && backBufferFormat == DXGI_FORMAT_B8G8R8A8_UNORM && output.m_deviceInfoIndex == 0 )
		{
			CCP_LOGWARN( "Failed to get available display modes. Consider updating video driver." );
			displayModes.resize( 1 );
			return GetFallbackMode( displayModes[0] );
		}
		if( hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE && backBufferFormat == DXGI_FORMAT_B8G8R8A8_UNORM )
		{
			CCP_LOGWARN( "Tr2VideoAdapterInfo: failed to enumerate display modes (running in remote desktop?)" );
			count = 1;
		}
		else if( FAILED( hr ) || ( count == 0 ) )
		{
			return hr;
		}

		CCP_ASSERT( count > 0 );

		displayModes.resize( count );
		hr = output.m_output->GetDisplayModeList( static_cast<DXGI_FORMAT>( backBufferFormat ),
			0,
			&count,
			&displayModes[0] );
		if( hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE && backBufferFormat == DXGI_FORMAT_B8G8R8A8_UNORM && !displayModes.empty() )
		{
			return GetFallbackMode( displayModes[0] );
		}
		else if( FAILED( hr ) )
		{
			return hr;
		}
		return S_OK;
	}

	ALResult InitializeDirect3D()
	{
		s_adapters.resize( 0 );
		s_deviceInfo.resize( 0 );

		s_factory = nullptr;

		std::vector<TrinityALImpl::VulkanDeviceInfo> vulkanDevices;
		FORWARD_HR( PopulateDeviceInfo( vulkanDevices ) );


		HANDLE heapsBefore[256];
		uint32_t countBefore = ::GetProcessHeaps( 256, heapsBefore );
		( countBefore );

		CR_RETURN_HR( CreateDXGIFactory1(
			__uuidof( IDXGIFactory1 ),
			(void**)( &s_factory ) ) );

		uint32_t dwFlags = 0;

		if( !s_factory )
		{
			return E_FAIL;
		}

		CComPtr<IDXGIAdapter1> adapterPtr;

		uint32_t adapterIndex = 0;
		while( SUCCEEDED( s_factory->EnumAdapters1( adapterIndex++, &adapterPtr ) ) )
		{

			DXGI_ADAPTER_DESC1 adapterDesc;
			CR_RETURN_HR( adapterPtr->GetDesc1( &adapterDesc ) );

			//static_assert( sizeof( adapterDesc.AdapterLuid ) == VK_UUID_SIZE, "fuck" );

			CCP_LOG( "Found video adapter \"%S\"", adapterDesc.Description );

			DeviceInfo deviceInfo;
			memset( deviceInfo.m_formatSupport, 0, sizeof( deviceInfo.m_formatSupport ) );
			memset( deviceInfo.m_qualityLevels, 0, sizeof( deviceInfo.m_qualityLevels ) );
			deviceInfo.vulkanDevice.device = nullptr;

			for( uint32_t i = 0; i < uint32_t( vulkanDevices.size() ); ++i )
			{
				auto& vulkanDevice = vulkanDevices[i].properties;
				if( vulkanDevice.vendorID == adapterDesc.VendorId && vulkanDevice.deviceID == adapterDesc.DeviceId )
				{
					deviceInfo.vulkanDevice = vulkanDevices[i];
					break;
				}
			}

			if( !deviceInfo.vulkanDevice.device )
			{
				continue;
			}

			CComPtr<IDXGIOutput> outputPtr;
			uint32_t outputIndex = 0;
			bool hasValidOutputs = false;
			while( SUCCEEDED( adapterPtr->EnumOutputs( outputIndex++, &outputPtr ) ) )
			{
				AdapterInfo adapter;
				adapter.m_adapter = adapterPtr;
				adapter.m_desc = adapterDesc;
				adapter.m_output = outputPtr;
				adapter.m_deviceInfoIndex = s_deviceInfo.size();

				CR_RETURN_HR( outputPtr->GetDesc( &adapter.m_outputDesc ) );

				CCP_LOG( "Found video adapter output \"%S\"", adapter.m_outputDesc.DeviceName );

				CR_RETURN_HR( PopulateDisplayModes( adapter, DXGI_FORMAT_B8G8R8A8_UNORM ) );
				if( !adapter.m_displayModes[DXGI_FORMAT_B8G8R8A8_UNORM].empty() )
				{
					hasValidOutputs = true;
					s_adapters.push_back( adapter );
				}
				outputPtr.Release();
			}
			if( hasValidOutputs )
			{
				s_deviceInfo.push_back( deviceInfo );
			}

			adapterPtr.Release();
		}

		return S_OK;
	}

#else

	// The name is kept so every CHECK_INIT site reads the same on both platforms.
	// One adapter per Vulkan physical device; PopulateDeviceInfo has already filtered
	// for a graphics queue and the required device extensions.
	ALResult InitializeDirect3D()
	{
		s_adapters.resize( 0 );
		s_deviceInfo.resize( 0 );
		s_adaptersInitialized = false;

		std::vector<TrinityALImpl::VulkanDeviceInfo> vulkanDevices;
		FORWARD_HR( PopulateDeviceInfo( vulkanDevices ) );

		for( uint32_t i = 0; i < uint32_t( vulkanDevices.size() ); ++i )
		{
			CCP_LOG( "Found Vulkan device \"%s\"", vulkanDevices[i].properties.deviceName );

			DeviceInfo deviceInfo;
			memset( deviceInfo.m_formatSupport, 0, sizeof( deviceInfo.m_formatSupport ) );
			memset( deviceInfo.m_qualityLevels, 0, sizeof( deviceInfo.m_qualityLevels ) );
			deviceInfo.vulkanDevice = vulkanDevices[i];

			AdapterInfo adapter;
			adapter.m_deviceInfoIndex = s_deviceInfo.size();

			s_deviceInfo.push_back( deviceInfo );
			s_adapters.push_back( adapter );
		}

		s_adaptersInitialized = true;
		return S_OK;
	}

#endif

}

#if defined(VK_USE_PLATFORM_WIN32_KHR)
#define ADAPTERS_INITIALIZED ( !!s_factory )
#else
#define ADAPTERS_INITIALIZED ( s_adaptersInitialized )
#endif

#define	CHECK_INIT	\
	if( !ADAPTERS_INITIALIZED )					\
	{											\
		CR_RETURN_HR( InitializeDirect3D() );	\
	}

#define CHECK_VALID_ADAPTER	\
	if( adapterIndex >= s_adapters.size() )		\
	{											\
		return E_INVALIDARG;					\
	}

#define	CHECK_INIT_BOOL	\
	if( !ADAPTERS_INITIALIZED && !SUCCEEDED( InitializeDirect3D() ) )	\
	{																	\
		return false;													\
	}

#define CHECK_VALID_ADAPTER_BOOL	\
	if( adapterIndex >= s_adapters.size() )		\
	{											\
		return false;							\
	}

ALResult Tr2VideoAdapterInfo::GetAdapterCount( uint32_t& count )
{
	CHECK_INIT;

	count = static_cast<uint32_t>( s_adapters.size() );
	return S_OK;
}

ALResult Tr2VideoAdapterInfo::GetAdapterInfo( unsigned adapterIndex,
	Tr2AdapterInfo& info )
{
	CHECK_INIT;
	CHECK_VALID_ADAPTER;

#if defined(VK_USE_PLATFORM_WIN32_KHR)
	auto & desc = s_adapters[adapterIndex].m_desc;
	auto & outp = s_adapters[adapterIndex].m_outputDesc;

	info.driver = "";
	info.description = desc.Description;
	info.deviceName = CW2A( outp.DeviceName );
	info.driverVersion = 0;
	info.vendorID = desc.VendorId;
	info.deviceID = desc.DeviceId;
	info.subSystemID = desc.SubSysId;
	info.revision = desc.Revision;
	memset( &info.deviceIdentifier, 0, sizeof( info.deviceIdentifier ) );
#else
	// Everything DXGI reported on Windows that Vulkan also knows; what it does not
	// know (subsystem, revision) is zero rather than invented.
	auto & properties = s_deviceInfo[s_adapters[adapterIndex].m_deviceInfoIndex].vulkanDevice.properties;

	info.driver = "";
	info.description.assign( properties.deviceName, properties.deviceName + strlen( properties.deviceName ) );
	info.deviceName = properties.deviceName;
	info.driverVersion = properties.driverVersion;
	info.vendorID = properties.vendorID;
	info.deviceID = properties.deviceID;
	info.subSystemID = 0;
	info.revision = 0;
	memset( &info.deviceIdentifier, 0, sizeof( info.deviceIdentifier ) );
#endif

	return S_OK;
}

ALResult Tr2VideoAdapterInfo::GetAdapterMonitor( unsigned adapterIndex,
	void*& monitor )
{
	CHECK_INIT;
	CHECK_VALID_ADAPTER;

#if defined(VK_USE_PLATFORM_WIN32_KHR)
	monitor = s_adapters[adapterIndex].m_outputDesc.Monitor;
#else
	// There is no monitor handle to give. Null with S_OK rather than a failure: the
	// callers that want one treat it as an opaque identity, and every adapter here
	// shares the one display.
	monitor = nullptr;
#endif
	return S_OK;
}

#if defined( __ANDROID__ )
namespace
{
	// The screen as the Activity has it now: in its current orientation and at the resolution the user
	// chose. Leaves `mode` alone when the app gave no Activity (Tr2FramePacingAL.h). Any thread.
	void ReadAndroidScreen( Tr2DisplayModeInfo& mode )
	{
		JavaVM* vm = reinterpret_cast<JavaVM*>( Tr2FramePacingAL::g_androidJavaVM );
		jobject activity = reinterpret_cast<jobject>( Tr2FramePacingAL::g_androidActivity );
		if( !vm || !activity )
		{
			return;
		}
		JNIEnv* env = nullptr;
		const bool attached = vm->GetEnv( reinterpret_cast<void**>( &env ), JNI_VERSION_1_6 ) == JNI_EDETACHED;
		if( attached && vm->AttachCurrentThread( &env, nullptr ) != JNI_OK )
		{
			return;
		}
		if( env && env->PushLocalFrame( 16 ) == 0 )
		{
			auto call = [env]( jobject object, const char* name, const char* signature ) -> jobject {
				jmethodID method = object && !env->ExceptionCheck() ? env->GetMethodID( env->GetObjectClass( object ), name, signature ) : nullptr;
				return method ? env->CallObjectMethod( object, method ) : nullptr;
			};
			jobject windows = call( activity, "getWindowManager", "()Landroid/view/WindowManager;" );
			jobject metrics = call( windows, "getMaximumWindowMetrics", "()Landroid/view/WindowMetrics;" );
			jobject bounds = call( metrics, "getBounds", "()Landroid/graphics/Rect;" );
			jobject display = call( activity, "getDisplay", "()Landroid/view/Display;" );
			if( bounds && display && !env->ExceptionCheck() )
			{
				jclass rect = env->GetObjectClass( bounds );
				const jint width = env->CallIntMethod( bounds, env->GetMethodID( rect, "width", "()I" ) );
				const jint height = env->CallIntMethod( bounds, env->GetMethodID( rect, "height", "()I" ) );
				const jfloat rate = env->CallFloatMethod( display, env->GetMethodID( env->GetObjectClass( display ), "getRefreshRate", "()F" ) );
				if( !env->ExceptionCheck() && width > 0 && height > 0 )
				{
					mode.width = uint32_t( width );
					mode.height = uint32_t( height );
					if( rate > 0.0f )
					{
						mode.refreshRateNumerator = uint32_t( rate + 0.5f );
						mode.refreshRateDenominator = 1;
					}
				}
			}
			if( env->ExceptionCheck() )
			{
				env->ExceptionClear();
			}
			env->PopLocalFrame( nullptr );
		}
		if( attached )
		{
			vm->DetachCurrentThread();
		}
	}
}
#endif

ALResult Tr2VideoAdapterInfo::GetAdapterDisplayMode( unsigned adapterIndex,
	Tr2DisplayModeInfo& mode )
{
	CHECK_INIT;
	CHECK_VALID_ADAPTER;

#if defined(VK_USE_PLATFORM_WIN32_KHR)
	auto & mm = s_adapters[adapterIndex].m_displayModes[DXGI_FORMAT_B8G8R8A8_UNORM][0];
	mode.format = static_cast<PixelFormat>( mm.Format );
	mode.refreshRateDenominator = mm.RefreshRate.Denominator;
	mode.refreshRateNumerator = mm.RefreshRate.Numerator;
	mode.scaling = static_cast<DisplayScaling>( mm.Scaling );
	mode.scanlineOrdering = static_cast<ScanlineOrdering>( mm.ScanlineOrdering );
#if 0
	// the above is probably the same for everything, but the dimensions are just whatever happens
	// to be in slot [0], so that's a guess.  TODO: format?
	mode.height = mm.Height;
	mode.width = mm.Width;
#else
	DEVMODE devMode;
	memset( &devMode, 0, sizeof( devMode ) );
	devMode.dmSize = sizeof( devMode );
	if( !EnumDisplaySettings( 0, ENUM_CURRENT_SETTINGS, &devMode ) )
	{
		return E_FAIL;
	}
	mode.width = devMode.dmPelsWidth;
	mode.height = devMode.dmPelsHeight;
#endif
#else
	// The format fallback matches what GetSwapChainFormat prefers. The width and height are the
	// screen's on Android, as UIScreen's are on iOS, and zero where nothing can be asked: the
	// surface dictates the swapchain's extent (GetSwapChainExtent), and a made-up 1080p here would
	// only masquerade as information.
	mode.format = PIXEL_FORMAT_B8G8R8A8_UNORM;
	mode.refreshRateNumerator = 60;
	mode.refreshRateDenominator = 1;
	mode.scaling = static_cast<DisplayScaling>( 0 );
	mode.scanlineOrdering = static_cast<ScanlineOrdering>( 0 );
	mode.width = 0;
	mode.height = 0;
#if defined( __ANDROID__ )
	ReadAndroidScreen( mode );
#endif
#endif

	return S_OK;
}

ALResult Tr2VideoAdapterInfo::GetAdapterModeCount( unsigned adapterIndex,
	Tr2RenderContextEnum::PixelFormat backBufferFormat,
	unsigned& count )
{
	CHECK_INIT;
	CHECK_VALID_ADAPTER;

	count = 0;

#if defined(VK_USE_PLATFORM_WIN32_KHR)
	auto & output = s_adapters[adapterIndex];
	CR_RETURN_HR( PopulateDisplayModes( output, static_cast<DXGI_FORMAT>( backBufferFormat ) ) );

	count = unsigned( output.m_displayModes[static_cast<DXGI_FORMAT>( backBufferFormat )].size() );
#else
	// One: the fallback mode GetAdapterDisplayMode returns.
	( backBufferFormat );
	count = 1;
#endif
	return S_OK;
}

ALResult Tr2VideoAdapterInfo::GetAdapterMode( unsigned adapterIndex,
	Tr2RenderContextEnum::PixelFormat backBufferFormat,
	unsigned modeIndex,
	Tr2DisplayModeInfo& mode )
{
	CHECK_INIT;
	CHECK_VALID_ADAPTER;

#if defined(VK_USE_PLATFORM_WIN32_KHR)
	auto & output = s_adapters[adapterIndex];
	CR_RETURN_HR( PopulateDisplayModes( output, static_cast<DXGI_FORMAT>( backBufferFormat ) ) );
	auto& displayModes = output.m_displayModes[static_cast<DXGI_FORMAT>( backBufferFormat )];

	if( modeIndex >= displayModes.size() )
	{
		return E_INVALIDARG;
	}

	auto & mm = displayModes[modeIndex];

	mode.format = static_cast<PixelFormat>( mm.Format );
	mode.height = mm.Height;
	mode.refreshRateDenominator = mm.RefreshRate.Denominator;
	mode.refreshRateNumerator = mm.RefreshRate.Numerator;
	mode.scaling = static_cast<DisplayScaling>( mm.Scaling );
	mode.scanlineOrdering = static_cast<ScanlineOrdering>( mm.ScanlineOrdering );
	mode.width = mm.Width;
#else
	( backBufferFormat );
	if( modeIndex >= 1 )
	{
		return E_INVALIDARG;
	}
	FORWARD_HR( GetAdapterDisplayMode( adapterIndex, mode ) );
#endif
	return S_OK;
}

ALResult Tr2VideoAdapterInfo::GetAdapterMaxTextureWidth( unsigned adapterIndex,
	unsigned& maxWidth )
{
	CHECK_INIT;
	CHECK_VALID_ADAPTER;

	// Asked of the device. The 4096 that used to be here is only what Vulkan guarantees, and it
	// made the cascaded shadow map a quarter of its size in each direction.
	maxWidth = s_deviceInfo[s_adapters[adapterIndex].m_deviceInfoIndex].vulkanDevice.properties.limits.maxImageDimension2D;
	return S_OK;
}

bool Tr2VideoAdapterInfo::SupportsBackBufferFormat( unsigned adapterIndex,
	Tr2RenderContextEnum::PixelFormat backBufferFormat )
{
	CHECK_INIT_BOOL;
	CHECK_VALID_ADAPTER_BOOL;

	if( backBufferFormat >= (unsigned)DeviceInfo::FORMAT_COUNT )
	{
		return false;
	}

	uint32_t flags = s_deviceInfo[s_adapters[adapterIndex].m_deviceInfoIndex].m_formatSupport[backBufferFormat];

	// or should it be D3D11_FORMAT_SUPPORT_DISPLAY?
	//if( ( flags & D3D11_FORMAT_SUPPORT_RENDER_TARGET ) == 0 )
	//{
	//	return false;
	//}

	return true;
}

bool Tr2VideoAdapterInfo::SupportsRenderTargetFormat( unsigned adapterIndex, Tr2RenderContextEnum::PixelFormat format )
{
	CHECK_INIT_BOOL;
	CHECK_VALID_ADAPTER_BOOL;

	if( format >= (unsigned)DeviceInfo::FORMAT_COUNT )
	{
		return false;
	}

	uint32_t flags = s_deviceInfo[s_adapters[adapterIndex].m_deviceInfoIndex].m_formatSupport[format];

	//if( ( flags & D3D11_FORMAT_SUPPORT_RENDER_TARGET ) == 0 )
	//{
	//	return false;
	//}

	//if( withAutoGenMipmap && ( ( flags & D3D11_FORMAT_SUPPORT_MIP_AUTOGEN ) == 0 ) )
	//{
	//	return false;
	//}

	return true;
}

unsigned log2( unsigned int x )
{
	unsigned ans = 0;
	while( x >>= 1 )
	{
		ans++;
	}
	return ans;
}

ALResult Tr2VideoAdapterInfo::GetAdapterMsaaSupport( unsigned adapterIndex,
	Tr2RenderContextEnum::PixelFormat format,
	unsigned msaaType,
	unsigned& msaaQuality )
{
	CHECK_INIT;
	CHECK_VALID_ADAPTER;

	if( msaaType <= 1 )
	{
		msaaQuality = 0;
		return S_OK;
	}

	if( format >= (unsigned)DeviceInfo::FORMAT_COUNT || msaaType >= (unsigned)DeviceInfo::MAX_SAMPLE_COUNT )
	{
		return E_INVALIDARG;
	}

	msaaQuality = s_deviceInfo[s_adapters[adapterIndex].m_deviceInfoIndex].m_qualityLevels[format][msaaType - 2];
	return S_OK;
}

ALResult Tr2VideoAdapterInfo::RefreshData()
{
	return InitializeDirect3D();
}

bool Tr2VideoAdapterInfo::AreAdaptersDifferent( unsigned adapter1,
	unsigned adapter2 )
{
	if( adapter1 == adapter2 )
	{
		return false;
	}
	if( adapter1 >= s_adapters.size() || adapter2 >= s_adapters.size() )
	{
		return true;
	}

#if defined(VK_USE_PLATFORM_WIN32_KHR)
	return s_adapters[adapter1].m_adapter != s_adapters[adapter2].m_adapter;
#else
	return s_deviceInfo[s_adapters[adapter1].m_deviceInfoIndex].vulkanDevice.device
		!= s_deviceInfo[s_adapters[adapter2].m_deviceInfoIndex].vulkanDevice.device;
#endif
}

namespace TrinityALImpl
{

	ALResult GetVulkanInstance( VkInstance& instance )
	{
		CHECK_INIT;
		instance = s_instance;
		return S_OK;
	}

	ALResult GetPhysicalDevice( unsigned adapterIndex, VulkanDeviceInfo& device )
	{
		CHECK_INIT;
		CHECK_VALID_ADAPTER;
		device = s_deviceInfo[s_adapters[adapterIndex].m_deviceInfoIndex].vulkanDevice;
		return S_OK;
	}
}

#endif