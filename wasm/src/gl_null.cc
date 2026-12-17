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
 * No-op OpenGL and GLU functions for builds without OpenGL.
 */

// No-op OpenGL for the headless WebAssembly build.
//
// The simulation core still contains fixed-function OpenGL drawing code from
// the desktop app (scene objects, brain diagrams). In the wasm build nothing
// is drawn through OpenGL: agent vision is computed on the CPU (see
// CpuAgentPovRenderer.cc) and the browser view renders from exported state.
// Defining these here also keeps Emscripten from binding them to WebGL, which
// would fail under Node.

#include <GL/gl.h>

extern "C" {

void glBegin( GLenum ) {}
void glEnd( void ) {}
void glCallList( GLuint ) {}
GLuint glGenLists( GLsizei ) { static GLuint next = 1; return next++; }
void glDeleteLists( GLuint, GLsizei ) {}
void glNewList( GLuint, GLenum ) {}
void glEndList( void ) {}

void glColor3fv( const GLfloat * ) {}
void glColor3ub( GLubyte, GLubyte, GLubyte ) {}
void glVertex2i( GLint, GLint ) {}
void glVertex3f( GLfloat, GLfloat, GLfloat ) {}
void glVertex3fv( const GLfloat * ) {}
void glRectf( GLfloat, GLfloat, GLfloat, GLfloat ) {}
void glRecti( GLint, GLint, GLint, GLint ) {}
void glLineWidth( GLfloat ) {}
void glPolygonMode( GLenum, GLenum ) {}

void glEnable( GLenum ) {}
void glDisable( GLenum ) {}
GLboolean glIsEnabled( GLenum ) { return GL_FALSE; }
void glGetFloatv( GLenum, GLfloat * ) {}
void glGetIntegerv( GLenum, GLint * ) {}
void glFogf( GLenum, GLfloat ) {}
void glFogi( GLenum, GLint ) {}

void glMatrixMode( GLenum ) {}
void glLoadIdentity( void ) {}
void glPushMatrix( void ) {}
void glPopMatrix( void ) {}
void glRotatef( GLfloat, GLfloat, GLfloat, GLfloat ) {}
void glScalef( GLfloat, GLfloat, GLfloat ) {}
void glTranslatef( GLfloat, GLfloat, GLfloat ) {}

void glReadPixels( GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, GLvoid * ) {}

}

// GLU (called by gcamera when it sets up a GL projection).
#include <GL/glu.h>
extern "C" {
void gluPerspective( GLdouble, GLdouble, GLdouble, GLdouble ) {}
void gluLookAt( GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble ) {}
}
