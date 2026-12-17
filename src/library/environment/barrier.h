/*
 * Portions Copyright (c) 1999-2003 Apple Computer, Inc. All Rights
 * Reserved.
 *
 * This file contains Original Code and/or Modifications of Original Code
 * as defined in and that are subject to the Apple Public Source License
 * Version 2.0 (the 'License'). You may not use this file except in
 * compliance with the License. Please obtain a copy of the License at
 * http://www.opensource.apple.com/apsl/ and read it before using this
 * file.
 *
 * The Original Code and all software distributed under the License are
 * distributed on an 'AS IS' basis, WITHOUT WARRANTY OF ANY KIND, EITHER
 * EXPRESS OR IMPLIED, AND APPLE HEREBY DISCLAIMS ALL SUCH WARRANTIES,
 * INCLUDING WITHOUT LIMITATION, ANY WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE, QUIET ENJOYMENT OR NON-INFRINGEMENT.
 * Please see the License for the specific language governing rights and
 * limitations under the License.
 *
 * Modified 2026-12-17 by the Polyworld WebAssembly port
 * (https://github.com/argoshell/polyworld, branch wasm):
 * Added getAbsPosition() (the barrier's endpoints in world coordinates)
 * for the WebAssembly build's CPU vision renderer and browser view.
 */

/********************************************************************/
/* PolyWorld:  An Artificial Life Ecological Simulator              */
/* by Larry Yaeger                                                  */
/* Copyright Apple Computer 1990,1991,1992                          */
/********************************************************************/
// barrier.h - declaration of barrier classes

#ifndef BARRIER_H
#define BARRIER_H

// STL
#include <vector>

// Local
#include "graphics/gpolygon.h"
#include "utils/gdlink.h"
#include "utils/objectlist.h"

// Forward declarations
class barrier;


//===========================================================================
// bxsortedlist
//===========================================================================

class bxsortedlist : public gdlist<barrier*>
{
public:
    bxsortedlist() { needXSort = false; }
    ~bxsortedlist() { }
    void add(barrier* a);
    void xsort();
private:
	bool needXSort;
	void actuallyXSort();
};

inline void bxsortedlist::xsort() { if( needXSort ) actuallyXSort(); }

//===========================================================================
// barrier
//===========================================================================
class barrier : public gpoly
{
public:
	//===========================================================================
	//=== LineSegment
	//===========================================================================
	class LineSegment
	{
	public:
		LineSegment( float xa, float za, float xb, float zb )
		{
			this->xa = xa;
			this->za = za;
			this->xb = xb;
			this->zb = zb;
		}

		bool operator !=( const LineSegment &other )
		{
			return !(*this == other);
		}

		bool operator ==( const LineSegment &other )
		{
			return xa == other.xa
				&& za == other.za
				&& xb == other.xb
				&& zb == other.zb;
		}

		float xa;
		float za;
		float xb;
		float zb;
	};

	static float gBarrierHeight;
	static Color gBarrierColor;
	static bool gStickyBarriers;
	static bool gRatioPositions;
	static bxsortedlist gXSortedBarriers;
	static std::vector<barrier *> gBarriers;

    barrier();
    ~barrier();

	void init();
	void draw();

	void update();

	LineSegment &getPosition();

    // Current endpoints of the barrier's base line in world coordinates
    // (getPosition() returns the worldfile's, possibly ratio, coordinates).
    const LineSegment& getAbsPosition() const { return absCurrPosition; }
    float xmin();
    float xmax();
    float zmin();
    float zmax();
    float dist( float x, float z );
    float sina();
    float cosa();

	bool needXSort();

protected:
    void updateVertices();

	LineSegment nextPosition;
	LineSegment currPosition;
	LineSegment absCurrPosition;

    float xmn;
    float xmx;
    float zmn;
    float zmx;
    float a;
    float b;
    float c;
    float f;
    float sna;
    float csa;
};

inline barrier::LineSegment &barrier::getPosition() { return nextPosition; }
inline float barrier::xmin() { return xmn; }
inline float barrier::xmax() { return xmx; }
inline float barrier::zmin() { return zmn; }
inline float barrier::zmax() { return zmx; }
inline float barrier::sina() { return sna; }
inline float barrier::cosa() { return csa; }
inline float barrier::dist( float x, float z ) { return (a*x + b*z + c) * f; }
inline bool  barrier::needXSort() { return false; }


#endif



