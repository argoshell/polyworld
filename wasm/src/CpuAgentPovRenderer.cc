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
 * Added 2026-12-17 by the Polyworld WebAssembly port
 * (https://github.com/argoshell/polyworld, branch wasm):
 * Computes agent vision (the retina) on the CPU by ray casting, in place
 * of OpenGL rendering.
 */

// Agent vision computed on the CPU.
//
// Desktop Polyworld renders each agent's point of view with OpenGL into a
// small viewport, then reads back the single middle row of pixels into the
// agent's Retina. Only that one row is ever used, and the POV rendering is
// flat-coloured (no lighting, no textures, no anti-aliasing), so the same
// row can be computed exactly by casting one ray per retina pixel through
// the pixel centre and taking the colour of the nearest surface.
//
// This reproduces the GL path's camera (gcamera::Use + gluPerspective),
// geometry (agent meshes, food/brick boxes, barrier quads, ground plane),
// colours and depth test. Differences from the GL path:
//   - The 1-pixel GL_LINES drawn along each barrier's top edge is ignored.
//   - Pixel coverage on exact polygon edges may differ in rare ties.
//   - Fog (off by default) is applied per the worldfile settings. In the Qt
//     build the fog enable likely never reached the POV GL context.

#include "agent/AgentPovRenderer.h"
#include "agent/Retina.h"
#include "agent/agent.h"
#include "brain/Brain.h"
#include "environment/barrier.h"
#include "environment/brick.h"
#include "environment/food.h"
#include "graphics/gcamera.h"
#include "graphics/gpolygon.h"
#include "graphics/gsquare.h"
#include "sim/Simulation.h"
#include "sim/globals.h"
#include "utils/objectxsortedlist.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

namespace
{
	const float DEG = float(M_PI / 180.0);

	struct Vec3
	{
		float x, y, z;
	};

	inline Vec3 sub( const Vec3 &a, const Vec3 &b ) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	inline Vec3 cross( const Vec3 &a, const Vec3 &b )
	{
		return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
	}
	inline float dot( const Vec3 &a, const Vec3 &b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	// glRotatef conventions (right-handed, angles in radians here).
	inline Vec3 rotX( const Vec3 &v, float a ) { float c = cosf(a), s = sinf(a); return { v.x, v.y * c - v.z * s, v.y * s + v.z * c }; }
	inline Vec3 rotY( const Vec3 &v, float a ) { float c = cosf(a), s = sinf(a); return { v.x * c + v.z * s, v.y, -v.x * s + v.z * c }; }
	inline Vec3 rotZ( const Vec3 &v, float a ) { float c = cosf(a), s = sinf(a); return { v.x * c - v.y * s, v.x * s + v.y * c, v.z }; }

	// Ray/triangle (Moller-Trumbore), both faces. Returns t or -1.
	inline float hitTriangle( const Vec3 &o, const Vec3 &d, const Vec3 &v0, const Vec3 &v1, const Vec3 &v2 )
	{
		Vec3 e1 = sub( v1, v0 ), e2 = sub( v2, v0 );
		Vec3 p = cross( d, e2 );
		float det = dot( e1, p );
		if( fabsf(det) < 1e-12f ) return -1;
		float inv = 1.0f / det;
		Vec3 tv = sub( o, v0 );
		float u = dot( tv, p ) * inv;
		if( u < 0 || u > 1 ) return -1;
		Vec3 q = cross( tv, e1 );
		float v = dot( d, q ) * inv;
		if( v < 0 || u + v > 1 ) return -1;
		return dot( e2, q ) * inv;
	}

	// Nearest t > tmin of a ray against a convex polygon (fan triangulation).
	inline float hitPolygon( const Vec3 &o, const Vec3 &d, const opoly &poly, float tmin )
	{
		const float *v = poly.fVertices;
		Vec3 v0 = { v[0], v[1], v[2] };
		float best = -1;
		for( long k = 1; k + 1 < poly.fNumPoints; k++ )
		{
			Vec3 v1 = { v[k*3], v[k*3+1], v[k*3+2] };
			Vec3 v2 = { v[k*3+3], v[k*3+4], v[k*3+5] };
			float t = hitTriangle( o, d, v0, v1, v2 );
			if( t > tmin && (best < 0 || t < best) )
				best = t;
		}
		return best;
	}

	// Nearest t > tmin against an axis-aligned box centred at c with full lengths l.
	inline float hitBox( const Vec3 &o, const Vec3 &d, const Vec3 &c, const Vec3 &l, float tmin )
	{
		float t0 = -INFINITY, t1 = INFINITY;
		const float oc[3] = { o.x - c.x, o.y - c.y, o.z - c.z };
		const float dd[3] = { d.x, d.y, d.z };
		const float h[3] = { 0.5f * l.x, 0.5f * l.y, 0.5f * l.z };
		for( int k = 0; k < 3; k++ )
		{
			if( fabsf(dd[k]) < 1e-12f )
			{
				if( oc[k] < -h[k] || oc[k] > h[k] ) return -1;
				continue;
			}
			float a = (-h[k] - oc[k]) / dd[k];
			float b = ( h[k] - oc[k]) / dd[k];
			if( a > b ) std::swap( a, b );
			t0 = std::max( t0, a );
			t1 = std::min( t1, b );
			if( t0 > t1 ) return -1;
		}
		// No back-face culling in the GL path: if the near face is clipped
		// by the near plane, the far face is still drawn.
		if( t0 > tmin ) return t0;
		if( t1 > tmin ) return t1;
		return -1;
	}

	inline unsigned char toByte( float c )
	{
		c = c < 0 ? 0 : (c > 1 ? 1 : c);
		return (unsigned char)lrintf( c * 255.0f );
	}

	struct CastItem
	{
		gobject *obj;
		int type;
		float radius;   // horizontal bounding-circle radius about (x, z)
		float hy;       // half height about y
	};

	struct Candidate
	{
		const CastItem *item;
		float x, y, z;
		float nearF;    // forward distance to the near side of the bounding circle
	};

	class CpuAgentPovRenderer : public AgentPovRenderer
	{
	public:
		CpuAgentPovRenderer( int retinaWidth, int retinaHeight )
			: width( retinaWidth ), height( retinaHeight ) {}

		void add( agent * ) override {}
		void remove( agent * ) override {}

		// Snapshot what can be seen this step. Births and deaths happen
		// outside beginStep/endStep, so membership is stable while agents
		// look; positions and colours are read live in render().
		void beginStep() override;

		void render( agent *a ) override;

		void endStep() override
		{
			if( verify && verifyMismatches )
				fprintf( stderr, "vision verify: %ld of %ld pixels differ from reference\n", verifyMismatches, verifyPixels );
			renderComplete();
		}

		~CpuAgentPovRenderer() override
		{
			if( verify )
				fprintf( stderr, "vision verify: %ld pixels checked, %ld mismatches\n", verifyPixels, verifyMismatches );
		}

	private:
		int width, height;
		std::vector<CastItem> cast;
		std::vector<Candidate> candidates;
		std::vector<Candidate> allCandidates;
		// PW_VERIFY_VISION=1: also render each retina without culling and
		// count pixels that differ (they must not).
		bool verify = getenv( "PW_VERIFY_VISION" ) != nullptr;
		long verifyPixels = 0, verifyMismatches = 0;
		float ytopMax = 0, ybotMin = 0;
	};

	// Snapshot what can be seen this step. Births and deaths happen outside
	// beginStep/endStep, and sizes only change then too (food shrinks when
	// eaten, in Interact), so membership and sizes are stable while agents
	// look. Positions and colours are read live in render(), because with
	// StaticTimestepGeometry off agents move between other agents' views.
	void CpuAgentPovRenderer::beginStep()
	{
		cast.clear();
		ytopMax = -INFINITY;
		ybotMin = INFINITY;

		gdlist<gobject*> &list = objectxsortedlist::gXSortedObjects;
		gdlink<gobject*> *last = list.lastItem;
		if( !last )
			return;
		gdlink<gobject*> *l = last;
		do
		{
			l = l->nextItem;
			gobject *o = l->e;
			CastItem c;
			c.obj = o;
			c.type = o->getType();
			float hx, hz;
			if( c.type == AGENTTYPE )
			{
				agent *ag = (agent *)o;
				hx = 0.5f * ag->lx(); c.hy = 0.5f * ag->ly(); hz = 0.5f * ag->lz();
			}
			else
			{
				gbox *b = (gbox *)o;
				hx = 0.5f * b->lx(); c.hy = 0.5f * b->ly(); hz = 0.5f * b->lz();
			}
			c.radius = sqrtf( hx * hx + hz * hz );
			cast.push_back( c );
			ytopMax = std::max( ytopMax, o->y() + c.hy );
			ybotMin = std::min( ybotMin, o->y() - c.hy );
		} while( l != last );

		// Carried objects can be raised by up to an agent height mid-step.
		ytopMax += agent::config.agentHeight;
	}

	void CpuAgentPovRenderer::render( agent *a )
	{
		Retina *retina = a->GetRetina();
		unsigned char *buf = retina->getWritableBuffer();
		const int W = retina->getWidth();

		gcamera &cam = a->GetCamera();
		TSimulation *sim = a->GetSimulation();

		// --- Camera frame (inverse of gcamera::Use's modelview) ---
		const float ya = a->yaw() * DEG;
		const float yc = cam.getyaw() * DEG;
		const float pc = cam.getpitch() * DEG;
		const float rc = cam.getroll() * DEG;
		const Vec3 C = { cam.x(), cam.y(), cam.z() };
		const Vec3 Cw = rotY( C, ya );
		const Vec3 E = { a->x() + Cw.x, a->y() + Cw.y, a->z() + Cw.z };

		const float t = tanf( 0.5f * cam.GetFOV() * DEG );
		const float A = cam.GetAspect();
		const float zNear = cam.GetNear();
		const float zFar = cam.GetFar();
		const int row = height / 2;
		const float yNdc = -1.0f + (2.0f * row + 1.0f) / height;
		const float sy = yNdc * t;

		// Eye-space z is -1 for every ray, so the ray parameter equals the
		// eye-space depth that GL clips and depth-tests with.
		auto worldDir = [&]( float sx ) -> Vec3
		{
			Vec3 d = { sx, sy, -1.0f };
			d = rotZ( d, rc );
			d = rotX( d, pc );
			return rotY( d, ya + yc );
		};

		// --- Per-agent culling of cast objects (horizontal wedge + range) ---
		const float phi = ya + yc;
		const float fwdX = -sinf( phi ), fwdZ = -cosf( phi );
		const float rightX = cosf( phi ), rightZ = -sinf( phi );
		const float maxSx = A * t;
		const Vec3 dEdge = worldDir( maxSx );
		const Vec3 dMid = worldDir( 0 );
		const float fwdPerT = dMid.x * fwdX + dMid.z * fwdZ;           // forward distance per unit t
		const float tanHalfH = fabsf( dEdge.x * rightX + dEdge.z * rightZ ) / std::max( fwdPerT, 1e-6f ) * 1.05f + 1e-4f;
		const float dy = dMid.y;   // same for every column

		float tMax = zFar;
		if( dy > 1e-9f ) tMax = std::min( tMax, (ytopMax - E.y) / dy );
		else if( dy < -1e-9f ) tMax = std::min( tMax, (E.y - ybotMin) / -dy );
		const float fwdMax = tMax * std::max( fwdPerT, 0.0f ) * 1.05f + 1.0f;
		const float secH = sqrtf( 1 + tanHalfH * tanHalfH );

		candidates.clear();
		for( const CastItem &c : cast )
		{
			gobject *o = c.obj;
			float ox = o->x(), oz = o->z();
			float vx = ox - E.x, vz = oz - E.z;
			float f = vx * fwdX + vz * fwdZ;
			if( f + c.radius < 0 || f - c.radius > fwdMax ) continue;
			float lat = fabsf( vx * rightX + vz * rightZ );
			if( lat - c.radius * secH > std::max(f, 0.0f) * tanHalfH ) continue;
			candidates.push_back( { &c, ox, o->y(), oz, f - c.radius } );
		}
		// Nearest first, so each ray can stop once nothing closer is possible.
		std::sort( candidates.begin(), candidates.end(),
				   []( const Candidate &p, const Candidate &q ) { return p.nearF < q.nearF; } );
		// Every ray advances the same forward distance per unit t (eye-space
		// z is -1 for all of them), which makes that early exit exact.
		const bool canEarlyExit = rc == 0 && fwdPerT > 1e-6f;

		// --- Static set: ground and barriers ---
		gpolyobj &ground = sim->getGround();
		const float groundY = ground.y();
		const float W_ = globals::worldsize;
		const float groundRGB[3] = { ground.GetRed(), ground.GetGreen(), ground.GetBlue() };

		const bool fogLinear = sim->glFogFunction() == 'L';
		const bool fogExp = sim->glFogFunction() == 'E';
		const float fogEnd = (float)sim->glLinearFogEnd();
		const float fogDensity = sim->glExpFogDensity();

		const bool noseIsBody = agent::config.noseColor == agent::NC_BODY;

		auto renderRow = [&]( bool fast, unsigned char *out )
		{
			for( int i = 0; i < W; i++ )
			{
				const float xNdc = -1.0f + (2.0f * i + 1.0f) / W;
				const Vec3 d = worldDir( xNdc * A * t );

				float best = zFar;
				float rgb[3] = { 0, 0, 0 };   // clear colour
				bool hit = false;

				auto consider = [&]( float tHit, float r, float g, float b )
				{
					if( tHit > zNear && tHit < best )
					{
						best = tHit;
						rgb[0] = r; rgb[1] = g; rgb[2] = b;
						hit = true;
					}
				};

				// Ground: y = groundY over [0, W] x [-W, 0].
				if( fabsf(d.y) > 1e-12f )
				{
					float tg = (groundY - E.y) / d.y;
					float gx = E.x + tg * d.x, gz = E.z + tg * d.z;
					if( gx >= 0 && gx <= W_ && gz >= -W_ && gz <= 0 )
						consider( tg, groundRGB[0], groundRGB[1], groundRGB[2] );
				}

				// Barriers: vertical quads from y = 0 to the barrier height.
				for( barrier *b : barrier::gBarriers )
				{
					const barrier::LineSegment &s = b->getAbsPosition();
					Vec3 p0 = { s.xa, 0, s.za }, p1 = { s.xa, barrier::gBarrierHeight, s.za };
					Vec3 p2 = { s.xb, barrier::gBarrierHeight, s.zb }, p3 = { s.xb, 0, s.zb };
					float t1 = hitTriangle( E, d, p0, p1, p2 );
					float t2 = hitTriangle( E, d, p0, p2, p3 );
					if( t1 > zNear ) consider( t1, b->GetRed(), b->GetGreen(), b->GetBlue() );
					if( t2 > zNear ) consider( t2, b->GetRed(), b->GetGreen(), b->GetBlue() );
				}

				// Cast: agents, food, bricks.
				const float hh = d.x * d.x + d.z * d.z;
				for( const Candidate &cand : fast ? candidates : allCandidates )
				{
					if( fast && canEarlyExit && cand.nearF / fwdPerT > best )
						break;

					const CastItem &c = *cand.item;
					gobject *o = c.obj;

					// Cheap rejects: does this ray pass through the object's
					// bounding cylinder at all?
					if( fast && hh > 1e-12f )
					{
						float vx = cand.x - E.x, vz = cand.z - E.z;
						float tc = (vx * d.x + vz * d.z) / hh;
						// Squared distance from the circle centre to the ray's
						// line, via the cross product: |v|^2 - (v.d)^2/|d|^2
						// loses all precision for small, distant objects.
						float cr = vx * d.z - vz * d.x;
						float dist2 = cr * cr / hh;
						// Small margin so float rounding never rejects a true
						// hit; the exact intersection test below decides.
						float rr = c.radius * 1.001f + 1e-5f;
						float r2 = rr * rr;
						if( dist2 > r2 ) continue;
						float half = sqrtf( (r2 - dist2) / hh );
						float ya0 = E.y + d.y * (tc - half), ya1 = E.y + d.y * (tc + half);
						if( std::max(ya0, ya1) < cand.y - c.hy || std::min(ya0, ya1) > cand.y + c.hy ) continue;
					}

					if( c.type == AGENTTYPE )
					{
						agent *ag = (agent *)o;
						// Into the agent's local frame: inverse of position() = T(P) Ry(yaw).
						const float yaw = ag->yaw() * DEG;
						Vec3 ol = rotY( { E.x - cand.x, E.y - cand.y, E.z - cand.z }, -yaw );
						Vec3 dl = rotY( d, -yaw );
						// (agent fScale is always 1)
						for( long p = 0; p < ag->numPolygons(); p++ )
						{
							float th = hitPolygon( ol, dl, ag->getPolygon(p), zNear );
							if( th > 0 && th < best )
							{
								if( p <= 4 && !noseIsBody )
								{
									const float *nc = ag->GetNoseColor();
									consider( th, nc[0], nc[1], nc[2] );
								}
								else
									consider( th, ag->GetRed(), ag->GetGreen(), ag->GetBlue() );
							}
						}
					}
					else
					{
						gbox *bx = (gbox *)o;
						float th = hitBox( E, d, { cand.x, cand.y, cand.z }, { bx->lx(), bx->ly(), bx->lz() }, zNear );
						if( th > 0 )
							consider( th, o->GetRed(), o->GetGreen(), o->GetBlue() );
					}
				}

				if( hit && (fogLinear || fogExp) )
				{
					float f = fogLinear ? (fogEnd - best) / (fogEnd - zNear) : expf( -fogDensity * best );
					f = f < 0 ? 0 : (f > 1 ? 1 : f);
					rgb[0] *= f; rgb[1] *= f; rgb[2] *= f;   // fog colour is black
				}

				out[i*4 + 0] = toByte( rgb[0] );
				out[i*4 + 1] = toByte( rgb[1] );
				out[i*4 + 2] = toByte( rgb[2] );
				out[i*4 + 3] = 255;
			}
		};

		renderRow( true, buf );

		if( verify )
		{
			// Reference: no culling, no early exit. Must match exactly.
			allCandidates.clear();
			for( const CastItem &c : cast )
				allCandidates.push_back( { &c, c.obj->x(), c.obj->y(), c.obj->z(), 0 } );
			std::vector<unsigned char> ref( W * 4 );
			renderRow( false, ref.data() );
			verifyPixels += W;
			for( int i = 0; i < W; i++ )
				if( memcmp(&ref[i*4], &buf[i*4], 4) != 0 )
				{
					verifyMismatches++;
					if( verifyMismatches <= 10 )
						fprintf( stderr, "  mismatch: agent %ld col %d/%d ref=(%d,%d,%d) fast=(%d,%d,%d)\n",
								 a->Number(), i, W, ref[i*4], ref[i*4+1], ref[i*4+2], buf[i*4], buf[i*4+1], buf[i*4+2] );
				}
		}
	}
}

AgentPovRenderer *AgentPovRenderer::create( int /*maxAgents*/, int retinaWidth, int retinaHeight )
{
	return new CpuAgentPovRenderer( retinaWidth, retinaHeight );
}
