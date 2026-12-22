#include "hud_v6_toast_logic.h"

#include <cassert>
#include <cstring>
#include <string>
#include <vector>

namespace
{
int MeasureCharacters( const char *text )
{
	return static_cast<int>( std::strlen( text ) );
}

std::vector<std::string> ActiveTexts( const HudV6ToastQueue& queue )
{
	std::vector<std::string> result;
	for( int i = 0; i < queue.ActiveCount(); ++i )
		result.push_back( queue.ActiveAt( i ).text );
	return result;
}
}

int main()
{
	const std::vector<std::string> wrapped =
		HudV6ToastWrap( "ONE TWO THREE", 7, MeasureCharacters );
	assert( wrapped.size() == 2 );
	assert( wrapped[0] == "ONE TWO" );
	assert( wrapped[1] == "THREE" );

	const std::vector<std::string> multiline =
		HudV6ToastWrap( "FIRST LINE\nSECOND", 64, MeasureCharacters );
	assert( multiline.size() == 2 );
	assert( multiline[0] == "FIRST LINE" );
	assert( multiline[1] == "SECOND" );

	const std::vector<std::string> hardWrapped =
		HudV6ToastWrap( "ABCDEFGHI", 4, MeasureCharacters );
	assert(( hardWrapped == std::vector<std::string>{ "ABCD", "EFGH", "I" } ));

	HudV6ToastQueue ordered;
	ordered.Add( "> COMMAND ONE", 2.0f, 12 );
	ordered.Add( "+ PICKUP ONE", 2.0f, 12, HUD_V6_TOAST_ICON_GUIDE );
	ordered.Add( "> COMMAND TWO", 2.0f, 12 );
	ordered.Add( "+ PICKUP TWO", 2.0f, 12 );
	const std::vector<int> order = ordered.BuildDrawOrder();
	assert( order.size() == 4 );
	assert( ordered.ActiveAt( order[0] ).text == "+ PICKUP ONE" );
	assert( ordered.ActiveAt( order[1] ).text == "+ PICKUP TWO" );
	assert( ordered.ActiveAt( order[2] ).text == "> COMMAND ONE" );
	assert( ordered.ActiveAt( order[3] ).text == "> COMMAND TWO" );
	for( int i = 0; i < ordered.ActiveCount(); ++i )
		assert( ordered.ActiveAt( i ).activationTime == 2.0f );
	assert( ordered.ActiveAt( 1 ).icon == HUD_V6_TOAST_ICON_GUIDE );
	assert( ordered.ActiveAt( 3 ).icon == HUD_V6_TOAST_ICON_ITEM );

	HudV6ToastQueue overflow;
	for( int i = 0; i < 13; ++i )
	{
		const std::string text = "+ ROW " + std::to_string( i + 1 );
		overflow.Add( text.c_str(), 10.0f, 12 );
	}
	assert( overflow.ActiveCount() == 12 );
	assert( overflow.PendingCount() == 1 );
	overflow.Update( 17.999f, 8.0f, 12 );
	assert( overflow.ActiveCount() == 12 );
	assert( overflow.PendingCount() == 1 );
	overflow.Update( 18.0f, 8.0f, 12 );
	assert( overflow.ActiveCount() == 1 );
	assert( overflow.PendingCount() == 0 );
	assert( overflow.ActiveAt( 0 ).text == "+ ROW 13" );
	assert( overflow.ActiveAt( 0 ).activationTime == 18.0f );
	overflow.Update( 25.999f, 8.0f, 12 );
	assert( overflow.ActiveCount() == 1 );
	overflow.Update( 26.0f, 8.0f, 12 );
	assert( overflow.ActiveCount() == 0 );

	HudV6ToastQueue configurableCapacity;
	for( int i = 0; i < 13; ++i )
	{
		const std::string text = "ROW " + std::to_string( i + 1 );
		configurableCapacity.Add( text.c_str(), 3.0f, 13 );
	}
	assert( configurableCapacity.ActiveCount() == 13 );
	assert( configurableCapacity.PendingCount() == 0 );

	HudV6ToastQueue clampedCapacity;
	for( int i = 0; i < HudV6ToastQueue::MAX_ACTIVE + 1; ++i )
		clampedCapacity.Add( "ROW", 4.0f, HudV6ToastQueue::MAX_ACTIVE + 10 );
	assert( clampedCapacity.ActiveCount() == HudV6ToastQueue::MAX_ACTIVE );
	assert( clampedCapacity.PendingCount() == 1 );

	HudV6ToastQueue draining;
	for( int i = 0; i < 5; ++i )
	{
		const std::string text = "ROW " + std::to_string( i + 1 );
		draining.Add( text.c_str(), 0.0f, 2 );
	}
	assert(( ActiveTexts( draining ) == std::vector<std::string>{ "ROW 1", "ROW 2" } ));
	assert( draining.PendingCount() == 3 );
	draining.Update( 8.0f, 8.0f, 2 );
	assert(( ActiveTexts( draining ) == std::vector<std::string>{ "ROW 3", "ROW 4" } ));
	assert( draining.PendingCount() == 1 );
	assert( draining.ActiveAt( 0 ).activationTime == 8.0f );
	assert( draining.ActiveAt( 1 ).activationTime == 8.0f );
	draining.Update( 16.0f, 8.0f, 2 );
	assert(( ActiveTexts( draining ) == std::vector<std::string>{ "ROW 5" } ));
	assert( draining.ActiveAt( 0 ).activationTime == 16.0f );

	HudV6ToastQueue rebalanced;
	rebalanced.Add( "ONE", 0.0f, 3 );
	rebalanced.Add( "TWO", 0.0f, 3 );
	rebalanced.Add( "THREE", 0.0f, 3 );
	rebalanced.Update( 1.0f, 8.0f, 1 );
	assert(( ActiveTexts( rebalanced ) == std::vector<std::string>{ "ONE" } ));
	assert( rebalanced.PendingCount() == 2 );
	rebalanced.Update( 8.0f, 8.0f, 1 );
	assert(( ActiveTexts( rebalanced ) == std::vector<std::string>{ "TWO" } ));

	return 0;
}
