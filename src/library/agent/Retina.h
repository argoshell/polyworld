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
 * Added getWritableBuffer() and getWidth(), so the WebAssembly build's
 * CPU vision renderer can fill in the retina.
 */

#pragma once

#include "brain/Brain.h"
#include "brain/Sensor.h"

class Nerve;
class NervousSystem;
class RandomNumberGenerator;

class Retina : public Sensor
{
 public:
	Retina( int width );
	virtual ~Retina();

	virtual void sensor_grow( NervousSystem *cns );
	virtual void sensor_prebirth_signal( RandomNumberGenerator *rng );
	virtual void sensor_update( bool print );
	virtual void sensor_start_functional( AbstractFile *f );
	virtual void sensor_dump_anatomical( AbstractFile *f );

	void updateBuffer( short x, short y, short width, short height );

	const unsigned char *getBuffer();

	// For renderers that compute vision directly instead of reading back GL
	// pixels: the RGBA pixel row (width * 4 bytes) the neurons read from.
	unsigned char *getWritableBuffer() { return buf; }
	int getWidth() const { return width; }

 private:
	int width;
	unsigned char *buf;
#if PrintBrain
	bool bprinted;
#endif

	class Channel
	{
	public:

		const char *name;
		unsigned char *buf;
		Nerve *nerve;
		float xwidth;
		int index;
		int xintwidth;
		int numneurons;

		void init( Retina *retina,
				   NervousSystem *cns,
				   int index,
				   const char *name );

		void update( bool print );

		void start_functional( AbstractFile *f );
		void dump_anatomical( AbstractFile *f );

	} channels[3];
};
