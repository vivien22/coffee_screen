// journal_files: the journals kept in the folder journals/ beside this file. It is ignored by git: a journal is the data of the user.

#pragma once
#include <string>
#include <vector>

void journalFilesBegin(const std::string &folder);

// The names of the copies, the most recent first
std::vector<std::string> savedJournals();
bool openSavedJournal(const std::string &name, std::string &text);
