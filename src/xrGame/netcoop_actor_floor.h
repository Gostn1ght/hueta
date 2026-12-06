#pragma once
#include <cmath>

namespace netcoop_actor_floor
{
struct Point { float x=0,y=0,z=0; };
struct Hit { Point position; float fraction=0, normal_y=0; };
inline bool valid(Point p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
// Prevent a downward move through an actual solid, upward-facing world face.
// Empty space, stairs/open drops, passable foliage and upward travel stay unchanged.
template<class Trace>
bool clip(Point from, Point target, Point& output, Trace trace)
{
	output=target;
	if (!valid(from)||!valid(target)||from.y-target.y<.005f) return false;
	Point start=from, end=target; start.y+=.03f;end.y+=.03f;
	Hit hit;
	if (!trace(start,end,hit)||!valid(hit.position)||!std::isfinite(hit.fraction)||
		!std::isfinite(hit.normal_y)||hit.fraction<0||hit.fraction>1||hit.normal_y<.15f||target.y>=hit.position.y-.001f) return false;
	output=hit.position;output.y+=.01f;
	return true;
}
}
