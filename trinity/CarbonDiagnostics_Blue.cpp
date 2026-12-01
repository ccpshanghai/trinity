// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "CarbonDiagnosticsAL.h"

#if CARBON_DIAGNOSTICS && BLUE_WITH_PYTHON
namespace
{
// trinity.DiagSnapshot(clear=True) -> {'now': float, 'counts': {kind: int}, 'events': [(kind,
// start, end), ...]}: pipeline creations and the times frames reached the screen
// (trinityal/include/CarbonDiagnosticsAL.h). With clear, they are emptied after they are read.
PyObject* PyDiagSnapshot( PyObject* self, PyObject* args )
{
	int clear = 1;
	if( !PyArg_ParseTuple( args, "|p", &clear ) )
	{
		return nullptr;
	}
	CarbonDiagnosticsAL::Store& store = CarbonDiagnosticsAL::GetStore();
	std::map<std::string, int64_t> counts;
	std::vector<CarbonDiagnosticsAL::EventRecord> events;
	{
		std::lock_guard<std::mutex> hold( store.lock );
		counts = store.counts;
		events = store.events;
		if( clear )
		{
			store.counts.clear();
			store.events.clear();
		}
	}
	PyObject* result = PyDict_New();
	PyObject* now = PyFloat_FromDouble( CarbonDiagnosticsAL::Now() );
	PyDict_SetItemString( result, "now", now );
	Py_DECREF( now );
	PyObject* pyCounts = PyDict_New();
	for( const auto& c : counts )
	{
		PyObject* v = PyLong_FromLongLong( c.second );
		PyDict_SetItemString( pyCounts, c.first.c_str(), v );
		Py_DECREF( v );
	}
	PyDict_SetItemString( result, "counts", pyCounts );
	Py_DECREF( pyCounts );
	PyObject* pyEvents = PyList_New( (Py_ssize_t)events.size() );
	for( size_t i = 0; i < events.size(); ++i )
	{
		PyList_SET_ITEM( pyEvents, (Py_ssize_t)i,
						 Py_BuildValue( "(sdd)", events[i].kind.c_str(), events[i].start, events[i].end ) );
	}
	PyDict_SetItemString( result, "events", pyEvents );
	Py_DECREF( pyEvents );
	return result;
}
}

MAP_FUNCTION(
	"DiagSnapshot",
	PyDiagSnapshot,
	"Diagnostics build only (CARBON_DIAGNOSTICS): pipeline creations and the times frames reached\n"
	"the screen since the last snapshot, and the clock they use. Clears them unless clear=False.\n"
	":rtype: dict" );
#endif
