// What navmesh.cpp keeps. Only for it and for navdraw.cpp
#pragma once
#include "../../shared/nav_file.h"
#include <vector>

const int NAV_BUCKET_SHIFT = 4;		// 256 units
const float g_navHalf[NAV_SIZES] = { 12, 16, 32 }, g_navTall[NAV_SIZES] = { 24, 72, 64 };

struct NavBox { float x0, y0, x1, y1; };

struct NavObject : nav_object_t
{
	EHANDLE ent;
	bool door = false;
	float asked = -1;
	int state = 0;
};

struct NavMoved { NavBox box; float low, high; };	// grown by the size: where the middle of the feet cannot be

struct NavNode
{
	int stamp = 0, closed = 0;
	float cost = 0;
	Vector2D at;		// where one comes in
	int from = -1, link = -1;
};

struct NavSide { float at, low, high, other, otherlow, otherhigh; bool wide; };

struct NavSize
{
	std::vector<nav_area_t> areas;
	std::vector<nav_link_t> links;
	int low[2] = {}, count[2] = {};
	std::vector<int> first, list;		// areas in each square
	std::vector<NavNode> nodes;
	std::vector<std::pair<float, int>> heap;
	int stamp = 0;
	float refreshed = -1;
	std::vector<NavMoved> moved;
	std::vector<unsigned char> touched;	// something that moved stands there
	std::vector<int> marked;

	void Prepare();
	NavBox Box( const nav_area_t &a ) const;
	float Height( const nav_area_t &a, float x, float y ) const;
	int At( float x, float y, float z, float above, float below ) const;
	template<class F> void Around( float x, float y, float reach, F f ) const;
};

struct Nav
{
	bool loaded = false;
	NavSize sizes[NAV_SIZES];
	std::vector<NavObject> objects;
};
extern Nav g_nav;
