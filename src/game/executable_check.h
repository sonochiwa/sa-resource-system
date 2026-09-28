#pragma once

namespace game {

// True when the process is GTA San Andreas 1.0 US at its default base, judged
// by its PE header alone; safe under the loader lock and logs nothing.
bool IsGameExecutable();

// True when the process is GTA San Andreas 1.0 US at its default base and
// every function the plugin calls starts with the expected bytes. Nothing in
// the game may be touched when this fails.
bool VerifyExecutable();

}  // namespace game
