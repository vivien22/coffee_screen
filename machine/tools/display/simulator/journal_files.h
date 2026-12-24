// journal_files: where the text of a journal comes from. The machine, through its bridge on the Wi-Fi (one GET of the route of the journal page,
// /command?c=j: it only reads), or the copies kept of what was read, in the folder journals/ beside this file. That folder is ignored by git:
// a journal is the data of the user.

#pragma once
#include <string>
#include <vector>

// folder: of the copies, made at the first one; bridge: its address on the Wi-Fi
void journalFilesBegin(const std::string &folder, const std::string &bridge);

// The names of the copies, the most recent first
std::vector<std::string> savedJournals();
bool openSavedJournal(const std::string &name, std::string &text);

// Asks the machine for its journal and keeps a copy, `name`. False: `message` says why in one line. It lasts some seconds, and
// 40 at most: never call it with the lock of the board.
bool readFromMachine(std::string &name, std::string &message);
