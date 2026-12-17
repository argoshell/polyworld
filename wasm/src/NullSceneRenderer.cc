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
 * A scene renderer that draws nothing, for builds without OpenGL.
 */

// The desktop app's overhead/scene views render through Qt+OpenGL. The wasm
// build has no such views (the browser draws from exported state), so scene
// renderers render nothing.

#include "monitor/SceneRenderer.h"

namespace
{
	class NullSceneRenderer : public SceneRenderer
	{
	public:
		NullSceneRenderer( gstage &stage, const CameraProperties &props, int width, int height )
			: SceneRenderer( stage, props, width, height ) {}

		class MovieRecorder *createMovieRecorder( class PwMovieWriter * ) override { return nullptr; }
		void render() override {}
	};
}

SceneRenderer *SceneRenderer::create( gstage &stage,
									  const CameraProperties &cameraProps,
									  int width,
									  int height )
{
	return new NullSceneRenderer( stage, cameraProps, width, height );
}
