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
 * Command-line driver for running the simulation under Node.
 */

// Headless driver for the WebAssembly build: loads a worldfile, runs the
// simulation for a number of steps, and prints a summary line per interval.
//
//   node wasm/out/polyworld.js [--steps N] [--every N] [--key value]... worldfile

#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <string>

#include "proplib/interpreter.h"
#include "proplib/proplib.h"
#include "sim/Simulation.h"
#include "agent/Retina.h"
#include "environment/barrier.h"
#include "agent/agent.h"
#include "utils/objectxsortedlist.h"

#include <algorithm>
#include <map>
#include <vector>

using namespace std;

static void usage( const char *msg )
{
	fprintf( stderr, "usage: polyworld [--steps N] [--every N] [--key value]... worldfile\n" );
	if( msg )
		fprintf( stderr, "error: %s\n", msg );
	exit( 1 );
}

int main( int argc, char **argv )
{
	const char *worldfilePath = NULL;
	long steps = -1;
	long every = 100;
	bool retinaStats = false;
	proplib::ParameterMap parameters;

	for( int i = 1; i < argc; i++ )
	{
		string arg = argv[i];
		if( arg.compare(0, 2, "--") == 0 )
		{
			if( i + 1 >= argc )
				usage( ("missing value for " + arg).c_str() );
			string key = arg.substr( 2 );
			string value = argv[++i];
			if( key == "steps" )
				steps = atol( value.c_str() );
			else if( key == "retina-stats" )
				retinaStats = value == "1";
			else if( key == "every" )
				every = atol( value.c_str() );
			else
				parameters[key] = value;
		}
		else if( !worldfilePath )
			worldfilePath = argv[i];
		else
			usage( "only one worldfile allowed" );
	}
	if( !worldfilePath )
		usage( "no worldfile given" );

	setlocale( LC_NUMERIC, "C" );

	auto t0 = chrono::steady_clock::now();

	proplib::Interpreter::init();
	TSimulation *sim = new TSimulation( worldfilePath, parameters );
	proplib::Interpreter::dispose();

	auto t1 = chrono::steady_clock::now();
	printf( "init: %.2fs\n", chrono::duration<double>(t1 - t0).count() );

	if( steps < 0 )
		steps = sim->GetMaxSteps();

	// PW_DUMP_BARRIERS=1 prints barrier positions at the start and end.
	auto dumpBarriers = []()
	{
		if( getenv("PW_DUMP_BARRIERS") )
			for( barrier *b : barrier::gBarriers )
			{
				const barrier::LineSegment &p = b->getAbsPosition();
				printf( "barrier (%g,%g)-(%g,%g)\n", p.xa, p.za, p.xb, p.zb );
			}
	};
	dumpBarriers();

	bool ended = false;
	sim->ended += [&ended]() { ended = true; };

	auto tlast = t1;
	for( long n = 0; n < steps && !ended; n++ )
	{
		long before = sim->getStep();
		sim->Step();
		long step = sim->getStep();
		if( step != before && every > 0 && (step % every == 0) )
		{
			auto now = chrono::steady_clock::now();
			double dt = chrono::duration<double>( now - tlast ).count();
			tlast = now;
			printf( "step %6ld  agents %4ld  born %6ld  %.1f steps/s\n",
					step,
					sim->getNumAgents(),
					sim->getNumBorn( ABT__BORN ),
					every / dt );
			fflush( stdout );
		}
	}

	auto t2 = chrono::steady_clock::now();
	printf( "ran %ld steps in %.2fs\n", sim->getStep(), chrono::duration<double>(t2 - t1).count() );
	dumpBarriers();

	if( retinaStats )
	{
		// Which colours do agents currently see, over all retina pixels?
		std::map<long, long> counts;
		long agents = 0, pixels = 0;
		xfor( AGENTTYPE, agent, a )
		{
			agents++;
			const unsigned char *b = a->GetRetina()->getBuffer();
			for( int i = 0; i < a->GetRetina()->getWidth(); i++, pixels++ )
				counts[(b[i*4] << 16) | (b[i*4+1] << 8) | b[i*4+2]]++;
		}
		printf( "retina colours over %ld agents (%ld pixels):\n", agents, pixels );
		std::vector<std::pair<long, long>> sorted( counts.begin(), counts.end() );
		std::sort( sorted.begin(), sorted.end(), []( const std::pair<long,long> &x, const std::pair<long,long> &y ) { return x.second > y.second; } );
		for( size_t k = 0; k < sorted.size() && k < 12; k++ )
			printf( "  rgb(%3ld,%3ld,%3ld)  %5.1f%%\n", sorted[k].first >> 16, (sorted[k].first >> 8) & 255, sorted[k].first & 255,
					100.0 * sorted[k].second / pixels );
	}

	delete sim;
	return 0;
}
