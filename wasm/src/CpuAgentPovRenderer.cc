// Agent vision computed on the CPU (placeholder: black retina).
// Replaced by a ray-caster in the next step.

#include "agent/AgentPovRenderer.h"
#include "agent/Retina.h"
#include "agent/agent.h"

#include <string.h>

namespace
{
	class CpuAgentPovRenderer : public AgentPovRenderer
	{
	public:
		void add( agent * ) override {}
		void remove( agent * ) override {}
		void beginStep() override {}
		void render( agent *a ) override
		{
			Retina *r = a->GetRetina();
			memset( r->getWritableBuffer(), 0, r->getWidth() * 4 );
		}
		void endStep() override { renderComplete(); }
	};
}

AgentPovRenderer *AgentPovRenderer::create( int, int, int )
{
	return new CpuAgentPovRenderer();
}
