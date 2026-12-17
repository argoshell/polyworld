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
 * C API that the browser version calls from JavaScript.
 */

// C API for the browser build. JavaScript (wasm/web/gSim-worker.js) calls
// these through Module.ccall / the exported _pw_* functions.
//
//   pw_init(worldfile, overrides)  create the simulation (once per module instance)
//   pw_step(n)          advance n steps; returns steps actually taken
//   pw_snapshot()       pack the visible world into a float buffer (below)
//   pw_retina(number)   copy an agent's retina (RGBA bytes) into a buffer
//   pw_property(name)   a top-level worldfile property's resolved value

#include <emscripten/emscripten.h>
#include <locale.h>
#include <string.h>

#include <string>
#include <vector>

#include "agent/Retina.h"
#include "agent/agent.h"
#include "environment/barrier.h"
#include "graphics/gsquare.h"
#include "proplib/builder.h"
#include "proplib/dom.h"
#include "proplib/interpreter.h"
#include "proplib/proplib.h"
#include "sim/Simulation.h"
#include "sim/globals.h"
#include "utils/objectxsortedlist.h"

namespace
{
	TSimulation *gSim = nullptr;
	proplib::Document *gWorldfile = nullptr;   // for pw_property
	std::string propertyValue;
	bool ended = false;
	std::vector<float> snap;
	std::vector<unsigned char> retina;

	// Walk all world objects without touching the list's shared cursor.
	template<class F> void forEachObject( F f )
	{
		gdlink<gobject*> *last = objectxsortedlist::gXSortedObjects.lastItem;
		if( !last ) return;
		gdlink<gobject*> *l = last;
		do { l = l->nextItem; f( l->e ); } while( l != last );
	}
}

