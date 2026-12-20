#pragma once
#include <algorithm>
#include <cmath>

namespace netcoop_actor_floor
{
struct Point { float x=0,y=0,z=0; };
struct Hit { Point position; float fraction=0, normal_y=0; };
inline bool valid(Point p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
// Prevent a downward move through an actual solid, upward-facing world face.
// Empty space, stairs/open drops, passable foliage, convex terrain crests and
// upward travel stay unchanged. Horizontal traversal never snaps X/Z backwards.
template<class Trace>
bool clip(Point from, Point target, Point& output, Trace trace)
{
	output=target;
	// Small downward steps accumulate too: skipping each 1-4 mm movement
	// eventually puts the ray origin below the surface before any large step.
	const float drop=from.y-target.y;
	if (!valid(from)||!valid(target)||drop<.00001f) return false;
	const float dx=target.x-from.x, dz=target.z-from.z;
	const float horiz=std::sqrt(dx*dx+dz*dz);
	// Horizontal traversal across uneven ground (hills, road crowns, curbs,
	// stairs, hitch catch-up steps): a straight chord from origin to target
	// slices through intermediate bumps and snaps X/Z backwards. Probe
	// vertically at destination from a waist-safe clearance (<= 0.9 m so
	// overhead roofs/bridges never trigger) and lift only Y if below floor.
	if (horiz>.25f) {
		const float head=std::min(drop+.05f,.9f);
		Point start={target.x,target.y+head,target.z}, end={target.x,target.y,target.z};
		Hit hit;
		if (!trace(start,end,hit)||!valid(hit.position)||!std::isfinite(hit.fraction)||
			!std::isfinite(hit.normal_y)||hit.fraction<0||hit.fraction>1||hit.normal_y<.15f||target.y>=hit.position.y-.001f) return false;
		output={target.x,hit.position.y+.01f,target.z};
		return true;
	}
	// Near-vertical descent: trace from origin clearance down to exact target.y
	// (avoiding +0.03 on end.y, which made target.y >= hit.y - 0.001 unreachable).
	Point start={from.x,from.y+.03f,from.z}, end={target.x,target.y,target.z};
	Hit hit;
	if (!trace(start,end,hit)||!valid(hit.position)||!std::isfinite(hit.fraction)||
		!std::isfinite(hit.normal_y)||hit.fraction<0||hit.fraction>1||hit.normal_y<.15f||target.y>=hit.position.y-.001f) return false;
	output={hit.position.x,hit.position.y+.01f,hit.position.z};
	return true;
}
}
