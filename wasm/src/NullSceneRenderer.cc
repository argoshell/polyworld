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
