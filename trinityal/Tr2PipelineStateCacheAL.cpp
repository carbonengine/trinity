// Copyright © 2026 CCP ehf.

#include "StdAfx.h"
#include "Tr2PipelineStateCacheAL.h"

CCP_STATS_DECLARE( pipelineStateCreateCount, "Trinity/AL/PipelineStateCreateCount", true, CST_COUNTER_LOW, "Number of pipeline states created (pipeline state cache misses)." );
CCP_STATS_DECLARE( pipelineStateCreateTime, "Trinity/AL/PipelineStateCreateTime", true, CST_TIME, "Time spent creating pipeline states." );
