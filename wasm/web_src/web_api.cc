// C API for the browser build. JavaScript (wasm/web/gSim-worker.js) calls
// these through Module.ccall / the exported _pw_* functions.
//
//   pw_init(worldfile, overrides)  create the simulation (once per module instance)
//   pw_step(n)          advance n steps; returns steps actually taken
//   pw_snapshot()       pack the visible world into a float buffer (below)
//   pw_retina(number)   copy an agent's retina (RGBA bytes) into a buffer

#include <emscripten/emscripten.h>
#include <locale.h>
#include <string.h>

#include <string>
#include <vector>

#include "agent/Retina.h"
#include "agent/agent.h"
#include "environment/barrier.h"
#include "graphics/gsquare.h"
#include "proplib/interpreter.h"
#include "proplib/proplib.h"
#include "sim/Simulation.h"
#include "sim/globals.h"
#include "utils/objectxsortedlist.h"

namespace
{
	TSimulation *gSim = nullptr;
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