extern "C"
{

// `overrides` is "Key=Value" lines, like desktop Polyworld's --Key value.
EMSCRIPTEN_KEEPALIVE int pw_init( const char *worldfile, const char *overrides )
{
	if( gSim ) return 0;
	setlocale( LC_NUMERIC, "C" );
	proplib::ParameterMap params;
	std::string all = overrides ? overrides : "";
	size_t start = 0;
	while( start < all.size() )
	{
		size_t lineEnd = all.find( '\n', start );
		std::string line = all.substr( start, lineEnd == std::string::npos ? std::string::npos : lineEnd - start );
		start = lineEnd == std::string::npos ? all.size() : lineEnd + 1;
		size_t eq = line.find( '=' );
		if( eq != std::string::npos )
			params[line.substr(0, eq)] = line.substr( eq + 1 );
	}
	proplib::Interpreter::init();
	{
		// The simulation doesn't keep its parsed worldfile, so build our own
		// copy (same schema, file and overrides) to answer pw_property().
		proplib::DocumentBuilder builder;
		proplib::SchemaDocument *schema = builder.buildSchemaDocument( "./etc/worldfile.wfs" );
		proplib::Document *doc = builder.buildWorldfileDocument( schema, worldfile, params );
		schema->apply( doc );   // reports invalid settings (and stops) here
		gWorldfile = doc;
	}
	gSim = new TSimulation( worldfile, params );
	proplib::Interpreter::dispose();
	gSim->ended += []() { ended = true; };
	return 1;
}

EMSCRIPTEN_KEEPALIVE int pw_step( int n )
{
	int taken = 0;
	for( ; taken < n && !ended; taken++ )
		gSim->Step();
	return taken;
}

EMSCRIPTEN_KEEPALIVE int pw_ended() { return ended ? 1 : 0; }

// APSL 2.0 section 2.3: executable copies carry a notice of where the source is.
EMSCRIPTEN_KEEPALIVE const char *pw_notice()
{
	return "Polyworld, WebAssembly build. Source Code of the Covered Code is available "
		   "under the terms of the Apple Public Source License 2.0 at "
		   "https://github.com/argoshell/polyworld (branch wasm), a modified version of "
		   "Polyworld, https://github.com/polyworld/polyworld.";
}

// The resolved value of a top-level scalar property ("WorldSize", "Edges"...),
// after defaults, expressions and overrides; "" if there is no such scalar.
EMSCRIPTEN_KEEPALIVE const char *pw_property( const char *name )
{
	propertyValue.clear();
	if( gWorldfile )
	{
		proplib::Property *prop = gWorldfile->getp( name );
		if( prop && prop->getType() == proplib::Node::Scalar )
			propertyValue = (std::string)*prop;
	}
	return propertyValue.c_str();
}

// Snapshot layout (all float32):
//   header[16]: version, step, worldSize, nAgents, nFood, nBricks, nBarriers,
//               born, barrierHeight, groundR, groundG, groundB,
//               agentFloats, itemFloats, barrierFloats, maxSteps
//   agents  [nAgents  * 14]: number, x, y, z, yaw, lx, ly, lz, r, g, b, noseR, noseG, noseB
//   food    [nFood    *  9]: x, y, z, lx, ly, lz, r, g, b
//   bricks  [nBricks  *  9]: same as food
//   barriers[nBarriers * 7]: xa, za, xb, zb, r, g, b
// Returns a pointer to the floats; pw_snapshot_len() gives the count.
EMSCRIPTEN_KEEPALIVE float *pw_snapshot()
{
	const int AF = 14, IF = 9, BF = 7;
	std::vector<agent *> agents;
	std::vector<gobject *> food, bricks;
	forEachObject( [&]( gobject *o )
	{
		switch( o->getType() )
		{
		case AGENTTYPE: agents.push_back( (agent *)o ); break;
		case FOODTYPE: food.push_back( o ); break;
		case BRICKTYPE: bricks.push_back( o ); break;
		}
	} );

	gpolyobj &ground = gSim->getGround();
	snap.assign( 16, 0 );
	snap[0] = 1;
	snap[1] = (float)gSim->getStep();
	snap[2] = globals::worldsize;
	snap[3] = agents.size();
	snap[4] = food.size();
	snap[5] = bricks.size();
	snap[6] = barrier::gBarriers.size();
	snap[7] = (float)gSim->getNumBorn( ABT__BORN );
	snap[8] = barrier::gBarrierHeight;
	snap[9] = ground.GetRed(); snap[10] = ground.GetGreen(); snap[11] = ground.GetBlue();
	snap[12] = AF; snap[13] = IF; snap[14] = BF;
	snap[15] = (float)gSim->GetMaxSteps();

	const bool noseIsBody = agent::config.noseColor == agent::NC_BODY;
	for( agent *a : agents )
	{
		const float *nc = noseIsBody ? nullptr : a->GetNoseColor();
		float rec[AF] = { (float)a->Number(), a->x(), a->y(), a->z(), a->yaw(),
						  a->lx(), a->ly(), a->lz(), a->GetRed(), a->GetGreen(), a->GetBlue(),
						  nc ? nc[0] : a->GetRed(), nc ? nc[1] : a->GetGreen(), nc ? nc[2] : a->GetBlue() };
		snap.insert( snap.end(), rec, rec + AF );
	}
	for( auto *list : { &food, &bricks } )
		for( gobject *o : *list )
		{
			gbox *b = (gbox *)o;
			float rec[IF] = { o->x(), o->y(), o->z(), b->lx(), b->ly(), b->lz(),
							  o->GetRed(), o->GetGreen(), o->GetBlue() };
			snap.insert( snap.end(), rec, rec + IF );
		}
	for( barrier *b : barrier::gBarriers )
	{
		const barrier::LineSegment &s = b->getAbsPosition();
		float rec[BF] = { s.xa, s.za, s.xb, s.zb, b->GetRed(), b->GetGreen(), b->GetBlue() };
		snap.insert( snap.end(), rec, rec + BF );
	}
	return snap.data();
}

EMSCRIPTEN_KEEPALIVE int pw_snapshot_len() { return (int)snap.size(); }

// Copies the retina of agent `number` (RGBA, width*4 bytes). Returns the
// width, or 0 if no such agent is alive.
EMSCRIPTEN_KEEPALIVE int pw_retina( int number )
{
	int width = 0;
	forEachObject( [&]( gobject *o )
	{
		if( width || o->getType() != AGENTTYPE ) return;
		agent *a = (agent *)o;
		if( a->Number() != number ) return;
		Retina *r = a->GetRetina();
		width = r->getWidth();
		retina.assign( r->getBuffer(), r->getBuffer() + width * 4 );
	} );
	return width;
}

EMSCRIPTEN_KEEPALIVE unsigned char *pw_retina_buffer() { return retina.data(); }

}
