#pragma once
#include <algorithm>
#include <cmath>

namespace netcoop_actor_floor
{
struct Point { float x=0,y=0,z=0; };
struct Hit { Point position; float fraction=0, normal_y=0; };
inline bool valid(Point p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
// ODE's character capsule normally rests 0..3 cm inside the ground triangle.
// Treating that contact depth as "fell through the floor" lifted the actor
// +1 cm every physics frame (000119: violent up/down jitter, fall effector,
// stuck/sliding feet). Only a crossing deeper than this tolerance is clipped.
constexpr float contact_tolerance=.03f;
// Prevent a downward move through an actual solid, upward-facing world face.
// Empty space, stairs/open drops, passable foliage, convex terrain crests and
// upward travel stay unchanged. Correction lifts Y only: X/Z never snap back.
template<class Trace>
bool clip(Point from, Point target, Point& output, Trace trace, float max_probe = .9f, bool allow_non_drop = false)
{
	output=target;
	// Small downward steps accumulate too: skipping each 1-4 mm movement
	// eventually puts the ray origin below the surface before any large step.
	const float drop=from.y-target.y;
	if (!valid(from)||!valid(target)||(!allow_non_drop && drop<.00001f)) return false;
	const float dx=target.x-from.x, dz=target.z-from.z;
	const float horiz=std::sqrt(dx*dx+dz*dz);
	Point start, end;
	if (horiz>.001f || allow_non_drop) {
		// Any horizontal traversal (walking, slopes, curbs, hitch catch-up):
		// a chord from origin to target slices through intermediate bumps.
		// Probe vertically at the destination from a waist-safe clearance
		// (<= 0.9 m normally so overhead roofs/bridges never trigger; up to max_probe on ACK snaps).
		const float head=std::min(std::max(drop, 0.f)+(allow_non_drop ? .5f : .05f),max_probe);
		start={target.x,target.y+head,target.z};
	} else {
		start={from.x,from.y+contact_tolerance+.02f,from.z};
	}
	end={target.x,target.y+contact_tolerance,target.z};
	Hit hit;
	if (!trace(start,end,hit)||!valid(hit.position)||!std::isfinite(hit.fraction)||
		!std::isfinite(hit.normal_y)||hit.fraction<0||hit.fraction>1||hit.normal_y<.15f||
		target.y>=hit.position.y-contact_tolerance) return false;
	output={target.x,hit.position.y+.01f,target.z};
	return true;
}
}
