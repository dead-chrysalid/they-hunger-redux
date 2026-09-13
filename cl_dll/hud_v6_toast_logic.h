#pragma once

#include <deque>
#include <string>
#include <vector>

enum HudV6ToastIcon
{
	HUD_V6_TOAST_ICON_WEAPON = 0,
	HUD_V6_TOAST_ICON_AMMO,
	HUD_V6_TOAST_ICON_ITEM,
	HUD_V6_TOAST_ICON_HEALING,
	HUD_V6_TOAST_ICON_GUIDE,
	HUD_V6_TOAST_ICON_COUNT
};

struct HudV6ToastLine
{
	float activationTime = 0.0f;
	std::string text;
	HudV6ToastIcon icon = HUD_V6_TOAST_ICON_ITEM;
};

class HudV6ToastQueue
{
public:
	static const int MAX_ACTIVE = 32;

	void Reset();
	void Add( const char *text, float activationTime, int visibleLimit,
		HudV6ToastIcon icon = HUD_V6_TOAST_ICON_ITEM );
	void Update( float time, float lifetime, int visibleLimit );

	int ActiveCount() const { return m_ActiveCount; }
	int PendingCount() const { return static_cast<int>( m_Pending.size() ); }
	const HudV6ToastLine& ActiveAt( int index ) const { return m_Active[index]; }
	std::vector<int> BuildDrawOrder() const;

private:
	static int ClampVisibleLimit( int visibleLimit );
	void Rebalance( int visibleLimit );
	void Expire( float time, float lifetime );
	void Admit( float time, int visibleLimit );

	HudV6ToastLine m_Active[MAX_ACTIVE];
	std::deque<HudV6ToastLine> m_Pending;
	int m_ActiveCount = 0;
};

typedef int ( *HudV6ToastMeasureFn )( const char *text );

std::vector<std::string> HudV6ToastWrap(
	const char *text, int maximumWidth, HudV6ToastMeasureFn measure );
