#pragma once

namespace autotest {

bool PrepareJetpackRoleTest();
bool BeginJetpackRoleTest(void* player);
void DriveJetpackRolePad();
// Zero while running, one when all observations pass, minus one on failure.
int RunJetpackRoleTest(void* player);

}  // namespace autotest
