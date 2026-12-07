#pragma once

// Discord Rich Presence over local Windows named-pipe IPC (no-op on non-Windows).
// Include this header only from .cpp files that call it.

void ps2xDiscordStart();
void ps2xDiscordStop();
void ps2xDiscordSetStage(const char *stageName);
