// Where does the game's main thread spend its time? Samples its call stack about 1000 times a second.
// Build and use: see tools/profile/profile.py
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

static HANDLE process;
static std::map<DWORD64, std::string> names;

static std::string Name( DWORD64 pc )
{
	auto it = names.find( pc );
	if( it != names.end() ) return it->second;
	char buffer[sizeof( SYMBOL_INFO ) + 512] = {};
	SYMBOL_INFO *s = (SYMBOL_INFO *)buffer;
	s->SizeOfStruct = sizeof( SYMBOL_INFO );
	s->MaxNameLen = 500;
	IMAGEHLP_MODULE64 m = { sizeof( m ) };
	DWORD64 off = 0;
	std::string r = SymGetModuleInfo64( process, pc, &m ) ? m.ModuleName : "?";
	r += "!";
	// without a .pdb only exports are known, and the nearest one says nothing
	if( SymFromAddr( process, pc, &off, s ) && ( m.SymType == SymPdb || off < 0x400 ))
		r += s->Name;
	else
		r += "?";
	return names[pc] = r;
}

int main( int argc, char **argv )
{
	if( argc < 5 ) return printf( "sampler <pid> <seconds> <symbol path> <output>\n" ), 1;
	const DWORD pid = atoi( argv[1] );
	process = OpenProcess( PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid );
	if( !process ) return printf( "no such process\n" ), 1;
	SymSetOptions( SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS );
	SymInitialize( process, argv[3], TRUE );

	// the main thread is the oldest one
	DWORD tid = 0;
	ULONGLONG oldest = ~0ull;
	HANDLE snap = CreateToolhelp32Snapshot( TH32CS_SNAPTHREAD, 0 );
	THREADENTRY32 te = { sizeof( te ) };
	for( BOOL ok = Thread32First( snap, &te ); ok; ok = Thread32Next( snap, &te ))
	{
		if( te.th32OwnerProcessID != pid ) continue;
		HANDLE h = OpenThread( THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID );
		FILETIME c, e, k, u;
		if( h && GetThreadTimes( h, &c, &e, &k, &u ))
		{
			ULONGLONG t = ( (ULONGLONG)c.dwHighDateTime << 32 ) | c.dwLowDateTime;
			if( t < oldest ) oldest = t, tid = te.th32ThreadID;
		}
		if( h ) CloseHandle( h );
	}
	HANDLE thread = OpenThread( THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid );
	if( !thread ) return printf( "no main thread\n" ), 1;

	std::vector<std::vector<DWORD64>> stacks;
	timeBeginPeriod( 1 );
	const ULONGLONG end = GetTickCount64() + (ULONGLONG)( atof( argv[2] ) * 1000 );
	while( GetTickCount64() < end )
	{
		alignas( 16 ) CONTEXT c = {};
		c.ContextFlags = CONTEXT_FULL;
		if( SuspendThread( thread ) == (DWORD)-1 ) break;
		std::vector<DWORD64> stack;
		if( GetThreadContext( thread, &c ))
		{
			STACKFRAME64 f = {};
			f.AddrPC.Offset = c.Rip; f.AddrFrame.Offset = c.Rbp; f.AddrStack.Offset = c.Rsp;
			f.AddrPC.Mode = f.AddrFrame.Mode = f.AddrStack.Mode = AddrModeFlat;
			for( int i = 0; i < 48 && StackWalk64( IMAGE_FILE_MACHINE_AMD64, process, thread, &f, &c, NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL ) && f.AddrPC.Offset; i++ )
				stack.push_back( f.AddrPC.Offset );
		}
		ResumeThread( thread );
		if( !stack.empty() ) stacks.push_back( stack );
		Sleep( 1 );
	}

	std::map<std::string, int> self, all, modules, paths;
	for( auto &s : stacks )
	{
		std::set<std::string> seen;
		for( size_t i = 0; i < s.size(); i++ )
		{
			// a return address belongs to the call before it
			const std::string n = Name( s[i] - ( i ? 1 : 0 ));
			if( !i ) self[n]++, modules[n.substr( 0, n.find( '!' ))]++;
			if( seen.insert( n ).second ) all[n]++;
		}
	}
	FILE *o = fopen( argv[4], "w" );
	if( !o ) return 1;
	auto print = [&]( const char *title, std::map<std::string, int> &m, size_t most )
	{
		std::vector<std::pair<int, std::string>> v;
		for( auto &p : m ) v.push_back( { p.second, p.first } );
		std::sort( v.rbegin(), v.rend() );
		fprintf( o, "== %s, %zu samples\n", title, stacks.size() );
		for( size_t i = 0; i < v.size() && i < most; i++ )
			fprintf( o, "%6.2f%%  %s\n", 100.0 * v[i].first / stacks.size(), v[i].second.c_str() );
	};
	print( "module", modules, 20 );
	print( "with everything it calls", all, 90 );
	print( "itself", self, 60 );
	// PROFILE_UNDER=name,name: what else is on the stack while that function works
	const char *under = getenv( "PROFILE_UNDER" );
	for( std::string rest = under ? under : ""; !rest.empty(); )
	{
		const size_t comma = rest.find( ',' );
		const std::string want = rest.substr( 0, comma );
		rest = comma == std::string::npos ? "" : rest.substr( comma + 1 );
		std::map<std::string, int> with;
		for( auto &s : stacks )
		{
			std::set<std::string> seen;
			bool there = false;
			for( size_t i = 0; i < s.size(); i++ )
			{
				const std::string n = Name( s[i] - ( i ? 1 : 0 ));
				seen.insert( n );
				there |= n.find( want ) != std::string::npos;
			}
			if( there ) for( auto &n : seen ) with[n]++;
		}
		print( want.c_str(), with, 70 );
	}
	fclose( o );
	return 0;
}
