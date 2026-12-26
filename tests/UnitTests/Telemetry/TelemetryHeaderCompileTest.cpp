#include <gtest/gtest.h>

#include "core/telemetry/BatchMatchRunner.h"
#include "core/telemetry/DeterminismVerifier.h"
#include "core/telemetry/EventTraceBuffer.h"
#include "core/telemetry/GenomePolicy.h"
#include "core/telemetry/MatchDigest.h"
#include "core/telemetry/ReferenceMatch.h"
#include "core/telemetry/TelemetrySink.h"
#include "core/telemetry/TraceEvent.h"

TEST(TelemetryHeaderCompile, PublicHeadersExposeDigestAndOfflineBatch)
{
    EXPECT_EQ(CoreEngine::Telemetry::GenomeWeights::kSize, 6);
    EXPECT_STREQ(
        CoreEngine::Telemetry::ToString(CoreEngine::Telemetry::TraceEventKind::CombatOutcome),
        "combat_outcome");
    const CoreEngine::Telemetry::MatchDigest* digest = nullptr;
    EXPECT_EQ(digest, nullptr);
}
