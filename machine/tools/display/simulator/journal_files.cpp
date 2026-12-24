// journal_files.cpp: see journal_files.h

#include <algorithm>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include "journal_files.h"

static std::string folder;

static const char PREFIX[] = "journal_";

void journalFilesBegin(const std::string &journalFolder) {
  folder = journalFolder;
}

std::vector<std::string> savedJournals() {
  std::vector<std::string> names;
  if (DIR *files = opendir(folder.c_str())) {
    while (const dirent *file = readdir(files)) {
      const std::string name = file->d_name;
      if (name.compare(0, sizeof(PREFIX) - 1, PREFIX) == 0) {
        names.push_back(name);
      }
    }
    closedir(files);
  }
  std::sort(names.rbegin(), names.rend());   // the date is in the name
  return names;
}

bool openSavedJournal(const std::string &name, std::string &text) {
  const std::vector<std::string> names = savedJournals();
  if (std::find(names.begin(), names.end(), name) == names.end()) {
    return false;   // (a name of the list only, never a path)
  }
  std::ifstream file(folder + "/" + name, std::ios::binary);
  std::ostringstream all;
  all << file.rdbuf();
  text = all.str();
  return true;
}
