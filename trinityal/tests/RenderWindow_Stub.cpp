// Copyright © 2023 CCP ehf.

#include "StdAfx.h"
// Also the window of the desktop Linux Vulkan test build, which is built but not run: it has no
// Wayland surface of its own to hand the device.
#if !defined( _WIN32 ) && !defined( TRINITY_AL_MOBILE ) && ( ( TRINITY_PLATFORM == TRINITY_STUB ) || ( defined( __linux__ ) && !defined( __ANDROID__ ) ) )
#include "RenderWindow.h"
#include "WithWindowFixture.h"

RenderWindow::RenderWindow( uint32_t width, uint32_t height )
{
	// A C-style cast: Tr2WindowHandle is a pointer on some hosts and uintptr_t on others.
	m_handle = (Tr2WindowHandle)uintptr_t( ( width & 0xffff ) | ( ( height & 0xffff ) << 16 ) );
}

RenderWindow::~RenderWindow()
{
}

uint32_t RenderWindow::GetClientWidth() const
{
	return (uintptr_t)m_handle & 0xffff;
}

uint32_t RenderWindow::GetClientHeight() const
{
	return ( (uintptr_t)m_handle >> 16 ) & 0xffff;
}

bool RenderWindow::Resize( uint32_t width, uint32_t height )
{
	return false;
}

#endif
