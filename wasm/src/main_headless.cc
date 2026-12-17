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

	bool ended = false;
	sim->ended += [&ended]() { ended = true; };

	auto tlast = t1;
	for( long n = 0; n < steps && !ended; n++ )
	{
		sim->Step();
		long step = sim->getStep();
		if( every > 0 && (step % every == 0) )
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

	delete sim;
	return 0;
}
