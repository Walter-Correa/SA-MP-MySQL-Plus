#pragma once

#include <amx/amx.h>

namespace mysqlplus::natives {

// Calls OnMySQLConnectionChange in every loaded script for each handle that went down or came back. Server thread,
// once per tick.
void PollConnectionChanges();

// Destroys the statements and transactions that the script created.
void ReleaseScriptObjects(AMX* amx);
void ReleaseAllScriptObjects();

} // namespace mysqlplus::natives
