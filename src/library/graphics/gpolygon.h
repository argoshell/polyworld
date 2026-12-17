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
 * Added the getPolygon() accessor.
 */

#ifndef GPOLYGON_H
#define GPOLYGON_H

// System
#include <gl.h>
#include <istream>

// Local
#include "gobject.h"


//===========================================================================
// gpoly
//===========================================================================
struct opoly // Object POLY's for gpolyobj objects (don't need gobject members)
{
    long fNumPoints;
    float* fVertices;
};

class gpoly : public gobject
{

friend std::istream& operator>>(std::istream&, gpoly&);
friend std::istream& operator>>(std::istream&, opoly&);

public:
    gpoly();
    gpoly(char* n);
    gpoly(long np,float* v);
    gpoly(char* n, long np,float* v);
    gpoly(const opoly& p);
    gpoly(char* n, const opoly& p);
    gpoly(const opoly* pp);
    gpoly(char* n, const opoly* pp);
    
    void setradius(float r);
    void setradiusscale(float s);
    void setscale(float s);
    
    float lx();
    float ly();
    float lz();
    float radiusscale();
    
    virtual void draw();
    virtual void print();
        
protected:
    virtual void setradius();
    void init();

    long fNumPoints;
    float* fVertices;
    float fLength[3];
    float fRadiusScale;
    bool fRadiusFixed;
};

inline float gpoly::lx() { return fLength[0]; }
inline float gpoly::ly() { return fLength[1]; }
inline float gpoly::lz() { return fLength[2]; }
inline float gpoly::radiusscale() { return fRadiusScale; }



//===========================================================================
// gpolyobj
//===========================================================================
class gpolyobj : public gobject
{
friend void operator >> (const char*, gpolyobj&);

public:
    gpolyobj();
    gpolyobj(long np, opoly* p);
    gpolyobj(char* n, long np,opoly* p);
    ~gpolyobj();
    
    void clonegeom(const gpolyobj& o);

    void setradius(float r);
    void setradiusscale(float s);
    void setscale(float s);

    float lx();
    float ly();
    float lz();
    float radiusscale();
	long numPolygons();
	const opoly& getPolygon(long i) const { return fPolygon[i]; }

    void drawcolpolyrange(long i1, long i2, float* color);
    
    virtual void draw();
    virtual void print();

    
protected:    
    virtual void setradius();
    void setlen();
    void init(long np, opoly* p);

    long fNumPolygons;
    opoly* fPolygon;
    float fLength[3];
    float fRadiusScale;
    bool fRadiusFixed;    
};

inline float gpolyobj::lx() { return fLength[0]; }
inline float gpolyobj::ly() { return fLength[1]; }
inline float gpolyobj::lz() { return fLength[2]; }
inline float gpolyobj::radiusscale() { return fRadiusScale; }
inline long  gpolyobj::numPolygons() { return fNumPolygons; }

#endif
