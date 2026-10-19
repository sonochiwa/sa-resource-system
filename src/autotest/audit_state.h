#pragma once

namespace autotest {

bool PrepareAuditState();

// The streaming tour runs without a pursuit; arrest and death reject it.
bool BeginAuditState();
bool AuditPlayerValid();
void LogAuditPlayer();

bool AuditPositionValid(float x, float y, float z, float centreX, float centreY, bool driving);

}  // namespace autotest
