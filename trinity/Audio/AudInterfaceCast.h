// Copyright © 2026 CCP ehf.

#pragma once

// `object` as another interface of the audio library's object; nullptr when it has none. No reference is
// added. The audio library creates the object, and an interface without a key function has a typeinfo of
// its own in every library. Android's libc++abi compares those by address, so dynamic_cast finds nothing
// there: the object's interface map (QueryInterface) then answers.
template<typename Interface, typename Object>
Interface* AudInterfaceCast( Object* object )
{
	if( auto cast = dynamic_cast<Interface*>( object ) )
	{
		return cast;
	}
	BluePtr<Interface> queried;
	if( object )
	{
		queried = BlueCastPtr( object );
	}
	return queried.p;
}
