#include "hud_v6_toast_logic.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace
{
std::string Trimmed( const std::string& text )
{
	std::string::size_type begin = 0;
	while( begin < text.size() && std::isspace( static_cast<unsigned char>( text[begin] ) ) )
		begin++;

	std::string::size_type end = text.size();
	while( end > begin && std::isspace( static_cast<unsigned char>( text[end - 1] ) ) )
		end--;
	return text.substr( begin, end - begin );
}
}

int HudV6ToastQueue::ClampVisibleLimit( int visibleLimit )
{
	return std::max( 1, std::min( visibleLimit, MAX_ACTIVE ) );
}

void HudV6ToastQueue::Reset()
{
	for( int i = 0; i < MAX_ACTIVE; ++i )
		m_Active[i] = HudV6ToastLine{};
	m_Pending.clear();
	m_ActiveCount = 0;
}

void HudV6ToastQueue::Add( const char *text, float activationTime, int visibleLimit,
	HudV6ToastIcon icon )
{
	if( !text || !text[0] )
		return;

	HudV6ToastLine line;
	line.text = text;
	line.icon = icon;
	visibleLimit = ClampVisibleLimit( visibleLimit );
	if( m_ActiveCount < visibleLimit && m_Pending.empty() )
	{
		line.activationTime = activationTime;
		m_Active[m_ActiveCount++] = std::move( line );
	}
	else
	{
		// Pending rows begin both typing and aging only when admitted.
		m_Pending.push_back( std::move( line ) );
	}
}

void HudV6ToastQueue::Rebalance( int visibleLimit )
{
	visibleLimit = ClampVisibleLimit( visibleLimit );
	while( m_ActiveCount > visibleLimit )
	{
		HudV6ToastLine line = std::move( m_Active[--m_ActiveCount] );
		line.activationTime = 0.0f;
		m_Pending.push_front( std::move( line ) );
	}
}

void HudV6ToastQueue::Expire( float time, float lifetime )
{
	for( int i = 0; i < m_ActiveCount; )
	{
		if( time < m_Active[i].activationTime + lifetime )
		{
			i++;
			continue;
		}

		for( int j = i + 1; j < m_ActiveCount; ++j )
			m_Active[j - 1] = std::move( m_Active[j] );
		m_Active[--m_ActiveCount] = HudV6ToastLine{};
	}
}

void HudV6ToastQueue::Admit( float time, int visibleLimit )
{
	visibleLimit = ClampVisibleLimit( visibleLimit );
	while( m_ActiveCount < visibleLimit && !m_Pending.empty() )
	{
		HudV6ToastLine line = std::move( m_Pending.front() );
		m_Pending.pop_front();
		line.activationTime = time;
		m_Active[m_ActiveCount++] = std::move( line );
	}
}

void HudV6ToastQueue::Update( float time, float lifetime, int visibleLimit )
{
	Rebalance( visibleLimit );
	Expire( time, lifetime );
	Admit( time, visibleLimit );
}

std::vector<int> HudV6ToastQueue::BuildDrawOrder() const
{
	std::vector<int> result;
	result.reserve( m_ActiveCount );
	for( int i = 0; i < m_ActiveCount; ++i )
	{
		if( m_Active[i].text.empty() || m_Active[i].text[0] != '>' )
			result.push_back( i );
	}
	for( int i = 0; i < m_ActiveCount; ++i )
	{
		if( !m_Active[i].text.empty() && m_Active[i].text[0] == '>' )
			result.push_back( i );
	}
	return result;
}

std::vector<std::string> HudV6ToastWrap(
	const char *text, int maximumWidth, HudV6ToastMeasureFn measure )
{
	std::vector<std::string> result;
	if( !text || !text[0] || !measure )
		return result;
	maximumWidth = std::max( 1, maximumWidth );

	const std::string input = text;
	std::string::size_type lineBegin = 0;
	while( lineBegin <= input.size() )
	{
		const std::string::size_type newline = input.find( '\n', lineBegin );
		std::string remaining = Trimmed( input.substr(
			lineBegin, newline == std::string::npos ? std::string::npos : newline - lineBegin ) );

		while( !remaining.empty() )
		{
			if( measure( remaining.c_str() ) <= maximumWidth )
			{
				result.push_back( remaining );
				break;
			}

			std::string::size_type fit = 0;
			std::string::size_type lastSpace = std::string::npos;
			for( std::string::size_type i = 1; i <= remaining.size(); ++i )
			{
				if( std::isspace( static_cast<unsigned char>( remaining[i - 1] ) ) )
					lastSpace = i - 1;
				if( measure( remaining.substr( 0, i ).c_str() ) > maximumWidth )
					break;
				fit = i;
			}

			std::string::size_type cut =
				lastSpace != std::string::npos && lastSpace > 0 && lastSpace <= fit
					? lastSpace
					: fit;
			if( cut == 0 )
				cut = 1;

			const std::string row = Trimmed( remaining.substr( 0, cut ) );
			if( !row.empty() )
				result.push_back( row );
			remaining.erase( 0, cut );
			while( !remaining.empty()
				&& std::isspace( static_cast<unsigned char>( remaining[0] ) ) )
			{
				remaining.erase( 0, 1 );
			}
		}

		if( newline == std::string::npos )
			break;
		lineBegin = newline + 1;
	}
	return result;
}
